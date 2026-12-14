#include "Graphic/XJGPUResourceLifetimeManager.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>

namespace
{
    std::atomic_uint validationErrors{};

    VKAPI_ATTR VkBool32 VKAPI_CALL OnValidationError(
        VkDebugUtilsMessageSeverityFlagBitsEXT, VkDebugUtilsMessageTypeFlagsEXT,
        const VkDebugUtilsMessengerCallbackDataEXT* data, void*)
    {
        ++validationErrors;
        spdlog::error("Vulkan validation: {}", data->pMessage);
        return VK_FALSE;
    }

    void Check(bool passed, const char* message)
    {
        if (!passed)
        {
            spdlog::error("GPU lifetime test failed: {}", message);
            std::exit(EXIT_FAILURE);
        }
    }

    void Require(VkResult result)
    {
        Check(result == VK_SUCCESS, vk_result_string(result));
    }

    void ExerciseQueue(VkPhysicalDevice physical, VkDevice device, uint32_t family)
    {
        using Phase = XJ::XJGPUReleasePhase;
        VkQueue queue{};
        vkGetDeviceQueue(device, family, 0, &queue);
        XJ::XJGPUResourceLifetimeManager lifetime;
        Require(lifetime.Init(device, queue));
        Require(lifetime.SubmitPendingReleases());
        Check(lifetime.GetSubmittedSerial() == 0, "empty frame submitted a marker");

        // Hold the GPU with a separate host-signalled timeline so completion is deterministic.
        VkSemaphoreTypeCreateInfo type{VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO};
        type.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
        VkSemaphoreCreateInfo semaphoreInfo{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        semaphoreInfo.pNext = &type;
        VkSemaphore gate{};
        Require(vkCreateSemaphore(device, &semaphoreInfo, nullptr, &gate));

        VkBufferCreateInfo bufferInfo{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bufferInfo.size = 4096;
        bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        VkBuffer buffer{};
        Require(vkCreateBuffer(device, &bufferInfo, nullptr, &buffer));
        VkMemoryRequirements requirements{};
        vkGetBufferMemoryRequirements(device, buffer, &requirements);
        VkPhysicalDeviceMemoryProperties properties{};
        vkGetPhysicalDeviceMemoryProperties(physical, &properties);
        VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        allocation.allocationSize = requirements.size;
        while (allocation.memoryTypeIndex < properties.memoryTypeCount &&
               !(requirements.memoryTypeBits & (1u << allocation.memoryTypeIndex)))
            ++allocation.memoryTypeIndex;
        Check(allocation.memoryTypeIndex < properties.memoryTypeCount, "no buffer memory type");
        VkDeviceMemory memory{};
        Require(vkAllocateMemory(device, &allocation, nullptr, &memory));
        Require(vkBindBufferMemory(device, buffer, memory, 0));

        VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        poolInfo.queueFamilyIndex = family;
        VkCommandPool pool{};
        Require(vkCreateCommandPool(device, &poolInfo, nullptr, &pool));
        VkCommandBufferAllocateInfo commandInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        commandInfo.commandPool = pool;
        commandInfo.commandBufferCount = 1;
        VkCommandBuffer command{};
        Require(vkAllocateCommandBuffers(device, &commandInfo, &command));
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        Require(vkBeginCommandBuffer(command, &begin));
        vkCmdFillBuffer(command, buffer, 0, VK_WHOLE_SIZE, 0x12345678);

        // Transfer ownership from a worker while the render thread still owns the recording.
        std::thread worker([&]
        {
            lifetime.RetireBuffer(buffer, memory, requirements.size);
            lifetime.RetireBuffer(buffer, memory, requirements.size);
        });
        worker.join();
        Check(!memory && !buffer, "retirement did not clear handles");
        Require(lifetime.CollectGarbage());
        auto stats = lifetime.GetStatistics();
        Check(stats.PendingReleaseCount == 1 && stats.PendingMemoryBytes == requirements.size &&
              stats.TotalReleasedCount == 0, "pending resources released before submission");
        Require(vkEndCommandBuffer(command));

        const uint64_t value = 1;
        VkTimelineSemaphoreSubmitInfo wait{VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO};
        wait.waitSemaphoreValueCount = 1;
        wait.pWaitSemaphoreValues = &value;
        const VkPipelineStageFlags stage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.pNext = &wait;
        submit.waitSemaphoreCount = 1;
        submit.pWaitSemaphores = &gate;
        submit.pWaitDstStageMask = &stage;
        Require(vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE));

        Check(lifetime.SubmitUpload(VK_NULL_HANDLE, command) == VK_ERROR_INITIALIZATION_FAILED &&
              command != VK_NULL_HANDLE, "invalid upload took command ownership");
        Require(lifetime.SubmitUpload(pool, command));
        stats = lifetime.GetStatistics();
        Check(!command && stats.UploadSubmitCount == 1 && stats.PendingUploadCount == 1 &&
              stats.SubmittedSerial == 0 && stats.PendingReleaseCount == 2,
              "upload must return before the gate opens without sealing the frame");

        std::array<int, 4> order{};
        size_t count = 0;
        auto record = [&](Phase phase, int id)
        {
            lifetime.EnqueueRelease(phase, [&, id]() noexcept { order.at(count++) = id; });
        };
        record(Phase::ImageView, 2);
        record(Phase::ExternalDescriptor, 1);
        Require(lifetime.SubmitPendingReleases());
        record(Phase::ExternalDescriptor, 3);
        Require(lifetime.SubmitPendingReleases());
        Require(lifetime.CollectGarbage());
        stats = lifetime.GetStatistics();
        Check(count == 0 && stats.InFlightReleaseCount == 5 && stats.RetirementLag() == 2 &&
              stats.PendingMemoryBytes == 0 && stats.InFlightMemoryBytes == requirements.size,
              "blocked graphics work must keep all batches alive");

        VkSemaphoreSignalInfo signal{VK_STRUCTURE_TYPE_SEMAPHORE_SIGNAL_INFO};
        signal.semaphore = gate;
        signal.value = value;
        Require(vkSignalSemaphore(device, &signal));
        Require(vkQueueWaitIdle(queue));
        Require(lifetime.CollectGarbage());
        stats = lifetime.GetStatistics();
        Check(count == 3 && order == std::array{1, 2, 3, 0}, "batch or phase order");
        Check(stats.CompletedSerial == 2 && stats.InFlightReleaseCount == 0 && stats.PendingUploadCount == 0 &&
              stats.TotalReleasedCount == 5 && stats.LastCollectedCount == 5 &&
              stats.InFlightMemoryBytes == 0 && stats.PeakMemoryBytes == requirements.size &&
              stats.PeakQueuedCount == 5, "completed batch counters");
        Require(lifetime.CollectGarbage());
        Check(lifetime.GetStatistics().LastCollectedCount == 0, "duplicate collection");

        // Producers can overlap a submission boundary. Only the render thread runs callbacks.
        constexpr unsigned producerCount = 4;
        constexpr unsigned releaseCount = 64;
        const auto owner = std::this_thread::get_id();
        std::array<std::thread, producerCount> producers;
        std::atomic_uint ready{};
        std::atomic_uint finished{};
        std::atomic_bool start{};
        unsigned executed = 0;
        for (auto& producer : producers)
        {
            producer = std::thread([&]
            {
                ++ready;
                start.wait(false);
                for (unsigned i = 0; i < releaseCount; ++i)
                {
                    lifetime.EnqueueRelease(Phase::Buffer, [&]() noexcept
                    {
                        Check(std::this_thread::get_id() == owner, "worker executed Vulkan cleanup");
                        ++executed;
                    });
                }
                ++finished;
            });
        }
        while (ready != producerCount)
            std::this_thread::yield();
        start = true;
        start.notify_all();
        while (finished != producerCount)
        {
            Require(lifetime.SubmitPendingReleases());
            Require(lifetime.CollectGarbage());
            std::this_thread::yield();
        }
        for (auto& producer : producers)
            producer.join();
        Require(lifetime.SubmitPendingReleases());
        Require(vkQueueWaitIdle(queue));
        Require(lifetime.CollectGarbage());
        stats = lifetime.GetStatistics();
        Check(executed == producerCount * releaseCount && !stats.PendingReleaseCount &&
              !stats.InFlightReleaseCount, "concurrent retirement lost or repeated a callback");

        record(Phase::ExternalDescriptor, 4);
        lifetime.EnqueueRelease(Phase::FrameBuffer, [&]() noexcept
        {
            lifetime.EnqueueRelease(Phase::Image, [&]() noexcept { ++executed; });
        });
        Require(lifetime.WaitIdleAndFlush());
        Check(count == 4 && order.back() == 4 && executed == producerCount * releaseCount + 1,
              "shutdown must drain unsubmitted and nested releases");
        lifetime.Shutdown();
        lifetime.Shutdown();
        vkDestroyCommandPool(device, pool, nullptr);
        vkDestroySemaphore(device, gate, nullptr);
    }
}

int main()
{
    uint32_t count = 0;
    Require(vkEnumerateInstanceLayerProperties(&count, nullptr));
    std::vector<VkLayerProperties> layers(count);
    Require(vkEnumerateInstanceLayerProperties(&count, layers.data()));
    const char* layer = "VK_LAYER_KHRONOS_validation";
    const char* extension = VK_EXT_DEBUG_UTILS_EXTENSION_NAME;
    const bool validate = std::any_of(layers.begin(), layers.end(), [&](const auto& entry)
    {
        return std::strcmp(entry.layerName, layer) == 0;
    });
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = VK_API_VERSION_1_2;
    VkInstanceCreateInfo instanceInfo{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    instanceInfo.pApplicationInfo = &app;
    if (validate)
    {
        instanceInfo.enabledLayerCount = instanceInfo.enabledExtensionCount = 1;
        instanceInfo.ppEnabledLayerNames = &layer;
        instanceInfo.ppEnabledExtensionNames = &extension;
    }
    VkInstance instance{};
    const auto result = vkCreateInstance(&instanceInfo, nullptr, &instance);
    if (result == VK_ERROR_INCOMPATIBLE_DRIVER)
        return 77;
    Require(result);
    VkDebugUtilsMessengerEXT messenger{};
    if (validate)
    {
        const auto create = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(instance, "vkCreateDebugUtilsMessengerEXT"));
        Check(create != nullptr, "missing debug messenger");
        VkDebugUtilsMessengerCreateInfoEXT info{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
        info.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        info.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                           VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT;
        info.pfnUserCallback = OnValidationError;
        Require(create(instance, &info, nullptr, &messenger));
    }
    Require(vkEnumeratePhysicalDevices(instance, &count, nullptr));
    std::vector<VkPhysicalDevice> devices(count);
    Require(vkEnumeratePhysicalDevices(instance, &count, devices.data()));
    bool exercised = false;
    for (auto physical : devices)
    {
        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(physical, &props);
        if (props.apiVersion < VK_API_VERSION_1_2)
            continue;
        VkPhysicalDeviceTimelineSemaphoreFeatures timeline{
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES};
        VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
        features.pNext = &timeline;
        vkGetPhysicalDeviceFeatures2(physical, &features);
        if (!timeline.timelineSemaphore)
            continue;
        vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, nullptr);
        std::vector<VkQueueFamilyProperties> families(count);
        vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, families.data());
        uint32_t family = 0;
        while (family < count && !(families[family].queueFlags & VK_QUEUE_GRAPHICS_BIT))
            ++family;
        if (family == count)
            continue;
        const float priority = 1.0f;
        VkDeviceQueueCreateInfo queue{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        queue.queueFamilyIndex = family;
        queue.queueCount = 1;
        queue.pQueuePriorities = &priority;
        VkDeviceCreateInfo info{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        info.pNext = &timeline;
        info.queueCreateInfoCount = 1;
        info.pQueueCreateInfos = &queue;
        VkDevice device{};
        Require(vkCreateDevice(physical, &info, nullptr, &device));
        spdlog::info("Testing GPU retirement on {}, validation={}", props.deviceName, validate);
        ExerciseQueue(physical, device, family);
        vkDestroyDevice(device, nullptr);
        exercised = true;
        break;
    }
    if (messenger)
    {
        const auto destroy = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(instance, "vkDestroyDebugUtilsMessengerEXT"));
        destroy(instance, messenger, nullptr);
    }
    vkDestroyInstance(instance, nullptr);
    Check(validationErrors == 0, "validation layer reported errors");
    return exercised ? EXIT_SUCCESS : 77;
}
