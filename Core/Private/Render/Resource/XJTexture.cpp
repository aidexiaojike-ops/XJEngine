#include "Render/Resource/XJTexture.h"
#include "Graphic/XJGPUResourceFactory.h"
#include "Graphic/XJGPUUploadManager.h"
#include "Graphic/XJVulkanImage.h"
#include "Graphic/XJVulkanImageView.h"
#include "Graphic/XJVulkanDevice.h"

#include <spdlog/spdlog.h>
#include <limits>
#include <utility>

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
        auto image = XJGPUResourceFactory::CreateTextureImage(kDevice, {mWidth, mHeight}, mFormat);
        if (!image)
        {
            spdlog::error("XJTexture::CreateImage failed: image creation failed.");
            return;
        }

        auto view = XJGPUResourceFactory::CreateColorView(kDevice, *image);
        if (!view)
        {
            spdlog::error("XJTexture::CreateImage failed: image view creation failed.");
            return;
        }

        // 上传成功提交后再发布资源，失败时局部对象按视图、图像的顺序释放。
        if (!XJGPUUploadManager::UploadTexture(*image, data, size))
        {
            spdlog::error("XJTexture::CreateImage failed: texture upload failed.");
            return;
        }

        mImage = std::move(image);
        mImageView = std::move(view);
    }
}
