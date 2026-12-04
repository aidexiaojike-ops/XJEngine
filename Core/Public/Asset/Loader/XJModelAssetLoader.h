#ifndef XJ_MODEL_ASSET_LOADER_H
#define XJ_MODEL_ASSET_LOADER_H

#include "Asset/XJAsset.h"
#include <memory>

namespace XJ
{
    class XJAssetRegistry;
    class XJModelAsset;

    class XJModelAssetLoader
    {
        public:
            static std::shared_ptr<const XJModelAsset> Load(XJAssetHandle handle, const XJAssetRegistry& registry);
    };
}

#endif