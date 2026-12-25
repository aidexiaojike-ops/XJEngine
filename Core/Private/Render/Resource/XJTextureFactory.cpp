#include "Render/Resource/XJTextureFactory.h"

#include "Graphic/XJVulkanDevice.h"

#include <spdlog/spdlog.h>

#include <limits>
#include <exception>

namespace XJ
{
    std::shared_ptr<XJTexture> XJTextureFactory::CreateTextureFromAsset(XJVulkanDevice* device, const XJTextureAsset& asset, const XJTextureCreateInfo& createInfo)
    {
        if (!device ||
            !device->IsValid() ||
            !device->IsOnRenderThread())
        {
            spdlog::error(
                "TextureFactory requires a valid "
                "render-thread device.");

            return nullptr;
        }

        if (asset.Width == 0 ||
            asset.Height == 0)
        {
            spdlog::error(
                "Invalid texture extent: {}x{}",
                asset.Width,
                asset.Height);

            return nullptr;
        }

        constexpr size_t bytesPerPixel = 4;

        const size_t maxSize =
            (std::numeric_limits<size_t>::max)();

        if (static_cast<size_t>(asset.Width) >
            maxSize / bytesPerPixel / asset.Height)
        {
            spdlog::error(
                "Texture pixel size overflow.");

            return nullptr;
        }

        const size_t expectedSize =
            static_cast<size_t>(asset.Width) *
            static_cast<size_t>(asset.Height) *
            bytesPerPixel;

        if (asset.Pixels.size() != expectedSize)
        {
            spdlog::error(
                "Invalid texture pixel size: "
                "expected={}, actual={}",
                expectedSize,
                asset.Pixels.size());

            return nullptr;
        }

        try
        {
            auto texture =
                std::make_shared<XJTexture>(
                    device,
                    asset.Width,
                    asset.Height,
                    asset.Pixels.data(),
                    createInfo.Format);

            if (!texture->IsValid())
                return nullptr;

            return texture;
        }
        catch (const std::exception& e)
        {
            spdlog::error(
                "GPU texture creation failed: {}",
                e.what());

            return nullptr;
        }
    }


    std::shared_ptr<XJTexture> XJTextureFactory::CreateSolidColorTexture(XJVulkanDevice* device, RGBAColor color)
    {
        try
        {
            auto texture =
                std::make_shared<XJTexture>(
                    device,
                    1,
                    1,
                    &color,
                    VK_FORMAT_R8G8B8A8_UNORM);

            if (!texture->IsValid())
                return nullptr;

            return texture;
        }
        catch (const std::exception& e)
        {
            spdlog::error(
                "Solid color texture creation failed: {}",
                e.what());

            return nullptr;
        }
    }
}