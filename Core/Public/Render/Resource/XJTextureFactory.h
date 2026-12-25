#ifndef XJ_TEXTURE_FACTORY_H
#define XJ_TEXTURE_FACTORY_H

#include "Asset/XJTextureAsset.h"

#include "Render/Resource/XJTexture.h"

#include "Render/Resource/XJRenderResourceKey.h"

#include <memory>

namespace XJ
{
    class XJVulkanDevice;

    class XJTextureFactory
    {
        public:

            static std::shared_ptr<XJTexture>
                CreateTextureFromAsset(
                    XJVulkanDevice* device,
                    const XJTextureAsset& asset,
                    const XJTextureCreateInfo&
                        createInfo = {});


            // 创建 1×1 纯色纹理。
            static std::shared_ptr<XJTexture>
                CreateSolidColorTexture(
                    XJVulkanDevice* device,
                    RGBAColor color);
    };
}

#endif