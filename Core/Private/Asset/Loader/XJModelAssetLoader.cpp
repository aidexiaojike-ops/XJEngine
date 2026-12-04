#include "Asset/Loader/XJModelAssetLoader.h"
#include "Asset/Importer/XJModelImporter.h"
#include "Asset/XJAssetRegistry.h"

#include <spdlog/spdlog.h>

namespace XJ
{
    std::shared_ptr<const XJModelAsset> XJModelAssetLoader::Load(XJAssetHandle handle, const XJAssetRegistry& registry)
    {
        const auto meta = registry.GetMeta(handle);
        if (!meta || meta->Type != XJAssetType::Model)
        {
            spdlog::error("Model load: invalid Model handle {}", handle);
            return nullptr;
        }

        auto model = XJGltfImporter::ImportModel(meta->SourcePath);
        if (!model)
            return nullptr;

        model->mHandle = meta->Handle;
        model->mName = meta->Name;
        model->mPath = meta->SourcePath;

        // 只发布完整、只读的 CPU 模型。此处没有场景、GPU 或 Editor 依赖。
        return model;
    }
}