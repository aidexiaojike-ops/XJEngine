#include "Render/XJSampler.h"


#include "Graphic/XJVulkanTextureSampler.h"
#include "Graphic/XJVulkanDevice.h"

#include <spdlog/spdlog.h>
#include <exception>

namespace XJ
{
    XJSampler::XJSampler(XJVulkanDevice* device, VkFilter filter, VkSamplerAddressMode addressMode)
    {
        if (!device ||
            !device->IsValid() ||
            !device->IsOnRenderThread())
        {
            spdlog::error(
                "XJSampler invalid device or thread.");

            return;
        }

        try
        {
            mTextureSampler =
                std::make_shared<XJVulkanTextureSampler>(
                    device,
                    filter,
                    addressMode);
        }
        catch (const std::exception& e)
        {
            spdlog::error(
                "XJSampler creation failed: {}",
                e.what());

            mTextureSampler.reset();
        }
    }

    XJSampler::~XJSampler() = default;

    VkSampler XJSampler::XJGetSampler() const
    {
        return mTextureSampler ? mTextureSampler->XJGetSampler() : VK_NULL_HANDLE;
    }

    bool XJSampler::IsValid() const
    {
        return mTextureSampler && mTextureSampler->IsValid();
    }
}