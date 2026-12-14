#include "Graphic/XJVulkanDevice.h"
#include "Graphic/VulkanCommon.h"
#include "Graphic/XJVulkanQueue.h"
#include "Graphic/XJVulkanPhysicalDevices.h"
#include "Graphic/XJVulkanCommandBuffer.h"

namespace XJ
{
    const DeviceFeature requestedExtensions[] = 
    {
        //{ VK_KHR_SURFACE_EXTENSION_NAME, true },    // 所有平台都需要此扩展
        { VK_KHR_SWAPCHAIN_EXTENSION_NAME, true }
        //{ "VK_KHR_portability_subset", true}
    }; 

    XJVulkanDevice::XJVulkanDevice(XJVulkanPhysicalDevices* physicalDevices, uint32_t graphicsQueueCount, uint32_t presentQueueCount, const VkSettings &settings) 
    :settings(settings), mPhysicalDevices(physicalDevices)
    {
        if(!physicalDevices)
        {
            spdlog::error("XJVulkanDevice::XJVulkanDevice 参数错误，physicalDevices 为空指针");
            throw std::runtime_error("XJVulkanDevice failed: physicalDevices is null");
        }
        QueueFamilyInfo graphicsQueueFamilyInfo = physicalDevices->XJGetGraphicQueueFamilyInfo();
        QueueFamilyInfo presentQueueFamilyInfo = physicalDevices->XJGetPresentQueueFamilyInfo();
        VkPhysicalDevice physicalDevice = physicalDevices->XJGetPhysicalDevice();
        //配置队列创建信息
        if (graphicsQueueCount == 0)
        {
            spdlog::error("VulkanDevice::DeviceInit 参数错误，graphicsQueueCount 不能为 0");
            throw std::runtime_error("XJVulkanDevice failed: graphicsQueueCount is zero");
        }

        if (presentQueueCount == 0)
        {
            spdlog::error("VulkanDevice::DeviceInit 参数错误，presentQueueCount 不能为 0");
            throw std::runtime_error("XJVulkanDevice failed: presentQueueCount is zero");
        }

        bool isSameQueueFamily = physicalDevices->isSameGraphicAndPresentQueueFamily();

        uint32_t requestedGraphicsQueueCount = graphicsQueueCount;
        uint32_t requestedPresentQueueCount = presentQueueCount;
        uint32_t createdGraphicsQueueCount = 0;
        uint32_t createdPresentQueueCount = 0;
        uint32_t presentQueueStartIndex = 0;

        std::vector<float> graphicsQueuePriorities;
        std::vector<float> presentQueuePriorities;

        //创建逻辑设备 附值同一个队列族
        VkDeviceQueueCreateInfo queueCreateInfos[2]{};//最多两个队列族 
        uint32_t queueCreateInfoCount = 0;

        if(isSameQueueFamily)//队列的数量
        {
            uint32_t requiredQueueCount = requestedGraphicsQueueCount + requestedPresentQueueCount;
            if (requiredQueueCount > graphicsQueueFamilyInfo.queueCount)
            {
                spdlog::warn(
                    "同一队列族可用队列不足，Graphics={}, Present={}, Available={}。Present 将复用 Graphics 队列。",
                    requestedGraphicsQueueCount,
                    requestedPresentQueueCount,
                    graphicsQueueFamilyInfo.queueCount);
                
                requiredQueueCount = std::max(requestedGraphicsQueueCount, requestedPresentQueueCount);
                presentQueueStartIndex = 0;
            }
            else
            {
                presentQueueStartIndex = requestedGraphicsQueueCount;
            }
        
            if (requiredQueueCount == 0 || requiredQueueCount > graphicsQueueFamilyInfo.queueCount)
            {
                spdlog::error(
                    "VulkanDevice::DeviceInit 参数错误，同队列族请求队列数无效，required={}, available={}",
                    requiredQueueCount,
                    graphicsQueueFamilyInfo.queueCount);
                throw std::runtime_error("XJVulkanDevice failed: invalid same-family queue count");
            }
        
            graphicsQueuePriorities.resize(requiredQueueCount, 0.0f);
        
            for (uint32_t i = presentQueueStartIndex; i < presentQueueStartIndex + requestedPresentQueueCount && i < requiredQueueCount; ++i)
            {
                graphicsQueuePriorities[i] = 1.0f;
            }
        
            queueCreateInfos[0].sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
            queueCreateInfos[0].pNext = nullptr;
            queueCreateInfos[0].queueFamilyIndex = static_cast<uint32_t>(graphicsQueueFamilyInfo.queueFamilyIndex);;//图形队列族索引
            queueCreateInfos[0].queueCount = requiredQueueCount;//创建一个队列
            queueCreateInfos[0].pQueuePriorities = graphicsQueuePriorities.data();//队列优先级列表
        
            queueCreateInfoCount = 1;
            createdGraphicsQueueCount = requestedGraphicsQueueCount;
            createdPresentQueueCount = requestedPresentQueueCount;
        }
        else
        {
            if (requestedGraphicsQueueCount > graphicsQueueFamilyInfo.queueCount)
            {
                spdlog::error(
                    "VulkanDevice::DeviceInit 参数错误，graphicsQueueCount 超出范围，requested={}, available={}",
                    requestedGraphicsQueueCount,
                    graphicsQueueFamilyInfo.queueCount);
                throw std::runtime_error("Graphics queue count exceeds device capacity.");
            }
        
            if (requestedPresentQueueCount > presentQueueFamilyInfo.queueCount)
            {
                spdlog::error(
                    "VulkanDevice::DeviceInit 参数错误，presentQueueCount 超出范围，requested={}, available={}",
                    requestedPresentQueueCount,
                    presentQueueFamilyInfo.queueCount);
                throw std::runtime_error("XJVulkanDevice failed: graphicsQueueCount exceeds available queue count");
            }
        
            graphicsQueuePriorities.resize(requestedGraphicsQueueCount, 0.0f);
            presentQueuePriorities.resize(requestedPresentQueueCount, 1.0f);
        
            queueCreateInfos[0].sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
            queueCreateInfos[0].pNext = nullptr;
            queueCreateInfos[0].queueFamilyIndex = static_cast<uint32_t>(graphicsQueueFamilyInfo.queueFamilyIndex);
            queueCreateInfos[0].queueCount = requestedGraphicsQueueCount;
            queueCreateInfos[0].pQueuePriorities = graphicsQueuePriorities.data();
        
            queueCreateInfos[1].sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
            queueCreateInfos[1].pNext = nullptr;
            queueCreateInfos[1].queueFamilyIndex = static_cast<uint32_t>(presentQueueFamilyInfo.queueFamilyIndex);
            queueCreateInfos[1].queueCount = requestedPresentQueueCount;
            queueCreateInfos[1].pQueuePriorities = presentQueuePriorities.data();
        
            queueCreateInfoCount = 2;
            createdGraphicsQueueCount = requestedGraphicsQueueCount;
            createdPresentQueueCount = requestedPresentQueueCount;
        }

        uint32_t availableExtensionCount = 0;
        std::vector<VkExtensionProperties> availableExtensions;
        VkResult result = VK_SUCCESS;

        do
        {
            XJDebug_Log(vkEnumerateDeviceExtensionProperties(
                physicalDevice,
                nullptr,
                &availableExtensionCount,
                nullptr));
            
            availableExtensions.resize(availableExtensionCount);
            
            result = availableExtensionCount > 0
                ? vkEnumerateDeviceExtensionProperties(
                    physicalDevice,
                    nullptr,
                    &availableExtensionCount,
                    availableExtensions.data())
                : VK_SUCCESS;
                
            if (result != VK_SUCCESS && result != VK_INCOMPLETE)
            {
                XJDebug_Log(result);
                throw std::runtime_error("XJVulkanDevice failed: enumerate device extensions failed");
            }
        }
        while (result == VK_INCOMPLETE);

        availableExtensions.resize(availableExtensionCount);//获取可用的扩展数量
        //检查环境支持什么设备扩展
        uint32_t enableExtensionCount = 0;
        std::vector<const char*> enableExtensions(ARRAY_SIZE(requestedExtensions));
        if(!checkDeviceFeature(
            "设备扩展",
            true,
            availableExtensionCount,
            availableExtensions.data(),
            ARRAY_SIZE(requestedExtensions),
            requestedExtensions,
            &enableExtensionCount,
            enableExtensions.data()))
        {
            spdlog::error("缺少必需的实例扩展，无法继续");
            throw std::runtime_error("XJVulkanDevice failed: missing required device extensions");
        }
        // 检查物理设备 Vulkan 版本。
        VkPhysicalDeviceProperties deviceProperties{};
        vkGetPhysicalDeviceProperties(physicalDevice, &deviceProperties);
        if (deviceProperties.apiVersion < VK_API_VERSION_1_2)
        {
            spdlog::error("Physical device does not support Vulkan 1.2.");
            throw std::runtime_error("Physical device Vulkan version is too low.");
        }
        // 查询 Timeline Semaphore 支持情况。
        VkPhysicalDeviceTimelineSemaphoreFeatures supportedTimelineFeatures{};
        supportedTimelineFeatures.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES;

        VkPhysicalDeviceFeatures2 supportedFeatures{};
        supportedFeatures.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
        supportedFeatures.pNext = &supportedTimelineFeatures;

        vkGetPhysicalDeviceFeatures2(physicalDevice, &supportedFeatures);

        if (supportedTimelineFeatures.timelineSemaphore != VK_TRUE)
        {
            spdlog::error( "Physical device does not support Timeline Semaphore.");
            throw std::runtime_error( "Timeline Semaphore is unsupported.");
        }

        // 启用 Timeline Semaphore。
        VkPhysicalDeviceTimelineSemaphoreFeatures enabledTimelineFeatures{};
        enabledTimelineFeatures.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES;
        enabledTimelineFeatures.timelineSemaphore = VK_TRUE;
        enabledTimelineFeatures.pNext = nullptr;

        enableExtensions.resize(enableExtensionCount);

        VkDeviceCreateInfo deviceCreateInfo{};
        deviceCreateInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO; 
        deviceCreateInfo.pNext = &enabledTimelineFeatures;
        deviceCreateInfo.flags = 0;//预留参数，当前必须为0
        deviceCreateInfo.queueCreateInfoCount = queueCreateInfoCount;//如果是同一个队列就是1 不是同一个队列就2
        deviceCreateInfo.pQueueCreateInfos = queueCreateInfos;//创建队列
        deviceCreateInfo.enabledLayerCount = 0;//暂时不启用层
        deviceCreateInfo.ppEnabledLayerNames = nullptr;//暂时不启用层
        deviceCreateInfo.enabledExtensionCount = static_cast<uint32_t>(enableExtensions.size());//暂时不启用扩展
        deviceCreateInfo.ppEnabledExtensionNames = enableExtensions.empty() ? nullptr : enableExtensions.data();//暂时不启用扩展
        deviceCreateInfo.pEnabledFeatures = nullptr;//使用物理设备的默认特性
        
        result = vkCreateDevice(physicalDevice, &deviceCreateInfo, nullptr, &mDevice);
        XJDebug_Log(result);
        if (result != VK_SUCCESS)
        {
            throw std::runtime_error("XJVulkanDevice failed: vkCreateDevice failed");
        }
        try
        {
            spdlog::trace("逻辑设备:{0}", (void*) mDevice);


            for(uint32_t i = 0; i < createdGraphicsQueueCount; i++)//渲染队列
            {
                VkQueue queue = VK_NULL_HANDLE;
                vkGetDeviceQueue(
                    mDevice,
                    static_cast<uint32_t>(graphicsQueueFamilyInfo.queueFamilyIndex),
                    i,
                    &queue);
                if (queue == VK_NULL_HANDLE)
                {
                    spdlog::error(
                        "vkGetDeviceQueue returned null graphics queue, family={}, index={}",
                        graphicsQueueFamilyInfo.queueFamilyIndex,
                        i);
                    throw std::runtime_error("Vulkan queue creation failed.");
                }

                mGraphicQueue.push_back(std::make_shared<XJVulkanQueue>(
                    static_cast<uint32_t>(graphicsQueueFamilyInfo.queueFamilyIndex),
                    i,
                    queue,
                    false));
            }

            for(uint32_t i = 0; i < createdPresentQueueCount; i++)//显示队列
            {
                uint32_t queueIndex = isSameQueueFamily ? presentQueueStartIndex + i : i;

                VkQueue queue = VK_NULL_HANDLE;
                vkGetDeviceQueue(
                    mDevice,
                    static_cast<uint32_t>(presentQueueFamilyInfo.queueFamilyIndex),
                    queueIndex,
                    &queue);
                if (queue == VK_NULL_HANDLE)
                {
                    spdlog::error(
                        "vkGetDeviceQueue returned null present queue, family={}, index={}",
                        presentQueueFamilyInfo.queueFamilyIndex,
                        queueIndex);
                    throw std::runtime_error("Vulkan queue creation failed.");
                }

                mPresentQueue.push_back(std::make_shared<XJVulkanQueue>(
                    static_cast<uint32_t>(presentQueueFamilyInfo.queueFamilyIndex),
                    queueIndex,
                    queue,
                    true));
            }

            InitializeGraphicsResources();
        }
        catch (...)
        {
            DestroyDevice();
            throw;
        }

    }

    void XJVulkanDevice::InitializeGraphicsResources()
    {
        auto* queue = XJGetFirstGraphicQueue();
        if (!queue || !queue->XJGetQueue() || !XJGetFirstPresentQueue())
        {
            spdlog::error("Vulkan device initialization requires graphics and presentation queues.");
            throw std::runtime_error("Vulkan queue initialization failed");
        }

        const auto result = mLifetimeManager.Init(mDevice, queue->XJGetQueue());
        if (result != VK_SUCCESS)
        {
            spdlog::error("GPU lifetime initialization failed: {}", vk_result_string(result));
            throw std::runtime_error("GPU lifetime initialization failed");
        }
        CreatePipelineCache();
        CreateDefaultCommandPool();
    }

    XJVulkanDevice::~XJVulkanDevice()
    {
        DestroyDevice();
    }

    void XJVulkanDevice::DestroyDevice() noexcept
    {
        if (mDevice == VK_NULL_HANDLE)
            return;

        // 此时上层必须已经停止渲染和资源创建。
        // 上传回调会归还命令缓冲区，必须在默认命令池销毁前执行完毕。
        mLifetimeManager.Shutdown();
        // 释放默认命令池。
        mDefaultCmdPool.reset();

        // 释放管线缓存。
        if (mPipelineCache != VK_NULL_HANDLE)
        {
            vkDestroyPipelineCache(
                mDevice,
                mPipelineCache,
                nullptr);

            mPipelineCache = VK_NULL_HANDLE;
        }

        mGraphicQueue.clear();
        mPresentQueue.clear();
        vkDestroyDevice(mDevice,nullptr);
        mDevice = VK_NULL_HANDLE;
    }
    
    void XJVulkanDevice::WaitIdle() const
    {
        if (mDevice != VK_NULL_HANDLE)
        {
            XJDebug_Log(vkDeviceWaitIdle(mDevice));
        }
    }
    void XJVulkanDevice::CreatePipelineCache()//创建管线缓存
    {
        VkPipelineCacheCreateInfo pipelineCacheCreateInfo{};
        pipelineCacheCreateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;//结构体类型
        pipelineCacheCreateInfo.pNext = nullptr;
        pipelineCacheCreateInfo.flags = 0;
        pipelineCacheCreateInfo.initialDataSize = 0;
        pipelineCacheCreateInfo.pInitialData = nullptr;

        VkPipelineCache cache = VK_NULL_HANDLE;
        VkResult result = vkCreatePipelineCache(mDevice, &pipelineCacheCreateInfo, nullptr, &cache);
        XJDebug_Log(result);
        if (result != VK_SUCCESS)
        {
            throw std::runtime_error("XJVulkanDevice failed: vkCreatePipelineCache failed");
        }
        mPipelineCache = cache;
    }
    void XJVulkanDevice::CreateDefaultCommandPool()//创建默认命令池
    {
        mDefaultCmdPool = std::make_shared<XJVulkanCommandPool>(this, mPhysicalDevices->XJGetGraphicQueueFamilyInfo().queueFamilyIndex);
    }

    int32_t XJVulkanDevice::XJGetMemoryIndex(VkMemoryPropertyFlags memoryPropertyFlags, uint32_t memoryTypeBits) const
    {
        VkPhysicalDeviceMemoryProperties phyDevuceMemProps = mPhysicalDevices->XJGetPhysicalDeviceMemoryProperties();
        if (phyDevuceMemProps.memoryTypeCount == 0)
        {
            spdlog::error("VulkanDevice::XJGetMemoryIndex 获取物理设备内存属性失败，memoryTypeCount 为0");
            return -1;
        }

        for (uint32_t i = 0; i < phyDevuceMemProps.memoryTypeCount; i++)
        {
            if ((memoryTypeBits & (1 << i)) &&
                (phyDevuceMemProps.memoryTypes[i].propertyFlags & memoryPropertyFlags) == memoryPropertyFlags)
            {
                return i;
            }
        }
        spdlog::critical( "XJGetMemoryIndex FAILED!\n" "  requiredFlags = 0x{:X}\n" "  memoryTypeBits = 0x{:X}", memoryPropertyFlags, memoryTypeBits);
        spdlog::error("VulkanDevice::XJGetMemoryIndex 未找到合适的内存类型");
        return -1;
    }

    VkCommandBuffer XJVulkanDevice::CreateAndBeginOneDefaultCommandBuffer()//开始单个命令缓冲区
    {
        if (!mDefaultCmdPool)
        {
            spdlog::error("{}: default command pool is null", __FUNCTION__);
            return VK_NULL_HANDLE;
        }
    
        VkCommandBuffer commandBuffer = mDefaultCmdPool->AllocateSingleCommandBuffer();
        if (commandBuffer == VK_NULL_HANDLE)
        {
            spdlog::error("{}: failed to allocate command buffer", __FUNCTION__);
            return VK_NULL_HANDLE;
        }
    
        try
        {
            XJVulkanCommandPool::BeginCommandBuffer(commandBuffer);
        }
        catch (...)
        {
            DiscardDefaultCommandBuffer(commandBuffer);
            throw;
        }
        return commandBuffer;
    }       
    void XJVulkanDevice::DiscardDefaultCommandBuffer(VkCommandBuffer& commandBuffer) noexcept
    {
        if (mDefaultCmdPool && commandBuffer)
            mDefaultCmdPool->FreeCommandBuffer(commandBuffer);
    }

    void XJVulkanDevice::SubmitAndEndOneDefaultCommandBuffer(VkCommandBuffer& commandBuffer)
    {
        if (!commandBuffer || !mDefaultCmdPool)
        {
            spdlog::error("Upload requires a valid command buffer and default command pool.");
            throw std::runtime_error("Invalid upload command");
        }
        try
        {
            XJVulkanCommandPool::EndCommandBuffer(commandBuffer);
            const auto result = mLifetimeManager.SubmitUpload(
                mDefaultCmdPool->XJGetCommandPool(), commandBuffer);
            if (result != VK_SUCCESS)
            {
                spdlog::error("Upload submission failed: {}", vk_result_string(result));
                throw std::runtime_error("Upload submission failed");
            }
        }
        catch (...)
        {
            // 仅提交成功后所有权才会移交给 Timeline。
            DiscardDefaultCommandBuffer(commandBuffer);
            throw;
        }
    }

}
