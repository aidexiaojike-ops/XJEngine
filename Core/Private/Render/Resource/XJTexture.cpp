#include "Render/Resource/XJTexture.h"
#include "Graphic/XJVulkanBuffer.h"
#include "Graphic/XJVulkanImage.h"
#include "Graphic/XJVulkanImageView.h"
#include "Graphic/XJVulkanDevice.h"

#include <spdlog/spdlog.h>
#include "Asset/Importer/XJTextureImporter.h"

#include <thread>
#include <limits>

namespace XJ
{
    XJTexture::XJTexture(XJVulkanDevice* device, uint32_t width, uint32_t height, const void* pixels, VkFormat format)
    : mFormat(format),  mWidth(width),  mHeight(height)
    {
        if (!device ||
            !device->IsValid() ||
            !device->IsOnRenderThread())
        {
            spdlog::error(
                "XJTexture creation requires a valid "
                "render-thread device.");

            return;
        }

        if (mWidth == 0 ||
            mHeight == 0 ||
            !pixels)
        {
            spdlog::error(
                "XJTexture invalid input: {}x{}",
                mWidth,
                mHeight);

            return;
        }

        // 当前 TextureAsset 的像素布局固定为 RGBA8。
        // 其他格式需要独立处理像素大小和上传方式。
        if (mFormat != VK_FORMAT_R8G8B8A8_UNORM &&
            mFormat != VK_FORMAT_R8G8B8A8_SRGB)
        {
            spdlog::error(
                "Unsupported texture format: {}",
                static_cast<int>(mFormat));

            return;
        }

        constexpr size_t bytesPerPixel = 4;

        const size_t maxSize =
            (std::numeric_limits<size_t>::max)();

        // 防止 width * height * 4 溢出。
        if (static_cast<size_t>(mWidth) >
            maxSize / bytesPerPixel / mHeight)
        {
            spdlog::error(
                "Texture size overflow.");

            return;
        }

        const size_t size =
            static_cast<size_t>(mWidth) *
            static_cast<size_t>(mHeight) *
            bytesPerPixel;

        CreateImage(device, size, pixels);
    }
    XJTexture::~XJTexture()
    {
        // ImageView 依赖 Image，先释放 view 再释放 image。
        // 不在析构里重新从全局 context 取 device，避免 Stop 后全局指针已清空时崩溃。
        mImageView.reset();
        mImage.reset();
    }

    bool XJTexture::IsValid() const
    {
        return mWidth > 0 &&
               mHeight > 0 &&
               mImage &&
               mImage->IsValid() &&
               mImageView &&
               mImageView->XJGetImageView() != VK_NULL_HANDLE;
    }

    void XJTexture::CreateImage(XJVulkanDevice* kDevice, size_t size, const void* data)
    {
        if (!kDevice ||
            !kDevice->IsValid() ||
            !kDevice->IsOnRenderThread() ||
            size == 0 ||
            !data)
        {
            spdlog::error(
                "XJTexture::CreateImage invalid input.");

            return;
        }

        // 后面继续使用现有的图像创建代码。
        if (size == 0 || !data)
        {
            spdlog::error("XJTexture::CreateImage failed: invalid pixel data.");
            return;
        }

        if (!kDevice || !kDevice->IsValid())
        {
            spdlog::error("XJTexture::CreateImage failed: device is invalid");
            return;
        }
        // 创建 Vulkan 图像（大小为 mWidth x mHeight，格式为 mFormat，包含两种用途：传输目标和可采样）
        mImage = std::make_shared<XJVulkanImage>(kDevice, VkExtent3D{ mWidth, mHeight, 1 }, 
                 mFormat, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, 
                 VK_SAMPLE_COUNT_1_BIT);
                 
        if (!mImage || !mImage->IsValid())
        {
            spdlog::error("XJTexture::CreateImage failed: image creation failed.");
            mImage.reset();
            return;
        }
        // 创建图像视图
        mImageView = std::make_shared<XJVulkanImageView>(kDevice, mImage->XJGetImage(), mFormat, VK_IMAGE_ASPECT_COLOR_BIT);
        if (!mImageView || mImageView->XJGetImageView() == VK_NULL_HANDLE)
        {
            spdlog::error("XJTexture::CreateImage failed: image view creation failed.");
            mImageView.reset();
            mImage.reset();
            return;
        }

        // copy data to buffer
        std::shared_ptr<XJVulkanBuffer> kStageBuffer = std::make_shared<XJVulkanBuffer>(kDevice, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, size, data, true);

        // copy buffer to image
         // UNDEFINED -> TRANSFER_DST -> copy -> SHADER_READ_ONLY_OPTIMAL
        // 将图像的布局转换为可进行传输的状态
        VkCommandBuffer cmdBuffer = kDevice->CreateAndBeginOneDefaultCommandBuffer();

        if (cmdBuffer == VK_NULL_HANDLE)
        {
            spdlog::error("XJTexture::CreateImage failed: command buffer is null.");
            mImageView.reset();
            mImage.reset();
            return;
        }
        if (!XJVulkanImage::TransitionLayout(
            cmdBuffer,
            mImage->XJGetImage(),
            mImage->XJGetFormat(),
            VK_IMAGE_LAYOUT_UNDEFINED,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL))
        {
            spdlog::error("XJTexture::CreateImage failed: transition to transfer layout failed.");
            kDevice->DiscardDefaultCommandBuffer(cmdBuffer);
            mImageView.reset();
            mImage.reset();
            return;
        }
        // 将缓冲区中的数据拷贝到 Vulkan 图像
        mImage->CopyFromBuffer(cmdBuffer, kStageBuffer.get());
          // 将图像的布局转换为着色器只读状态
        if (!XJVulkanImage::TransitionLayout(
            cmdBuffer,
            mImage->XJGetImage(),
            mImage->XJGetFormat(),
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL))
        {
            spdlog::error("XJTexture::CreateImage failed: transition to shader-read layout failed.");
            kDevice->DiscardDefaultCommandBuffer(cmdBuffer);
            mImageView.reset();
            mImage.reset();
            return;
        }
         // 提交命令缓冲区
        kDevice->SubmitAndEndOneDefaultCommandBuffer(cmdBuffer);
        // CPU 释放引用，暂存缓冲区由 Timeline 在上传完成后回收。
        kStageBuffer.reset();
    }
}
