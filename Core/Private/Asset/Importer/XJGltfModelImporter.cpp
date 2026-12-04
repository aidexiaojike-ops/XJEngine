#include "Asset/Importer/XJModelImporter.h"

#include <tiny_gltf.h>
#include <spdlog/spdlog.h>

#include <cmath>
#include <limits>
#include <utility>

namespace XJ
{
    namespace
    {
        constexpr double kFloatLimit = (std::numeric_limits<float>::max)();
        constexpr unsigned kMaxNodeDepth = 256;

        bool FitsFloat(double value)
        {
            return std::isfinite(value) && std::abs(value) <= kFloatLimit;
        }

        bool ArrayIsValid(const std::vector<double>& values, size_t size)
        {
            if (values.empty())
                return true;
            if (values.size() != size)
                return false;

            for (double value : values)
                if (!FitsFloat(value))
                    return false;
            return true;
        }

        glm::dvec3 ReadVec3(const std::vector<double>& values, glm::dvec3 fallback)
        {
            if (values.empty())
                return fallback;
            return {values[0], values[1], values[2]};
        }
        

        bool ReadMatrixTransform(const std::vector<double>& values, XJModelNode& out)
        {
            glm::dmat4 matrix{1.0};
            for (int column = 0; column < 4; ++column)
                for (int row = 0; row < 4; ++row)
                    matrix[column][row] = values[4 * column + row];

            constexpr double epsilon = 1e-6;
            if (std::abs(matrix[0][3]) > epsilon ||
                std::abs(matrix[1][3]) > epsilon ||
                std::abs(matrix[2][3]) > epsilon ||
                std::abs(matrix[3][3] - 1.0) > epsilon)
                return false;

            glm::dmat3 basis{1.0};
            int nonzeroCount = 0;
            int presentAxis = 0;
            int missingAxis = 0;
            for (int i = 0; i < 3; ++i)
            {
                const glm::dvec3 column{matrix[i]};
                out.Scale[i] = std::hypot(column.x, column.y, column.z);
                if (!FitsFloat(out.Scale[i]))
                    return false;

                if (out.Scale[i] == 0.0)
                {
                    missingAxis = i;
                    continue;
                }

                basis[i] = column / out.Scale[i];
                presentAxis = i;
                ++nonzeroCount;
            }

            // 只检查非零列。零缩放的轴没有可见方向，可以用正交基补齐。
            for (int a = 0; a < 3; ++a)
            {
                for (int b = a + 1; b < 3; ++b)
                {
                    if (out.Scale[a] != 0.0 && out.Scale[b] != 0.0 &&
                        std::abs(glm::dot(basis[a], basis[b])) > epsilon)
                        return false; // 局部剪切不能存成当前 ECS 的 TRS
                }
            }

            if (nonzeroCount == 2)
            {
                basis[missingAxis] = glm::normalize(glm::cross(
                    basis[(missingAxis + 1) % 3], basis[(missingAxis + 2) % 3]));
            }
            else if (nonzeroCount == 1)
            {
                const int a = presentAxis;
                const glm::dvec3 reference = std::abs(basis[a].x) < 0.8
                    ? glm::dvec3{1.0, 0.0, 0.0}
                    : glm::dvec3{0.0, 1.0, 0.0};
                basis[(a + 1) % 3] = glm::normalize(glm::cross(reference, basis[a]));
                basis[(a + 2) % 3] = glm::cross(basis[a], basis[(a + 1) % 3]);
            }
            else if (nonzeroCount == 3 && glm::determinant(basis) < 0.0)
            {
                // 四元数只能表达旋转。把反射留在一个缩放轴上。
                basis[0] = -basis[0];
                out.Scale.x = -out.Scale.x;
            }

            out.Translation = glm::dvec3{matrix[3]};
            out.Rotation = glm::normalize(glm::quat_cast(basis));
            return true;
        }

        bool ReadNodeTransform(const tinygltf::Node& source, XJModelNode& out)
        {
            if (!ArrayIsValid(source.matrix, 16) ||
                !ArrayIsValid(source.translation, 3) ||
                !ArrayIsValid(source.rotation, 4) ||
                !ArrayIsValid(source.scale, 3))
                return false;

            if (!source.matrix.empty())
            {
                if (!source.translation.empty() || !source.rotation.empty() || !source.scale.empty())
                    return false;
                return ReadMatrixTransform(source.matrix, out);
            }

            out.Translation = ReadVec3(source.translation, glm::dvec3{0.0});
            out.Scale = ReadVec3(source.scale, glm::dvec3{1.0});

            if (!source.rotation.empty())
            {
                const auto& r = source.rotation;
                // glTF 顺序是 x,y,z,w，GLM 构造顺序是 w,x,y,z。
                const glm::dquat rotation{r[3], r[0], r[1], r[2]};
                const double length = glm::length(rotation);
                if (std::abs(length - 1.0) > 1e-3)
                    return false;
                out.Rotation = rotation / length;
            }
            return true;
        }

        bool BuildBounds(XJModelAsset& model)//生成碰撞盒子
        {
            std::vector<glm::dmat4> matrices;
            matrices.reserve(model.Nodes.size());

            for (const auto& node : model.Nodes)
            {
                const glm::dmat4 local = node.LocalMatrix();
                const glm::dmat4 matrix =
                    node.Parent < 0 ? local : matrices[node.Parent] * local;

                for (int column = 0; column < 4; ++column)
                    for (int row = 0; row < 4; ++row)
                        if (!FitsFloat(matrix[column][row]))
                            return false;

                matrices.push_back(matrix);

                if (node.Mesh < 0)
                    continue;

                for (const auto& primitive : model.Meshes[node.Mesh]->mPrimitives)
                {
                    const auto& bounds = primitive.Bounds;
                    if (!bounds.IsValid())
                        return false;

                    // 同一个 mesh 可在不同节点上出现。每个实例都要贡献 Bounds。
                    for (unsigned mask = 0; mask < 8; ++mask)
                    {
                        const glm::dvec4 corner{
                            mask & 1 ? bounds.Max.x : bounds.Min.x,
                            mask & 2 ? bounds.Max.y : bounds.Min.y,
                            mask & 4 ? bounds.Max.z : bounds.Min.z,
                            1.0
                        };
                        const glm::dvec4 point = matrix * corner;
                        if (!FitsFloat(point.x) || !FitsFloat(point.y) ||
                            !FitsFloat(point.z))
                            return false;
                        model.Bounds.Expand(glm::vec3{point});
                    }
                }
            }
            return model.Bounds.IsValid();
        }

    }


    std::shared_ptr<XJModelAsset> XJGltfImporter::ExtractModel(const tinygltf::Model& gltf)
    {
        const auto fail = [](const char* message) -> std::shared_ptr<XJModelAsset>
        {
            spdlog::error("glTF model import: {}", message);
            return nullptr;
        };

        constexpr auto maxIndex = static_cast<size_t>(std::numeric_limits<int>::max());
        if (gltf.nodes.size() > maxIndex || gltf.meshes.size() > maxIndex)
            return fail("too many nodes or meshes");

        auto model = std::make_shared<XJModelAsset>();
        model->mType = XJAssetType::Model;
        std::vector<int> importedMesh(gltf.meshes.size(), -1);
        bool hasDeformation = false;

        const auto importMesh =  [&](int sourceIndex) -> int
        {
            if (sourceIndex < 0 || static_cast<size_t>(sourceIndex) >= gltf.meshes.size())
                return -1;

            int& slot = importedMesh[sourceIndex];
            if (slot >= 0)
                return slot;

            auto cpuMesh = ExtractMesh(gltf, sourceIndex);
            if (!cpuMesh || cpuMesh->mPrimitives.empty())
                return -1;

            const auto& sourceMesh = gltf.meshes[sourceIndex];
            for (const auto& primitive : sourceMesh.primitives)
                hasDeformation |= !primitive.targets.empty();

            cpuMesh->mName = sourceMesh.name;
            slot = static_cast<int>(model->Meshes.size());
            model->Meshes.push_back(std::move(cpuMesh));
            return slot;
        };

        std::vector<int> roots;
        if (!gltf.scenes.empty())
        {
            const int selected = gltf.defaultScene == -1 ? 0 : gltf.defaultScene;
            if (selected < 0 || static_cast<size_t>(selected) >= gltf.scenes.size())
                return fail("invalid default scene index");

            roots = gltf.scenes[selected].nodes;
        }
        else if (!gltf.nodes.empty())
        {
            // 有节点但无 scene 时，以没有父节点的节点为根。
            std::vector<bool> hasParent(gltf.nodes.size(), false);
            for (const auto& node : gltf.nodes)
            {
                for (int child : node.children)
                {
                    if (child < 0 || static_cast<size_t>(child) >= gltf.nodes.size() || hasParent[child])
                        return fail("invalid child or multiple parents");
                    hasParent[child] = true;
                }
            }

            for (size_t i = 0; i < hasParent.size(); ++i)
                if (!hasParent[i])
                    roots.push_back(static_cast<int>(i));
        }
        else
        {
            // 没有 scene 也没有 node：把每份独立几何放到单位变换的根节点。
            for (size_t i = 0; i < gltf.meshes.size(); ++i)
            {
                XJModelNode node;
                node.Mesh = importMesh(static_cast<int>(i));
                if (node.Mesh < 0)
                    return fail("standalone mesh contains no supported triangles");
                node.Name = gltf.meshes[i].name.empty()
                    ? "Mesh " + std::to_string(i) : gltf.meshes[i].name;
                model->Nodes.push_back(std::move(node));
            }
        }

        struct PendingNode//待处理节点
        {
            int Source;
            int Parent;
            unsigned Depth;
        };

        std::vector<PendingNode> pending;
        std::vector<bool> scheduled(gltf.nodes.size(), false);

        const auto schedule = [&](int source, int parent, unsigned depth)
        {
            if (source < 0 || static_cast<size_t>(source) >= gltf.nodes.size() ||
                scheduled[source] || depth >= kMaxNodeDepth)
                return false;

            scheduled[source] = true;
            pending.push_back({source, parent, depth});
            return true;
        };

        for (auto it = roots.rbegin(); it != roots.rend(); ++it)
            if (!schedule(*it, -1, 0))
                return fail("invalid or duplicate scene root");

        while (!pending.empty())//处理待处理节点
        {
            const PendingNode item = pending.back();
            pending.pop_back();

            const auto& source = gltf.nodes[item.Source];
            XJModelNode node;
            node.Parent = item.Parent;
            node.SourceNodeIndex = item.Source;
            node.Name = source.name.empty()
                ? "Node " + std::to_string(item.Source) : source.name;

            if (!ReadNodeTransform(source, node))
            {
                spdlog::error("glTF: node {} has an invalid local transform", item.Source);
                return nullptr;
            }

            if (source.mesh != -1)
            {
                node.Mesh = importMesh(source.mesh);
                if (node.Mesh < 0)
                {
                    spdlog::error("glTF: node {} references unusable mesh {}",
                                  item.Source, source.mesh);
                    return nullptr;
                }
                hasDeformation |= source.skin >= 0;
            }

            const int nodeIndex = static_cast<int>(model->Nodes.size());
            model->Nodes.push_back(std::move(node));
            // 倒序压栈，处理结果仍保留源文件里的兄弟顺序。
            for (auto it = source.children.rbegin(); it != source.children.rend(); ++it)
                if (!schedule(*it, nodeIndex, item.Depth + 1))
                    return fail("invalid child, repeated node, cycle or excessive depth");
        }

        if (gltf.scenes.empty() && !gltf.nodes.empty() && model->Nodes.size() != gltf.nodes.size())
            return fail("unreachable cycle in node graph");

        if (model->Meshes.empty() || !BuildBounds(*model))
            return fail("selected model has no valid mesh bounds");

        if (hasDeformation || !gltf.animations.empty())
            spdlog::warn("glTF model imported as static geometry; " "skins, morph targets and animations are not evaluated");

        return model;

    }

    std::shared_ptr<XJModelAsset> XJGltfImporter::ImportModel(const std::filesystem::path& path)
    {
        tinygltf::TinyGLTF loader;
        tinygltf::Model source;
        std::string error;
        std::string warning;

        const std::string filename = path.string();
        const bool loaded = loader.LoadBinaryFromFile(&source, &error, &warning, filename);
        if (!warning.empty())
            spdlog::warn("glTF '{}': {}", filename, warning);

        if (!loaded)
        {
            spdlog::error("glTF load failed '{}': {}", filename, error);
            return nullptr;
        }
        return ExtractModel(source);
    }
    
}