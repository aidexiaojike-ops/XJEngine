#include "Render/XJRenderer.h"

#include "XJApplication.h"
#include "Graphic/XJVulkanQueue.h"
#include "Graphic/XJVulkanPipeline.h"
#include "Graphic/VulkanCommon.h"
#include "Graphic/XJVulkanBuffer.h"
#include "Render/XJRenderTarget.h"


namespace XJ
{
    XJRenderer::XJRenderer(/* args */)
    {
        XJ::XJRenderContext *kRenderContext = XJApplication::XJGetAppContext()->renderContext;
        XJ::XJVulkanDevice* kDevice = kRenderContext->XJGetDevice();
         // 创建同步对象
        mImageAvailableSemaphores.resize(RENDERER_NUM_BUFFER);
        // mAcquireFences.resize(RENDERER_NUM_BUFFER);     // 新增：图像获取围栏
        mSubmitFences.resize(RENDERER_NUM_BUFFER);      // 修改：队列提交围栏
        // 创建信号量
        VkSemaphoreCreateInfo semaphoreInfo{};
        semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        semaphoreInfo.pNext = nullptr;
        semaphoreInfo.flags = 0;
        // 创建围栏，初始状态为有信号量
        VkFenceCreateInfo fenceInfo{};
        fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        fenceInfo.pNext = nullptr;
        fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;

        for (size_t i = 0; i < RENDERER_NUM_BUFFER; i++)
        {
            XJDebug_Log(vkCreateSemaphore(kDevice->XJGetDevice(), &semaphoreInfo, nullptr, &mImageAvailableSemaphores[i]));//创建信号量
            // XJDebug_Log(vkCreateFence(kDevice->XJGetDevice(), &fenceInfo, nullptr, &mAcquireFences[i]));  // 新增
            XJDebug_Log(vkCreateFence(kDevice->XJGetDevice(), &fenceInfo, nullptr, &mSubmitFences[i]));   // 修改
        }
    }
    
    XJRenderer::~XJRenderer()
    {
        XJ::XJRenderContext *kRenderContext = XJApplication::XJGetAppContext()->renderContext;
        XJ::XJVulkanDevice* kDevice = kRenderContext->XJGetDevice();
        for(int i = 0; i < RENDERER_NUM_BUFFER; i++)
        {
            vkDestroySemaphore(kDevice->XJGetDevice(), mImageAvailableSemaphores[i], nullptr);
            // vkDestroyFence(kDevice->XJGetDevice(), mAcquireFences[i], nullptr);  // 新增
            vkDestroyFence(kDevice->XJGetDevice(), mSubmitFences[i], nullptr);   // 修改
        }
        for (auto semaphore : mPresentReady)
            vkDestroySemaphore(kDevice->XJGetDevice(), semaphore, nullptr);
    }

    XJFrameAcquireResult XJRenderer::XJRendererBegin(const std::vector<VkCommandBuffer>& commandBuffers)
    {
        XJFrameAcquireResult result{};

        XJ::XJRenderContext *kRenderCxt = XJ::XJApplication::XJGetAppContext()->renderContext;
        XJ::XJVulkanDevice *kDevice = kRenderCxt->XJGetDevice();
        XJ::XJVulkanSwapchain *kSwapchain = kRenderCxt->XJGetSwapchain();
        XJApplication::XJGetAppContext()->renderFrameSlot = mCurrentBuffer;
        
        // 等待上一帧的提交围栏完成  
        //VkResult fenceResult = vkWaitForFences(kDevice->XJGetDevice(), RENDERER_NUM_BUFFER, mSubmitFences.data(), VK_TRUE, UINT64_MAX);//等待上一帧的提交围栏完成
        //排除陷入无线循环
        constexpr uint64_t FENCE_WAIT_TIMEOUT_NS = 1'000'000'000; // 1 second

        VkFence& submitFence = mSubmitFences[mCurrentBuffer];

        // 只等待当前 CPU 即将复用的帧槽位。
        // 不等待其他槽位，CPU 可以开始录制下一帧，让双缓冲真正并行。
        VkResult fenceResult = vkWaitForFences(
            kDevice->XJGetDevice(),
            1,
            &submitFence,
            VK_TRUE,
            FENCE_WAIT_TIMEOUT_NS);
        
        if (fenceResult == VK_TIMEOUT)
        {
            spdlog::error(
                "Wait submit fence timeout, frameSlot={}. A previous submit may not have signaled.",
                mCurrentBuffer);
            return result;
        }

        if(fenceResult == VK_ERROR_DEVICE_LOST)
        {
            spdlog::critical("WaitForFences: 设备丢失，无法继续渲染");
            throw std::runtime_error("Vulkan device lost");
        }
        if (fenceResult != VK_SUCCESS)
        {
            spdlog::error("WaitForFences failed: {}", vk_result_string(fenceResult));
            return result;
        }

      

        //交换链 获取图片
        XJSwapchainAcquireResult acquireResult =
                kSwapchain->AcquireImage(mImageAvailableSemaphores[mCurrentBuffer]);
        if (acquireResult.result == VK_ERROR_DEVICE_LOST)
        {
            spdlog::critical("AcquireImage 失败：设备丢失");
            throw std::runtime_error("Vulkan device lost");
        }

        if(acquireResult.recreateNeeded && !acquireResult.acquired)//交换链过期 需要重建
        {

             //重建交换链
            bool recreated  = kSwapchain->ReCreate();

            // 即使 extent 不变，新 swapchain 也拥有全新的 VkImage。
            result.resizeNeeded = recreated;
            
            if (!recreated)
            {
                spdlog::error("{}: 交换链重建失败", __FUNCTION__);
                return result;
            }

           acquireResult = kSwapchain->AcquireImage(
                mImageAvailableSemaphores[mCurrentBuffer]);
        }
        if (acquireResult.result == VK_ERROR_DEVICE_LOST)
        {
            spdlog::critical("Device lost while reacquiring swapchain image.");
            throw std::runtime_error("Vulkan device lost");
        }
        if (!acquireResult.acquired)
        {
            spdlog::error("{}: 获取交换链图片失败，错误码：{}", __FUNCTION__, vk_result_string(acquireResult.result));
            return result;
        }

        if (acquireResult.recreateNeeded)
        {
            result.resizeNeeded = true;
        }
        uint32_t imageIndex = acquireResult.imageIndex;
        // image index 校验
        if (!result.resizeNeeded && imageIndex >= commandBuffers.size())
        {
            spdlog::error("无效的图像索引: {}", imageIndex);
            throw std::runtime_error("Invalid acquired image index");
        }


        result.acquired = true;
        result.imageIndex = static_cast<int32_t>(imageIndex);
        return result;
    }

    

    XJFramePresentResult  XJRenderer::XJRendererEnd(int32_t imageIndex, const std::vector<VkCommandBuffer> &cmdBuffers)
    {
        XJFramePresentResult result{};

        XJ::XJRenderContext *kRenderCxt = XJ::XJApplication::XJGetAppContext()->renderContext;
        XJ::XJVulkanDevice *kDevice = kRenderCxt->XJGetDevice();
        XJ::XJVulkanSwapchain *kSwapchain = kRenderCxt->XJGetSwapchain();

        const auto vkDevice = kDevice->XJGetDevice();
        // The graphics fence does not prove that Present consumed its semaphore.
        // Reacquiring the same image permits reuse. ReCreate waits for all queues.
        if (mPresentGeneration != kSwapchain->XJGetGeneration())
        {
            for (auto semaphore : mPresentReady)
                vkDestroySemaphore(vkDevice, semaphore, nullptr);
            mPresentReady.clear();
            mPresentReady.resize(kSwapchain->XJGetSwapchainImages().size(), VK_NULL_HANDLE);
            mPresentGeneration = kSwapchain->XJGetGeneration();
        }
        if (imageIndex < 0 || static_cast<size_t>(imageIndex) >= mPresentReady.size())
        {
            spdlog::error("Invalid presentation image index {}", imageIndex);
            throw std::runtime_error("Invalid presentation image index");
        }
        auto& ready = mPresentReady[imageIndex];
        if (!ready)
        {
            VkSemaphoreCreateInfo info{};
            info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
            VkSemaphore semaphore{};
            const auto created = vkCreateSemaphore(vkDevice, &info, nullptr, &semaphore);
            if (created != VK_SUCCESS)
            {
                spdlog::error("Create present semaphore failed: {}", vk_result_string(created));
                throw std::runtime_error("Present semaphore creation failed");
            }
            ready = semaphore;
        }

        const VkFence submitFence = mSubmitFences[mCurrentBuffer];
        auto* graphicsQueue = kDevice->XJGetFirstGraphicQueue();
        const auto reset = vkResetFences(vkDevice, 1, &submitFence);
        if (!graphicsQueue || reset != VK_SUCCESS)
        {
            spdlog::error("Cannot prepare graphics submission: {}", vk_result_string(reset));
            throw std::runtime_error("Graphics submission setup failed");
        }
        const auto submit = graphicsQueue->Submit(cmdBuffers,
            {mImageAvailableSemaphores[mCurrentBuffer]}, {ready}, submitFence);
        if (submit != VK_SUCCESS)
        {
            // The acquired image and signalled acquire semaphore cannot be reused on this path.
            spdlog::error("Frame submit failed: {}", vk_result_string(submit));
            throw std::runtime_error("Graphics submission failed");
        }

        const auto presentResult = kSwapchain->Present(static_cast<uint32_t>(imageIndex), {ready});
        if (presentResult.result == VK_ERROR_DEVICE_LOST)
        {
            spdlog::critical("Present 失败：设备丢失");
            throw std::runtime_error("Vulkan device lost");
        }

        if(presentResult.recreateNeeded)
        {

            bool recreated  = kSwapchain->ReCreate();
             //重建交换链
            result.resizeNeeded = recreated;

            if (!recreated)
            {
                spdlog::error("{}: 交换链重建失败", __FUNCTION__);
                return result;
            }
        }
        else if(!presentResult.presented)
        {
            spdlog::error("Present 失败：{}", vk_result_string(presentResult.result));
            throw std::runtime_error("Presentation failed");
        }
        mCurrentBuffer = (mCurrentBuffer + 1) % RENDERER_NUM_BUFFER;

        result.presented = true;
        return result;
    
    }


}
