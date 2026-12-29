#include "UI/Viewports/XJViewportRenderSurface.h"

#include "Graphic/XJVulkanDevice.h"
#include "Graphic/XJVulkanFrameBuffer.h"
#include "Graphic/XJVulkanRenderPass.h"
#include "Render/XJRenderContext.h"
#include "Render/XJRenderer.h"

#include "imgui_impl_vulkan.h"
#include <spdlog/spdlog.h>

namespace XJ
{
    XJViewportRenderSurface::~XJViewportRenderSurface()
    {
        Shutdown();
    }

    bool XJViewportRenderSurface::Init(XJRenderContext* renderContext, uint32_t width, uint32_t height, bool useDepth)
    {
        Shutdown();

        if (!renderContext)
            return false;

        mRenderContext = renderContext;
        mDevice = renderContext->XJGetDevice();
        mUseDepth = useDepth;
        mWidth = width;
        mHeight = height;

        if (!mDevice)
            return false;

        XJVulkanPhysicalDevices* physicalDevices = renderContext->XJGetPhysicalDevices();
        if (!physicalDevices)
            return false;

        CreateRenderPass(physicalDevices);
        if (!mRenderPass)
            return false;

        VkExtent2D extent{mWidth, mHeight};
        mRenderTarget = std::make_shared<XJRenderTarget>(*renderContext, mRenderPass.get(), 1, extent);
        mNeedDescriptorUpdate = true;
        return true;
    }

    void XJViewportRenderSurface::Shutdown()
    {
        ReleaseDescriptor();
        mRenderTarget.reset();
        mRenderPass.reset();
        mRenderContext = nullptr;
        mDevice = nullptr;
        mNeedDescriptorUpdate = false;
        mPendingResize = false;
        mRenderedThisFrame = false;
    }

    void XJViewportRenderSurface::Resize(uint32_t width, uint32_t height)
    {
        if (width < 64 || height < 64)
            return;

        if (width == mWidth && height == mHeight)
        {
            mPendingResize = false;
            return;
        }

        mPendingResize = true;
        mPendingWidth = width;
        mPendingHeight = height;
    }

    void XJViewportRenderSurface::PrepareBeforeRender()
    {
        mRenderedThisFrame = false;
        if (!mRenderTarget || !mDevice)
        {
            return;
        }

        if (!mPendingResize)
        {
            return;
        }

        const VkExtent2D newExtent
        {
            mPendingWidth,
            mPendingHeight
        };

        // 先验证新 RenderTarget 附件创建成功。
        if (!mRenderTarget->TryResizeOffscreen(newExtent))
        {
            return;
        }

        // 旧 Descriptor 和旧附件会在同一个回收完成点处理。
        ReleaseDescriptor();
        mWidth = mPendingWidth;
        mHeight = mPendingHeight;
        mNeedDescriptorUpdate = true;
        mPendingResize = false;
    }

    void XJViewportRenderSurface::PostRender()
    {
        if (mNeedDescriptorUpdate && mRenderedThisFrame)
        {
            RecreateDescriptor();
        }
    }

    bool XJViewportRenderSurface::BeginRender(VkCommandBuffer cmd)
    {
        if (!mRenderTarget || !cmd)
            return false;

        return mRenderTarget->BeginRenderTarget(cmd);
    }

    void XJViewportRenderSurface::EndRender(VkCommandBuffer cmd)
    {
        if (!mRenderTarget || !cmd)
        {
            return;
        }

        mRenderTarget->EndRenderTarget(cmd);
        mRenderedThisFrame = true;
    }

    void XJViewportRenderSurface::RenderMaterialSystem(VkCommandBuffer cmd)
    {
        if (mRenderTarget)
            mRenderTarget->RenderMaterialSystem(cmd);
    }

    void XJViewportRenderSurface::SetCamera(XJEntity* camera)
    {
        if (!mRenderTarget)
            return;

        if (camera)
        {
            // RenderTarget 只保存相机 UUID，不长期持有 XJEntity 裸指针。
            mRenderTarget->XJSetCamera(camera);
        }
        else
        {
            // 相机被删除或场景卸载时必须主动清空旧 UUID，
            // 不能因为 camera == nullptr 就跳过设置。
            mRenderTarget->XJClearCamera();
        }
    }

    void XJViewportRenderSurface::SetScene(XJScene* scene, XJScene* cameraSource)
    {
        if(mRenderTarget)
        {
            mRenderTarget->SetScene(scene, cameraSource);
        }
    }

    void XJViewportRenderSurface::CreateRenderPass(XJVulkanPhysicalDevices* physicalDevices)
    {
        VkFormat colorFormat = mDevice->XJGetSettings().surfaceFormat;

        Attachment colorAttachment{};
        colorAttachment.format = colorFormat;
        colorAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
        colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        colorAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        colorAttachment.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        colorAttachment.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;

        std::vector<Attachment> attachments{colorAttachment};
        std::vector<uint32_t> depthAttachments;

        if (mUseDepth)
        {
            Attachment depthAttachment{};
            depthAttachment.format = mDevice->XJGetSettings().depthFormat;
            depthAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
            depthAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            depthAttachment.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
            depthAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            depthAttachment.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
            depthAttachment.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;

            attachments.push_back(depthAttachment);
            depthAttachments.push_back(1);
        }

        std::vector<RenderSubPass> subpasses =
        {
            {
                .colorAttachments = {0},
                .depthStencilAttachments = depthAttachments,
                .resolveAttachments = {},
                .sampleCount = VK_SAMPLE_COUNT_1_BIT
            }
        };

        mRenderPass = std::make_shared<XJVulkanRenderPass>(mDevice, physicalDevices, attachments, subpasses);
    }

    void XJViewportRenderSurface::RecreateDescriptor()
    {
        if (!mRenderTarget)
        {
            return;
        }

        XJVulkanFrameBuffer* frameBuffer = mRenderTarget->XJGetCurrentFrameBuffer();
        if (!frameBuffer)
        {
            return;
        }

        VkImageView imageView = frameBuffer->XJGetColorImageViewHandle(0);
        if (imageView == VK_NULL_HANDLE)
        {
            return;
        }

        VkDescriptorSet newDescriptor = ImGui_ImplVulkan_AddTexture(imageView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        if (newDescriptor == VK_NULL_HANDLE)
        {
            spdlog::error("Create viewport ImGui descriptor failed.");
            return;
        }

        ReleaseDescriptor();
        mDescriptorSet = newDescriptor;
        mNeedDescriptorUpdate = false;
    }

    void XJViewportRenderSurface::ReleaseDescriptor()
    {
        if (mDescriptorSet == VK_NULL_HANDLE)
        {
            return;
        }

        if (!mDevice || !mDevice->IsValid())
        {
            spdlog::critical("Viewport descriptor outlived Vulkan device.");
            std::terminate();
        }

        const VkDescriptorSet oldDescriptor = mDescriptorSet;
        auto& lifetime = mDevice->XJGetLifetimeManager();
        lifetime.EnqueueRelease(XJGPUReleasePhase::ExternalDescriptor,
            [oldDescriptor]() noexcept
            {
                ImGui_ImplVulkan_RemoveTexture(
                    oldDescriptor);
            });

        mDescriptorSet = VK_NULL_HANDLE;
    }

}
