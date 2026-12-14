#include "Graphic/XJGPUResourceLifetimeManager.h"

#include <limits>


namespace XJ
{
    XJGPUResourceLifetimeManager::~XJGPUResourceLifetimeManager()
    {
        Shutdown();
    }

    VkResult XJGPUResourceLifetimeManager::Init(VkDevice device, VkQueue graphicsQueue)
    {
        if(IsInitialized())
        {
            spdlog::error("GPU lifetime manager is already initialized.");
            return VK_ERROR_INITIALIZATION_FAILED;
        }

        if(device == VK_NULL_HANDLE || graphicsQueue == VK_NULL_HANDLE)
        {
            spdlog::error("GPU lifetime manager initialization failed: invalid device or queue.");
            return VK_ERROR_INITIALIZATION_FAILED;
        }

        VkSemaphoreTypeCreateInfo typeInfo{};//
        typeInfo.sType =VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO;
        typeInfo.pNext = nullptr;
        typeInfo.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
        typeInfo.initialValue = 0;

        VkSemaphoreCreateInfo semaphoreInfo{};
        semaphoreInfo.sType =VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        semaphoreInfo.pNext = &typeInfo;

        VkSemaphore semaphore = VK_NULL_HANDLE;
        VkResult result = vkCreateSemaphore(device,&semaphoreInfo,nullptr,&semaphore);
        if (result != VK_SUCCESS)
        {
            spdlog::error("Create GPU timeline semaphore failed: {}", vk_result_string(result));
            return result;
        }

        mOwnerThread = std::this_thread::get_id();
        mDevice = device;
        mGraphicsQueue = graphicsQueue;
        mTimelineSemaphore = semaphore;
        mSubmittedSerial = 0;
        mCompletedSerial = 0;
        mPendingCount = 0;
        mInFlightCount = 0;
        mStats = {};

        spdlog::info("GPU resource lifetime manager initialized.");
        return VK_SUCCESS;
    }

    // 仅允许渲染线程访问 VkQueue、推进 Timeline 和执行回收。
    void XJGPUResourceLifetimeManager::CheckThread() const noexcept
    {
        if (IsInitialized() && std::this_thread::get_id() != mOwnerThread)
        {
            spdlog::critical("GPU lifetime manager accessed outside the render thread.");
            std::terminate();
        }
    }

    void XJGPUResourceLifetimeManager::RetireBuffer(
        VkBuffer& buffer, VkDeviceMemory& memory, VkDeviceSize bytes) noexcept
    {
        if (!buffer && !memory)
            return;

        const auto device = mDevice;
        EnqueueRelease(XJGPUReleasePhase::Buffer, [device, buffer, memory]() noexcept
        {
            if (buffer)
                vkDestroyBuffer(device, buffer, nullptr);
            if (memory)
                vkFreeMemory(device, memory, nullptr);
        }, memory ? bytes : 0);
        buffer = VK_NULL_HANDLE;
        memory = VK_NULL_HANDLE;
    }

    VkResult XJGPUResourceLifetimeManager::SubmitUpload(VkCommandPool pool, VkCommandBuffer& command)
    {
        CheckThread();
        if (!IsInitialized() || !pool || !command)
            return VK_ERROR_INITIALIZATION_FAILED;

        VkSubmitInfo submit{};
        submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &command;
        const auto result = vkQueueSubmit(mGraphicsQueue, 1, &submit, VK_NULL_HANDLE);
        if (result != VK_SUCCESS)
        {
            spdlog::error("GPU upload submit failed: {}", vk_result_string(result));
            return result;
        }

        // 上传不能提前关闭当前帧的回收批次，其他窗口可能仍在录制旧资源。
        const auto device = mDevice;
        EnqueueRelease(XJGPUReleasePhase::UploadCommand, [device, pool, command]() noexcept
        {
            vkFreeCommandBuffers(device, pool, 1, &command);
        });
        command = VK_NULL_HANDLE;
        ++mStats.UploadSubmitCount;
        return VK_SUCCESS;
    }

    VkResult XJGPUResourceLifetimeManager::SubmitPendingReleases()
    {
        CheckThread();
        if (!IsInitialized())
        {
            return VK_ERROR_INITIALIZATION_FAILED;
        }

        // 锁定本批次边界。标记提交后的请求必须保留到下一个完成点。
        std::lock_guard lock(mPendingMutex);
        // 当前没有需要释放的资源。
        // 不增加额外的 Vulkan Queue Submit。
        if (mPendingCount == 0)
        {
            return VK_SUCCESS;
        }

        if (mSubmittedSerial == (std::numeric_limits<uint64_t>::max)())
        {
            spdlog::critical(
                "GPU submission serial overflow.");

            return VK_ERROR_TOO_MANY_OBJECTS;
        }

        const XJGPUSubmissionSerial nextSerial = mSubmittedSerial + 1;

        VkTimelineSemaphoreSubmitInfo timelineInfo{};
        timelineInfo.sType = VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO;
        timelineInfo.pNext = nullptr;
        timelineInfo.waitSemaphoreValueCount = 0;
        timelineInfo.pWaitSemaphoreValues = nullptr;
        timelineInfo.signalSemaphoreValueCount = 1;
        timelineInfo.pSignalSemaphoreValues = &nextSerial;


        VkSubmitInfo submitInfo{};//提交
        submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submitInfo.pNext = &timelineInfo;
        submitInfo.waitSemaphoreCount = 0;
        submitInfo.pWaitSemaphores = nullptr;
        submitInfo.pWaitDstStageMask = nullptr;
        // 这里只提交 Timeline Signal。
        submitInfo.commandBufferCount = 0;
        submitInfo.pCommandBuffers = nullptr;
        submitInfo.signalSemaphoreCount = 1;
        submitInfo.pSignalSemaphores = &mTimelineSemaphore;

        VkResult result = vkQueueSubmit(mGraphicsQueue, 1, &submitInfo, VK_NULL_HANDLE);

        if (result != VK_SUCCESS)
        {
            spdlog::error(
                "GPU timeline submission failed: serial={}, result={}",
                nextSerial,
                vk_result_string(result));

            // 提交失败，不推进序号。
            // 保留所有待释放资源。
            return result;
        }

         // 只有真正提交成功才能更新序号。
        mSubmittedSerial = nextSerial;
        ++mStats.TimelineSubmitCount;

         // 按照 Phase 顺序将资源转移到 GPU 飞行队列。
        for (auto& pendingList : mPendingReleases)
        {
            for (auto& release : pendingList)
            {
                release.RetireSerial = nextSerial;
            }

            mInFlightReleases.splice(mInFlightReleases.end(), pendingList);
        }

        mStats.InFlightMemoryBytes += mStats.PendingMemoryBytes;
        mStats.PendingMemoryBytes = 0;
        mInFlightCount += mPendingCount;
        mPendingCount = 0;
        return VK_SUCCESS;
    }

    VkResult XJGPUResourceLifetimeManager::CollectGarbage()
    {
        CheckThread();
        if (!IsInitialized())
        {
            return VK_ERROR_INITIALIZATION_FAILED;
        }

        mStats.LastCollectedCount = 0;

        if (mInFlightReleases.empty())
        {
            return VK_SUCCESS;
        }


        uint64_t completedValue = 0;
        VkResult result = vkGetSemaphoreCounterValue(mDevice, mTimelineSemaphore, &completedValue);
        if (result != VK_SUCCESS)
        {
            spdlog::error("Query GPU timeline failed: {}", vk_result_string(result));
            return result;
        }

        mCompletedSerial = completedValue;
        ReleaseCompletedBatch(completedValue);
        return VK_SUCCESS;
    }

    void XJGPUResourceLifetimeManager::ReleaseCompletedBatch(XJGPUSubmissionSerial completed) noexcept
    {
        uint64_t count = 0;
        uint64_t bytes = 0;
        while (!mInFlightReleases.empty() && mInFlightReleases.front().RetireSerial <= completed)
        {
            auto& release = mInFlightReleases.front();
            // 锁外执行，回调可以继续移交其他资源。
            ExecuteRelease(release);
            bytes += release.Bytes;
            mInFlightReleases.pop_front();
            ++count;
        }
        std::lock_guard lock(mPendingMutex);
        mStats.InFlightMemoryBytes -= bytes;
        mInFlightCount -= count;
        mStats.LastCollectedCount += count;
    }


    void XJGPUResourceLifetimeManager::ExecuteRelease(DeferredRelease& release) noexcept//执行释放
    {
        if (!release.Destroy)
            return;

        try
        {
            release.Destroy();
            if (release.Phase == XJGPUReleasePhase::UploadCommand)
            {
                std::lock_guard lock(mPendingMutex);
                --mStats.PendingUploadCount;
            }
            ++mStats.TotalReleasedCount;
        }
        catch (...)
        {
            spdlog::critical(
                "GPU release callback raised an exception.");

            std::terminate();
        }
    }

    void XJGPUResourceLifetimeManager::FlushAll() noexcept//刷新
    {
        ReleaseCompletedBatch(mSubmittedSerial);
        // 调用方已停止提交。用 splice 移出一批，避免持锁调用外部代码。
        for (;;)
        {
            ReleaseList batch;
            {
                std::lock_guard lock(mPendingMutex);
                if (mPendingCount == 0)
                    break;
                for (auto& pending : mPendingReleases)
                    batch.splice(batch.end(), pending);
                mStats.LastCollectedCount += mPendingCount;
                mStats.PendingMemoryBytes = 0;
                mPendingCount = 0;
            }
            for (auto& release : batch)
                ExecuteRelease(release);
        }
    }

    VkResult XJGPUResourceLifetimeManager::WaitIdleAndFlush()
    {
        CheckThread();
        if (!IsInitialized())
        {
            return VK_SUCCESS;
        }

        VkResult result = vkDeviceWaitIdle(mDevice);

        if (result != VK_SUCCESS)
        {
            spdlog::error("GPU lifetime manager wait idle failed: {}", vk_result_string(result));

            // 设备丢失后只能进入最终清理路径。
            if (result == VK_ERROR_DEVICE_LOST)
            {
                FlushAll();
            }

            return result;
        }

        mCompletedSerial = mSubmittedSerial;
        FlushAll();
        return VK_SUCCESS;
    }

    void XJGPUResourceLifetimeManager::Shutdown() noexcept
    {
        if (!IsInitialized())
        {
            return;
        }

        VkResult result = WaitIdleAndFlush();

        if (result != VK_SUCCESS &&
            result != VK_ERROR_DEVICE_LOST)
        {
            spdlog::critical(
                "GPU lifetime manager shutdown failed: {}",
                vk_result_string(result));

            std::terminate();
        }


        vkDestroySemaphore(
            mDevice,
            mTimelineSemaphore,
            nullptr);


        mTimelineSemaphore = VK_NULL_HANDLE;
        mGraphicsQueue = VK_NULL_HANDLE;
        mDevice = VK_NULL_HANDLE;
        mSubmittedSerial = 0;
        mCompletedSerial = 0;


        spdlog::info("GPU resource lifetime manager shutdown. Total releases={}", mStats.TotalReleasedCount);
    }


    XJGPUResourceLifetimeStats XJGPUResourceLifetimeManager::GetStatistics() const noexcept
    {
        CheckThread();
        std::lock_guard lock(mPendingMutex);
        XJGPUResourceLifetimeStats result = mStats;
        result.SubmittedSerial = mSubmittedSerial;
        result.CompletedSerial = mCompletedSerial;
        result.PendingReleaseCount = mPendingCount;
        result.InFlightReleaseCount = mInFlightCount;
        return result;
    }

}
