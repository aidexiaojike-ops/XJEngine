#ifndef XJ_RENDERER_H
#define XJ_RENDERER_H

#include "Render/XJRenderContext.h"

namespace XJ
{
    class XJVulkanPipeline;
    class XJRenderTarget;

    #define RENDERER_NUM_BUFFER  2 //双buffer


    struct XJFrameAcquireResult//帧获取结果
    {
        bool acquired = false;
        bool resizeNeeded = false;
        int32_t imageIndex = -1;
    };

    struct XJFramePresentResult//帧显示结果
    {
        bool presented = false;
        bool resizeNeeded = false;
    };

    class XJRenderer
    {
        private:
            XJRenderContext& mRenderContext;
            uint32_t mCurrentBuffer = 0; // 当前缓冲区索引

            VkSampleCountFlagBits mSampleCount = VK_SAMPLE_COUNT_1_BIT; // 多重采样数量

            std::vector<VkSemaphore> mImageAvailableSemaphores;//图像可用信号量
            std::vector<VkSemaphore> mPresentReady;//每张交换链图片一个 Present 等待信号量
            // std::vector<VkFence> mAcquireFences;  // 用于图像获取
            std::vector<VkFence> mSubmitFences;   // 用于队列提交

            uint64_t mPresentGeneration = 0;
        public:
            explicit XJRenderer(XJRenderContext& renderContext);
            ~XJRenderer();
          
            XJFrameAcquireResult XJRendererBegin(const std::vector<VkCommandBuffer>& commandBuffers);
            XJFramePresentResult XJRendererEnd(int32_t imageIndex, const std::vector<VkCommandBuffer>& cmdBuffers);
    };
    
  
    
}

#endif
