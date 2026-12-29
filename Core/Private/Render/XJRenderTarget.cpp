#include "Render/XJRenderTarget.h"
#include "Graphic/XJGPUResourceFactory.h"
#include "Graphic/XJVulkanFrameBuffer.h"
#include "Graphic/XJVulkanRenderPass.h"
#include "Graphic/XJVulkanImage.h"
#include "spdlog/spdlog.h"
#include "Graphic/XJVulkanDepthImage.h"
#include "ECS/XJEntity.h"
#include "ECS/XJScene.h"
#include "ECS/Component/XJCameraComponent.h"

#include <stdexcept>

namespace XJ
{
    XJRenderTarget::XJRenderTarget(XJRenderContext& context, XJVulkanRenderPass* renderPass)
        : mRenderContext(context), mRenderPass(renderPass)
    {
        if (!mRenderPass)
        {
            spdlog::error("XJRenderTarget constructor failed: render pass is null.");
            throw std::invalid_argument("XJRenderTarget requires a valid render pass");
        }

        XJVulkanSwapchain* swapchain = mRenderContext.XJGetSwapchain();
        if (!swapchain)
        {
            spdlog::error("XJRenderTarget constructor failed: swapchain is null.");
            throw std::runtime_error("XJRenderTarget requires a valid swapchain");
        }

        mBufferCount = static_cast<uint32_t>(swapchain->XJGetSwapchainImages().size());
        mExtent = {swapchain->XJGetWidth(), swapchain->XJGetHeight()};
        bSwapchainTarget = true;

        Init();
        ReCreate();

        if (mFrameBuffers.empty())
        {
            spdlog::error("XJRenderTarget constructor failed: no framebuffer was created.");
            throw std::runtime_error("XJRenderTarget failed to create framebuffers");
        }
        
    }
    XJRenderTarget::XJRenderTarget(XJRenderContext& context, XJVulkanRenderPass* renderPass,
                                   uint32_t bufferCount, VkExtent2D extent)
        : mRenderContext(context), mRenderPass(renderPass), mBufferCount(bufferCount), mExtent(extent)
    {
        if (!mRenderPass)
        {
            spdlog::error("XJRenderTarget constructor failed: render pass is null.");
            throw std::invalid_argument("XJRenderTarget requires a valid render pass");
        }

        if (mBufferCount == 0 || mExtent.width == 0 || mExtent.height == 0)
        {
            spdlog::error(
                "XJRenderTarget constructor failed: invalid buffer count or extent. count={}, extent={}x{}",
                mBufferCount,
                mExtent.width,
                mExtent.height);
            throw std::invalid_argument("XJRenderTarget requires non-zero buffer count and extent");
        }

        Init();
        ReCreate();

        if (mFrameBuffers.empty())
        {
            spdlog::error("XJRenderTarget constructor failed: no framebuffer was created.");
            throw std::runtime_error("XJRenderTarget failed to create framebuffers");
        }
    }
    XJRenderTarget::~XJRenderTarget()
    {
        for(const auto &item: mMaterialSystemList)
        {
            item->OnDestroy();
        }
        mMaterialSystemList.clear();
    }

    void XJRenderTarget::XJSetCamera(XJEntity* camera)
    {
        // 不保存裸指针，只保存 UUID。camera 之后被销毁也不会留下悬垂指针。
        mCameraId = camera ? camera->XJGetUUID() : XJUUID{0};
    }

    void XJRenderTarget::XJClearCamera()
    {
        mCameraId = XJUUID{0};
    }

    XJEntity* XJRenderTarget::XJGetCamera() const
    {
        if(!mCameraId)
            return nullptr;

        // Play 时可单独指定相机所属场景，解绑后不会误用其他场景的同名 UUID。
        if (!mCameraSource || mCameraSourceLifetime.expired())
            return nullptr;

        return mCameraSource->FindEntityByUUID(mCameraId);
    }

    void XJRenderTarget::Init()
    {
        if (!mRenderPass)
        {
            spdlog::error("XJRenderTarget::Init failed: render pass is null.");
            return;
        }

        const uint32_t attachmentCount = mRenderPass->XJGetAttachmentSize();
        if (attachmentCount == 0)
        {
            spdlog::error("XJRenderTarget::Init failed: render pass has no attachments.");
            return;
        }

        // clear values 数量必须和 render pass attachment 数量一致。
        mClearValues.resize(mRenderPass->XJGetAttachmentSize());
        SetColorClearValue({0.0f, 0.0f, 0.0f, 1.0f});//默认颜色清除值为黑色
        SetDepthClearValue({1.0f, 0});//默认深度清除值为1.0，模板清除值为0
        
    }
    bool XJRenderTarget::UpdateIfNeeded()
    {
        if (bShouldUpdate && !ReCreate())
            return false;
        bShouldUpdate = false;
        return true;
    }
    bool XJRenderTarget::ReCreate()
    {
        if (mExtent.width == 0 || mExtent.height == 0 || mBufferCount == 0)
        {
            spdlog::error("Invalid render target extent or buffer count. ReCreate aborted.");
            return false;
        }
        
        // 检查渲染通道是否有效
        if (!mRenderPass) {
            spdlog::error("Render pass is null in ReCreate");
            return false;
        }
 


        XJVulkanDevice* kDevice = mRenderContext.XJGetDevice();
        XJVulkanSwapchain* kSwapchain = mRenderContext.XJGetSwapchain();
        if (!kDevice || !kDevice->IsValid() || !kDevice->IsOnRenderThread())
        {
            spdlog::error("Render target creation requires a valid render-thread device.");
            return false;
        }

        // Swapchain 生命周期暂时保留独立同步。
        // 离屏 RenderTarget 通过 Timeline 延迟回收。
        if (bSwapchainTarget)
        {
            if (!kSwapchain || kSwapchain->XJGetSwapchainImages().size() < mBufferCount)
            {
                spdlog::error("Swapchain has too few images for the render target.");
                return false;
            }

            VkResult idleResult = vkDeviceWaitIdle(kDevice->XJGetDevice());
            if (idleResult != VK_SUCCESS)
            {
                spdlog::error("Swapchain render target wait idle failed: {}", vk_result_string(idleResult));
                return false;
            }
        }

        const auto& kAttachments = mRenderPass->XJGetAttachments();
        if(kAttachments.empty())
        {
            spdlog::error("Render pass has no attachments. ReCreate aborted.");
            return false;
        }
        // 改为：分析所有附件
        std::vector<int> colorAttachmentIndices;
        std::vector<int> depthAttachmentIndices;
        std::vector<int> resolveAttachmentIndices;

        // 先检查子通道的解析附件引用
        std::vector<bool> isResolveAttachment(kAttachments.size(), false);
        const auto& subPasses = mRenderPass->XJGetSubPasses();
        if (!subPasses.empty()) 
        {
            const auto& firstSubPass = subPasses[0];
            for (uint32_t resolveIdx : firstSubPass.resolveAttachments) {
                if (resolveIdx < kAttachments.size()) {
                    isResolveAttachment[resolveIdx] = true;
                    spdlog::debug("标记为解析附件: 索引{}", resolveIdx);
                }
            }
            
            // 如果没有明确标记，根据特征推断：单采样、颜色格式、最终布局为PRESENT_SRC_KHR
            if (firstSubPass.resolveAttachments.empty() && firstSubPass.sampleCount > VK_SAMPLE_COUNT_1_BIT) {
                for (size_t idx = 0; idx < kAttachments.size(); idx++) {
                    const auto& attach = kAttachments[idx];
                    if (!IsDepthStencilFormat(attach.format) && 
                        attach.samples == VK_SAMPLE_COUNT_1_BIT &&
                        attach.finalLayout == VK_IMAGE_LAYOUT_PRESENT_SRC_KHR) {
                        isResolveAttachment[idx] = true;
                        spdlog::debug("推断为解析附件: 索引{}", idx);
                    }
                }
            }
        }

        for (size_t idx = 0; idx < kAttachments.size(); idx++) 
        {
            const auto& attach = kAttachments[idx];
            if (IsDepthStencilFormat(attach.format)) 
            {
                depthAttachmentIndices.push_back(idx);
                spdlog::debug("深度附件[{}]: format={}", idx, vk_format_string(attach.format));
            } 
            else if (isResolveAttachment[idx])
            {
                resolveAttachmentIndices.push_back(idx);
                spdlog::debug("解析附件[{}]: format={}, samples={}",
                             idx, vk_format_string(attach.format), static_cast<int>(attach.samples));
            }
            else 
            {
                colorAttachmentIndices.push_back(idx);
                spdlog::debug("颜色附件[{}]: format={}, samples={}",
                             idx, vk_format_string(attach.format), static_cast<int>(attach.samples));
            }
        }

        spdlog::debug("附件分析：总数={}, 颜色={}, 深度={}, 解析={}",
                      kAttachments.size(), colorAttachmentIndices.size(),
                      depthAttachmentIndices.size(), resolveAttachmentIndices.size());
        for (int idx : colorAttachmentIndices) 
        {
            const auto& attach = kAttachments[idx];
            spdlog::debug("颜色附件[{}]: format={}, finalLayout={}, samples={}",
                          idx, vk_format_string(attach.format),
                          vk_image_layout_string(attach.finalLayout), static_cast<int>(attach.samples));
        }
        
        // 验证附件数量与渲染通道匹配
        if (colorAttachmentIndices.empty()) {
            spdlog::error("没有找到颜色附件");
            return false;
        }

        // 全部帧槽创建成功后再替换，任何一个附件失败都保留原有资源。
        std::vector<std::shared_ptr<XJVulkanFrameBuffer>> newFrameBuffers;
        std::vector<std::shared_ptr<XJVulkanDepthImage>> newDepthImages;
        newFrameBuffers.reserve(mBufferCount);
        for (uint32_t i = 0; i < mBufferCount; ++i)
        {
            std::vector<std::shared_ptr<XJVulkanImage>> frameColorImages;
            std::shared_ptr<XJVulkanDepthImage> depthImage;
            std::shared_ptr<XJVulkanImage> resolveImage;

            // 只有最终用于呈现的单采样附件才借用交换链图像。
            for (int colorIdx : colorAttachmentIndices)
            {
                const Attachment& color = kAttachments[colorIdx];
                const bool present = bSwapchainTarget &&
                    color.samples == VK_SAMPLE_COUNT_1_BIT &&
                    color.finalLayout == VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

                auto image = present
                    ? XJGPUResourceFactory::WrapSwapchainImage(
                        kDevice, kSwapchain->XJGetSwapchainImages()[i], mExtent, color)
                    : XJGPUResourceFactory::CreateAttachmentImage(kDevice, mExtent, color);
                if (!image)
                {
                    spdlog::error("颜色附件创建失败: 索引{}", colorIdx);
                    return false;
                }
                frameColorImages.push_back(std::move(image));
            }

            if (!depthAttachmentIndices.empty())
            {
                const Attachment& depth = kAttachments[depthAttachmentIndices.front()];
                depthImage = XJGPUResourceFactory::CreateDepthImage(
                    kDevice, mRenderContext.XJGetPhysicalDevices(), mExtent, depth.samples);
                if (!depthImage)
                {
                    spdlog::error("深度图像创建失败，格式: {}, 采样数: {}",
                        vk_format_string(depth.format), static_cast<int>(depth.samples));
                    return false;
                }
                newDepthImages.push_back(depthImage);
            }

            // 离屏 MSAA 解析到自己的单采样图像，窗口则解析到当前交换链图像。
            if (!resolveAttachmentIndices.empty())
            {
                const int resolveIdx = resolveAttachmentIndices.front();
                const Attachment& resolve = kAttachments[resolveIdx];
                resolveImage = bSwapchainTarget
                    ? XJGPUResourceFactory::WrapSwapchainImage(
                        kDevice, kSwapchain->XJGetSwapchainImages()[i], mExtent, resolve)
                    : XJGPUResourceFactory::CreateAttachmentImage(kDevice, mExtent, resolve);
                if (!resolveImage)
                {
                    spdlog::error("Resolve attachment image creation failed: index={}", resolveIdx);
                    return false;
                }
            }

            auto framebuffer = XJGPUResourceFactory::CreateFrameBuffer(
                kDevice, mRenderPass, mExtent, frameColorImages, depthImage, resolveImage);
            if (!framebuffer)
            {
                spdlog::error("帧缓冲创建失败: 索引{}", i);
                return false;
            }
            newFrameBuffers.push_back(std::move(framebuffer));
        }

        mFrameBuffers = std::move(newFrameBuffers);
        mDepthImages = std::move(newDepthImages);
        return true;
    }

    bool XJRenderTarget::BeginRenderTarget(VkCommandBuffer commandBuffer)
    {
        if (!commandBuffer)
        {
            spdlog::error("BeginRenderTarget failed: command buffer is null.");
            return false;
        }

        if (!mRenderPass)
        {
            spdlog::error("BeginRenderTarget failed: render pass is null.");
            return false;
        }

        if (bBeginRenderTarget)
        {
            spdlog::error("BeginRenderTarget failed: render target is already begun.");
            return false;
        }

        if (bShouldUpdate)
        {
            // 不在命令录制路径里 ReCreate。ReCreate 内部会 vkDeviceWaitIdle，
            // 如果 BeginRenderTarget 隐式触发，会造成帧内整管线停顿。
            spdlog::warn("BeginRenderTarget skipped: render target needs update. Call UpdateIfNeeded at frame boundary.");
            return false;
        }

        if (mFrameBuffers.empty())
        {
            spdlog::error("BeginRenderTarget failed: no framebuffers available.");
            return false;
        }

        XJEntity* camera = XJGetCamera();
        if (XJEntity::HasComponent<XJCameraComponent>(camera) && mExtent.width > 0 && mExtent.height > 0)
        {
            camera->GetComponent<XJCameraComponent>().XJSetAspectRatio(
                mExtent.width * 1.0f / mExtent.height);
        }

        if(bSwapchainTarget)
        {
             XJVulkanSwapchain* swapchain = mRenderContext.XJGetSwapchain();//获取交换链对象

             mCurrentBufferIndex = swapchain->XJGetCurrentImageIndex();//获取当前交换链图片索引
        }
        else
        {
             mCurrentBufferIndex = (mCurrentBufferIndex + 1) % mBufferCount;//循环使用帧缓冲索引
        }
        if (mCurrentBufferIndex >= mFrameBuffers.size()) 
        {
            spdlog::error("Current buffer index {} out of range (max {})", 
                          mCurrentBufferIndex, mFrameBuffers.size());
            mCurrentBufferIndex = 0; // 重置为安全值
        }
        // 获取当前帧缓冲区并验证有效性
        XJ::XJVulkanFrameBuffer* kFrameBuffer =  XJGetCurrentFrameBuffer();
        if(!kFrameBuffer || !kFrameBuffer -> IsValid())
        {
            spdlog::error("无效的帧缓冲区，跳过渲染通道开始");
            bBeginRenderTarget = false;
            return false; // 不设置 bBeginRenderTarget = true
        }
        // 尝试开始渲染通道
        if(mRenderPass->BeginRenderPass(commandBuffer, kFrameBuffer, mClearValues))
        {
            bBeginRenderTarget = true;
        }
        else
        {
            spdlog::error("渲染通道开始失败");
            bBeginRenderTarget = false;
        }
        mStatistics.CommandsRecorded = true;

        return bBeginRenderTarget;
    }
    void XJRenderTarget::EndRenderTarget(VkCommandBuffer commandBuffer)
    {
        if(bBeginRenderTarget)
        {
            mRenderPass->EndRenderPass(commandBuffer);
            // 录制完成即可放开 CPU 引用，GPU 句柄仍由 Timeline 延迟回收。
            mRenderWorld.Clear();
            bBeginRenderTarget = false;
        }
        
    }
    //同步缓冲区计数
    void XJRenderTarget::SetExtent(const VkExtent2D extent)
    {
        if (extent.width == 0 || extent.height == 0)
        {
            spdlog::warn("SetExtent ignored: invalid extent {}x{}", extent.width, extent.height);
            return;
        }


        if (bSwapchainTarget)
        {
            if (!mRenderContext.XJGetSwapchain())
            {
                spdlog::error("SetExtent failed: render context or swapchain is null.");
                return;
            }

            XJVulkanSwapchain* swapchain = mRenderContext.XJGetSwapchain();
            mBufferCount = static_cast<uint32_t>(swapchain->XJGetSwapchainImages().size());
        }

        if (mExtent.width == extent.width && mExtent.height == extent.height)
            return;

        mExtent = extent;
        bShouldUpdate = true;
        
    }
    void XJRenderTarget::SetBufferCount(uint32_t bufferCount)
    {
        if (bufferCount == 0)
        {
            spdlog::warn("SetBufferCount ignored: bufferCount is zero.");
            return;
        }

        if (mBufferCount == bufferCount)
            return;

        mBufferCount = bufferCount;
        bShouldUpdate = true;
    }
    void XJRenderTarget::SetColorClearValue(VkClearColorValue colorClearValue)
    {
        if (!mRenderPass)
        {
            spdlog::error("SetColorClearValue failed: render pass is null.");
            return;
        }

        std::vector<Attachment> renderPassAttachments = mRenderPass->XJGetAttachments();
        for (size_t i = 0; i < renderPassAttachments.size(); ++i)
        {
            if(!IsDepthStencilFormat(renderPassAttachments[i].format) && renderPassAttachments[i].loadOp == VK_ATTACHMENT_LOAD_OP_CLEAR)
            {
                mClearValues[i].color = colorClearValue;
            }
            
        }
        
    }
    void XJRenderTarget::SetDepthClearValue(VkClearDepthStencilValue depthClearValue)
    {
        if (!mRenderPass)
        {
            spdlog::error("SetColorClearValue failed: render pass is null.");
            return;
        }

        std::vector<Attachment> renderPassAttachments = mRenderPass->XJGetAttachments();
        for (size_t i = 0; i < renderPassAttachments.size(); ++i)
        {
            if(IsDepthStencilFormat(renderPassAttachments[i].format) && renderPassAttachments[i].loadOp == VK_ATTACHMENT_LOAD_OP_CLEAR)
            {
                mClearValues[i].depthStencil = depthClearValue;
            }
            
        }
        
    }
    void XJRenderTarget::SetColorClearValue(uint32_t attachmentIndex, VkClearColorValue colorClearValue)
    {
        if (!mRenderPass)
        {
            spdlog::error("SetColorClearValue failed: render pass is null.");
            return;
        }

        std::vector<Attachment> renderPassAttachments = mRenderPass->XJGetAttachments();
        if (attachmentIndex >= renderPassAttachments.size() || attachmentIndex >= mClearValues.size())
            return;

        if (!IsDepthStencilFormat(renderPassAttachments[attachmentIndex].format) &&
            renderPassAttachments[attachmentIndex].loadOp == VK_ATTACHMENT_LOAD_OP_CLEAR)
        {
            mClearValues[attachmentIndex].color = colorClearValue;
        }
        
    }

    void XJRenderTarget::SetDepthClearValue(uint32_t attachmentIndex, VkClearDepthStencilValue depthClearValue)
    {
        if (!mRenderPass)
        {
            spdlog::error("SetDepthClearValue failed: render pass is null.");
            return;
        }
    
        std::vector<Attachment> renderPassAttachments = mRenderPass->XJGetAttachments();
        if (attachmentIndex >= renderPassAttachments.size() || attachmentIndex >= mClearValues.size())
            return;
    
        if (IsDepthStencilFormat(renderPassAttachments[attachmentIndex].format) &&
            renderPassAttachments[attachmentIndex].loadOp == VK_ATTACHMENT_LOAD_OP_CLEAR)
        {
            mClearValues[attachmentIndex].depthStencil = depthClearValue;
        }
        
    }

    void XJRenderTarget::SetScene(XJScene* scene, XJScene* cameraSource)
    {
        mRenderWorld.Clear();
        mScene = scene;
        mSceneLifetime = scene ? scene->GetLifetimeToken() : std::weak_ptr<void>{};
        mCameraSource = cameraSource ? cameraSource : scene;
        mCameraSourceLifetime = mCameraSource ? mCameraSource->GetLifetimeToken() : std::weak_ptr<void>{};
    }

    void XJRenderTarget::RenderMaterialSystem(VkCommandBuffer cmdBuffer)
    {
        // BeginRenderTarget 已更新相机宽高比，本次绘制的所有系统共享同一份数据。
        mRenderWorld.Build(XJGetScene(), XJGetCamera(), mViewOptions.Mode);
        for (const auto& system : mMaterialSystemList)
            system->OnRender(cmdBuffer, this);
    }

    bool XJRenderTarget::TryResizeOffscreen(VkExtent2D extent)
    {
        if (bSwapchainTarget)
        {
            spdlog::error( "TryResizeOffscreen cannot resize a swapchain target.");
            return false;
        }

        if (bBeginRenderTarget)
        {
            spdlog::error("Cannot resize an active render target.");
            return false;
        }

        if (!mRenderPass ||
            mBufferCount == 0 ||
            extent.width == 0 ||
            extent.height == 0)
        {
            return false;
        }

        if (extent.width == mExtent.width &&
            extent.height == mExtent.height &&
            !bShouldUpdate)
        {
            return true;
        }


        try
        {
            // 使用现有构造函数创建完整的新附件。
            // 临时对象不挂载材质系统，也不绑定 Scene。
            XJRenderTarget candidate(
                mRenderContext,
                mRenderPass,
                mBufferCount,
                extent);


            if (!candidate.IsValid() || candidate.mFrameBuffers.size() != mBufferCount)
            {
                spdlog::error( "Create offscreen target attachments failed.");
                return false;
            }


            // 新附件创建成功后才切换。
            mFrameBuffers.swap( candidate.mFrameBuffers);
            mDepthImages.swap( candidate.mDepthImages);
            mExtent = extent;
            mCurrentBufferIndex = 0;
            bShouldUpdate = false;
            // candidate 析构时释放旧附件的 CPU 所有权。
            // 底层 Vulkan 资源进入 LifetimeManager。
            return true;
        }
        catch (const std::exception& e)
        {
            spdlog::error(
                "Resize offscreen render target failed: {}",
                e.what());

            return false;
        }
    }
}
