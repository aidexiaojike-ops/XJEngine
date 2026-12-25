#ifndef XJ_SAMPLER_H
#define XJ_SAMPLER_H

#include "Graphic/VulkanCommon.h"
#include <memory>

namespace XJ
{
    class XJVulkanTextureSampler;
    class XJVulkanDevice;

    class XJSampler
    {
        private:
            std::shared_ptr<XJVulkanTextureSampler> mTextureSampler;

        public:
            XJSampler(XJVulkanDevice* device, VkFilter filter = VK_FILTER_LINEAR, VkSamplerAddressMode addressMode = VK_SAMPLER_ADDRESS_MODE_REPEAT);
            ~XJSampler();

            VkSampler XJGetSampler() const;
            bool IsValid() const;
    };
}

#endif