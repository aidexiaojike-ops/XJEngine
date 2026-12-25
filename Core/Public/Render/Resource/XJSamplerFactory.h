#ifndef XJ_SAMPLER_FACTORY_H
#define XJ_SAMPLER_FACTORY_H

#include "Render/Resource/XJRenderResourceKey.h"

#include <memory>

namespace XJ
{
    class XJVulkanDevice;
    class XJSampler;


    class XJSamplerFactory
    {
        public:

            static std::shared_ptr<XJSampler> Create(XJVulkanDevice* device, const XJSamplerResourceKey& key);
    };
}

#endif