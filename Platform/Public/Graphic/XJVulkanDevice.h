#ifndef XJ_VULKAN_DEVICE_H
#define XJ_VULKAN_DEVICE_H

#include <cstdint>
#include <memory>
#include <vector>
#include "Graphic/VulkanCommon.h"
#include "Graphic/XJVulkanQueue.h"
#include "Graphic/XJGPUResourceLifetimeManager.h"
#include <thread>
//逻辑设备

namespace XJ
{   

    // class XJVulkanQueue;

    class XJVulkanCommandPool;
    class XJVulkanPhysicalDevices;

    struct VkSettings//创建逻辑设备的时候做存储
    {
        VkFormat surfaceFormat = VK_FORMAT_B8G8R8A8_UNORM;
        //VkFormat surfaceFormat = VK_FORMAT_B8G8R8_UNORM;
        VkFormat depthFormat = VK_FORMAT_D32_SFLOAT; // 深度格式
        VkPresentModeKHR presentMode = VK_PRESENT_MODE_IMMEDIATE_KHR;
        uint32_t swapchainImageCount = 3;
    };
    
    class XJVulkanDevice
    {
      
        public:
            XJVulkanDevice(XJVulkanPhysicalDevices* physicalDevices, uint32_t graphicsQueueCount, uint32_t presentQueueCount, const VkSettings &settings = {});
            ~XJVulkanDevice();
            XJVulkanDevice(const XJVulkanDevice&) = delete;
            XJVulkanDevice& operator=(const XJVulkanDevice&) = delete;
            
            // 可选：提供获取Device的接口
            VkDevice XJGetDevice() const { return mDevice; }
            bool IsValid() const { return mDevice != VK_NULL_HANDLE; }
            void WaitIdle() const;
            VkSettings XJGetSettings() { return settings;}
            VkPipelineCache XJGetPipelineCache() const { return mPipelineCache; }


            XJVulkanQueue* XJGetGraphicQueue(uint32_t index) const { return index < mGraphicQueue.size() ? mGraphicQueue[index].get() : nullptr; }
            XJVulkanQueue* XJGetFirstGraphicQueue() const { return XJGetGraphicQueue(0); }
            XJVulkanQueue* XJGetPresentQueue(uint32_t index) const { return index < mPresentQueue.size() ? mPresentQueue[index].get() : nullptr; }
            XJVulkanQueue* XJGetFirstPresentQueue() const { return XJGetPresentQueue(0); }

            XJVulkanCommandPool *XJGetDefaultCmdPool() const { return mDefaultCmdPool.get(); }


            int32_t XJGetMemoryIndex( VkMemoryPropertyFlags memoryPropertyFlags, uint32_t memoryTypeBits) const;
            VkCommandBuffer CreateAndBeginOneDefaultCommandBuffer();//开始单个命令缓冲区
            // 异步提交到第一条图形队列，完成后由 Timeline 回收命令缓冲区。
            void SubmitAndEndOneDefaultCommandBuffer(VkCommandBuffer& commandBuffer);
            void DiscardDefaultCommandBuffer(VkCommandBuffer& commandBuffer) noexcept;

            XJGPUResourceLifetimeManager& XJGetLifetimeManager() noexcept
            {
                return mLifetimeManager;
            }

            const XJGPUResourceLifetimeManager& XJGetLifetimeManager() const noexcept
            {
                return mLifetimeManager;
            }

            bool IsOnRenderThread() const noexcept
            {
                return std::this_thread::get_id() == mRenderThreadId;
            }

            std::thread::id GetRenderThreadId() const noexcept
            {
                return mRenderThreadId;
            }

        private:
            void InitializeGraphicsResources();
            void DestroyDevice() noexcept;
            void CreatePipelineCache();//创建管线缓存
            void CreateDefaultCommandPool();//创建默认命令池

            VkDevice mDevice = VK_NULL_HANDLE;
            XJVulkanPhysicalDevices *mPhysicalDevices;

            std::vector<std::shared_ptr<XJVulkanQueue>> mGraphicQueue;
            std::vector<std::shared_ptr<XJVulkanQueue>> mPresentQueue;
            std::shared_ptr<XJVulkanCommandPool> mDefaultCmdPool;

            VkSettings settings;

            VkPipelineCache mPipelineCache = VK_NULL_HANDLE;
            XJGPUResourceLifetimeManager mLifetimeManager;


            // 当前设备的默认 CommandPool 和 Queue
            // 由创建该设备的渲染线程使用。
            //
            // 第一阶段限制 GPU 资源上传只能在该线程执行。
            const std::thread::id mRenderThreadId = std::this_thread::get_id();
    }; 
    
}


#endif
