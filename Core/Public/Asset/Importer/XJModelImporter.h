#ifndef XJ_MODEL_IMPORTER_H
#define XJ_MODEL_IMPORTER_H

#include "Asset/XJModelAsset.h"
#include <filesystem>
#include <memory>

namespace tinygltf
{
    class Model;
}

namespace XJ
{
    class XJGltfImporter
    {
        public:
            static std::shared_ptr<XJMeshAsset> ExtractMesh(const tinygltf::Model& model, int meshIndex);
            static std::shared_ptr<XJModelAsset> ExtractModel(const tinygltf::Model& model);
            static std::shared_ptr<XJModelAsset> ImportModel(const std::filesystem::path& path);
    };
}

#endif