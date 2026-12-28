#include "Asset/XJAssetSource.h"
#include "Asset/XJAssetRegistry.h"
#include "Asset/Importer/XJTextureImporter.h"
#include "Asset/Importer/XJMaterialImporter.h"
#include "Asset/Importer/XJModelImporter.h"
#include "Asset/Importer/XJScriptAssetCompiler.h"
#include "Asset/Serialization/XJSceneAssetSerializer.h"
#include <spdlog/spdlog.h>

namespace XJ
{
    namespace
    {
        std::shared_ptr<XJMeshAsset> ReadMeshFile(const XJAssetMeta& meta)
        {
            const auto path = meta.SourcePath.generic_string();
            if (path != "builtin://mesh/TJCube" && path != "builtin:/mesh/TJCube")
            {
                spdlog::error("Unknown mesh source: {}", path);
                return nullptr;
            }

            // 与原 TJCube 使用相同的顶点顺序、法线、UV 和三角形绕序。
            // CPU 数据不依赖 Vulkan 顶点结构，物理与拾取也能使用。
            const glm::vec3 p[] = {
                {-1,-1,-1},{1,-1,-1},{1,1,-1},{-1,1,-1},
                {-1,-1, 1},{1,-1, 1},{1,1, 1},{-1,1, 1}
            };
            const int faces[6][4] = {
                {2,1,0,3},{6,5,1,2},{2,3,7,6},
                {3,0,4,7},{0,1,5,4},{5,6,7,4}
            };
            const glm::vec3 normals[] = {
                {0,0,-1},{1,0,0},{0,1,0},{-1,0,0},{0,-1,0},{0,0,1}
            };
            const glm::vec2 uv[] = {{1,0},{0,0},{0,1},{1,1}};
            auto mesh = std::make_shared<XJMeshAsset>();
            XJMeshPrimitive primitive;
            for (uint32_t face = 0; face < 6; ++face)
            {
                for (int i = 0; i < 4; ++i)
                {
                    Vertex v{};
                    v.Position = p[faces[face][i]] * 0.5f;
                    v.Normal = normals[face];
                    v.Tangent = glm::vec3(0.0f);
                    v.UV = uv[i];
                    primitive.Bounds.Expand(v.Position);
                    mesh->mVertices.push_back(v);
                }
                for (uint32_t i : {0u,1u,2u,0u,2u,3u})
                    mesh->mIndices.push_back(4 * face + i);
            }
            primitive.IndexCount = static_cast<uint32_t>(mesh->mIndices.size());
            mesh->mPrimitives.push_back(primitive);
            return mesh;
        }
    }

    XJAssetSource XJAssetSource::FromFiles()
    {
        XJAssetSource s;
        s.TrackFiles = true;
        s.ReadTexture = [](const XJAssetMeta& m)
            { return XJTextureImporter::ImportTexture(m.SourcePath.string()); };
        s.ReadMaterial = [](const XJAssetMeta& m)
            { return XJMaterialImporter::ImportMaterial(m.SourcePath.string()); };
        s.ReadMesh = ReadMeshFile;
        s.ReadModel = [](const XJAssetMeta& m)
            { return XJGltfImporter::ImportModel(m.SourcePath); };
        s.ReadScript = [](const XJAssetMeta& m)
            { return XJScriptAssetCompiler::CompileFile(m.SourcePath); };
        s.ReadScene = [](const XJAssetMeta& m)
            { return XJSceneAssetSerializer::LoadFromFile(m.SourcePath); };
        return s;
    }
}
