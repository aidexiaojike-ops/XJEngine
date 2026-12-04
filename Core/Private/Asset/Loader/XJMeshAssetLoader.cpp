#include "Asset/Loader/XJMeshAssetLoader.h"
#include "Asset/XJAssetRegistry.h"
#include "Render/Resource/XJMeshFactory.h"

#include <spdlog/spdlog.h>

namespace XJ
{
    std::shared_ptr<XJMesh> XJMeshAssetLoader::LoadMesh(XJAssetHandle handle, XJMeshAssetLoadContext& context)
    {
        if (handle == 0 || !context.Registry)
            return nullptr;

        const auto meta = context.Registry->GetMeta(handle);
        if (!meta || meta->Type != XJAssetType::Mesh)
            return nullptr;

        if (context.MeshCache)
        {
            const auto cached = context.MeshCache->find(handle);
            if (cached != context.MeshCache->end())
                return cached->second;
        }

        const std::string source = meta->SourcePath.generic_string();
        if (source != "builtin://mesh/TJCube" && source != "builtin:/mesh/TJCube")
        {
            spdlog::error("Mesh load: no geometry loader for '{}'", source);
            return nullptr;
        }

        auto mesh = XJMeshFactory::CreateCubeMesh();
        if (!mesh || !mesh->IsValid())
        {
            spdlog::error("Mesh load: failed to create TJCube");
            return nullptr;
        }

        if (context.MeshCache)
            context.MeshCache->emplace(handle, mesh);
        return mesh;
    }
}