#include "Render/Resource/XJSamplerFactory.h"
#include "Render/XJSampler.h"
#include "Graphic/XJVulkanDevice.h"

#include <spdlog/spdlog.h>

namespace XJ
{
    std::shared_ptr<XJSampler> XJSamplerFactory::Create(XJVulkanDevice* device, const XJSamplerResourceKey& key)
    {
        if (!device ||
            !device->IsValid() ||
            !device->IsOnRenderThread())
        {
            spdlog::error(
                "SamplerFactory invalid device or thread.");

            return nullptr;
        }

        auto sampler =
            std::make_shared<XJSampler>(
                device,
                key.Filter,
                key.AddressMode);

        if (!sampler->IsValid())
            return nullptr;

        return sampler;
    }
}