#include "Asset/Importer/XJModelImporter.h"
#include "Geometry/XJBoundingBox.h"
#include <tiny_gltf.h>
#include "spdlog/spdlog.h"
#include <cstring>
#include <limits>
#include <cmath>


namespace XJ
{
    std::shared_ptr<XJMeshAsset> XJGltfImporter::ExtractMesh(const tinygltf::Model& model, int meshIndex)
    {
        auto meshAsset = std::make_shared<XJMeshAsset>();
        meshAsset->mHandle = XJAsset::GenerateHandle();
        meshAsset->mType = XJAssetType::Mesh;
        
        // 统一校验 glTF accessor，避免 bufferView=-1、格式不匹配、stride 错误或越界读。
        // 返回的 data 指向 accessor 第一个元素，stride 是相邻元素之间的字节距离。
        auto getAccessorData = [&model](
            int accessorIndex,
            int expectedType,
            int expectedComponentType,
            const char* name,
            const tinygltf::Accessor*& accessor,
            const uint8_t*& data,
            size_t& stride,
            size_t& elementSize) -> bool
        {
            const auto reject = [name](const char* reason)
            {
                spdlog::error("glTF: {} accessor: {}", name, reason);
                return false;
            };

            if (accessorIndex < 0 || static_cast<size_t>(accessorIndex) >= model.accessors.size())
                return reject("index out of range");

            const auto& source = model.accessors[accessorIndex];
            if(source.sparse.isSparse)
                return reject("sparse accessor is not supported");

            if (source.type != expectedType || source.componentType != expectedComponentType)
                return reject("unexpected element format");
            //读取模型属性
            const int componentCount = tinygltf::GetNumComponentsInType(source.type);
            const int componentBytes = tinygltf::GetComponentSizeInBytes(source.componentType);
            if (componentCount <= 0 || componentBytes <= 0)
                return reject("invalid element format");

            if (source.bufferView < 0 ||
                static_cast<size_t>(source.bufferView) >= model.bufferViews.size())
                return reject("invalid bufferView index");
            
            const auto& view = model.bufferViews[source.bufferView];
            if (view.buffer < 0 || static_cast<size_t>(view.buffer) >= model.buffers.size())
                return reject("invalid buffer index"); 
            
            const auto& bytes = model.buffers[view.buffer].data;
            const size_t alignment = static_cast<size_t>(componentBytes);
            const size_t element = static_cast<size_t>(componentCount) * alignment;
            const size_t step = view.byteStride == 0 ? element : view.byteStride;

            // 当前调用点只有 float 顶点属性和标量索引。索引不能使用顶点交错布局。
            if (step < element || step % alignment != 0 ||
                (view.byteStride != 0 &&
                 (expectedType == TINYGLTF_TYPE_SCALAR ||
                  step < 4 || step > 252 || step % 4 != 0)))
                return reject("invalid byteStride");
                
            // 先证明整块 view 落在 buffer 内；不用可能溢出的 offset + length。
            if (view.byteOffset > bytes.size() ||
                view.byteLength > bytes.size() - view.byteOffset)
                return reject("bufferView exceeds its buffer");
                
            const size_t offset = source.byteOffset;
            if (source.count == 0 || offset > view.byteLength ||
                offset % alignment != 0 || view.byteOffset % alignment != 0)
                return reject("invalid count or byteOffset");
            
            const size_t available = view.byteLength - offset;
            
            // 最后一个元素后不要求 padding。先留出 element，再验证步数，
            // 等价于 (count - 1) * step + element <= available，但不会溢出。
            if (element > available || source.count - 1 > (available - element) / step)
                return reject("read range exceeds bufferView");
            
            accessor = &source;
            data = bytes.data() + (view.byteOffset + offset);
            stride = step;
            elementSize = element;
            return true;

        };

        auto readVec3 = [](const uint8_t* data, size_t stride, size_t index)
        {
            glm::vec3 value{};
            std::memcpy(&value, data + index * stride, sizeof(float) * 3);
            return value;
        };

        auto readVec2 = [](const uint8_t* data, size_t stride, size_t index)
        {
            glm::vec2 value{};
            std::memcpy(&value, data + index * stride, sizeof(float) * 2);
            return value;
        };

        // ExtractMesh 开头检查 meshIndex。
        if (meshIndex < 0 || static_cast<size_t>(meshIndex) >= model.meshes.size())
        {
            spdlog::error("glTF: invalid mesh index {}", meshIndex);
            return meshAsset;
        }

        const tinygltf::Mesh& mesh = model.meshes[meshIndex];

        for (const tinygltf::Primitive& primitive : mesh.primitives)
        {
            // 每个 primitive 必须独立计算 Bounds，不能继承前一个 primitive 的范围。
            XJBoundingBox primitiveBounds;

            // 第一版渲染管线只支持 triangle list。glTF mode=-1 也按规范默认 TRIANGLES。
            if (primitive.mode != -1 && primitive.mode != TINYGLTF_MODE_TRIANGLES)
            {
                spdlog::warn("glTF: primitive skipped because mode {} is not TRIANGLES", primitive.mode);
                continue;
            }

            auto posIt = primitive.attributes.find("POSITION");
            if (posIt == primitive.attributes.end())
            {
                spdlog::warn("glTF: primitive skipped because POSITION is missing");
                continue;
            }

            const tinygltf::Accessor* positionAccessor = nullptr;
            const uint8_t* positionData = nullptr;
            size_t positionStride = 0;
            size_t elementSize = 0;

            if (!getAccessorData(
                    posIt->second,
                    TINYGLTF_TYPE_VEC3,
                    TINYGLTF_COMPONENT_TYPE_FLOAT,
                    "POSITION",
                    positionAccessor,
                    positionData,
                    positionStride,
                    elementSize))
            {
                continue;
            }

            if (meshAsset->mVertices.size() > std::numeric_limits<uint32_t>::max() ||
                meshAsset->mIndices.size() > std::numeric_limits<uint32_t>::max())
            {
                spdlog::error("glTF: merged mesh exceeds uint32_t draw range");
                break;
            }

            const size_t vertexStart = meshAsset->mVertices.size();
            const size_t indexStart = meshAsset->mIndices.size();
            const uint32_t firstVertex = static_cast<uint32_t>(vertexStart);
            const uint32_t firstIndex = static_cast<uint32_t>(indexStart);

            auto rollbackPrimitive = [&]()
            {
                meshAsset->mVertices.resize(vertexStart);
                meshAsset->mIndices.resize(indexStart);
            };

            // POSITION 是创建顶点数组的基准，NORMAL/UV 必须和它 count 一致，不能用自己的 count 直接写 mVertices。
            const size_t vertexCount = positionAccessor->count;

            if (vertexCount == 0 ||
                vertexCount > std::numeric_limits<uint32_t>::max() - firstVertex)
            {
                spdlog::error("glTF: primitive vertex count is invalid or overflows uint32_t");
                continue;
            }

            bool positionsValid = true;
            for (size_t i = 0; i < vertexCount; ++i)
            {
                Vertex vertex{};
                vertex.Position = readVec3(positionData, positionStride, i);
                if (!std::isfinite(vertex.Position.x) ||
                    !std::isfinite(vertex.Position.y) ||
                    !std::isfinite(vertex.Position.z))
                {
                    positionsValid = false;
                    break;
                }
            
                primitiveBounds.Expand(vertex.Position);
                meshAsset->mVertices.push_back(vertex);
            }

            if (!positionsValid)
            {
                spdlog::error("glTF: primitive contains a non-finite POSITION");
                rollbackPrimitive();
                continue;
            }
            // NORMAL 是可选属性；如果存在但数量不匹配，跳过写入，避免越界覆盖顶点数组。
            auto normalIt = primitive.attributes.find("NORMAL");
            if (normalIt != primitive.attributes.end())
            {
                const tinygltf::Accessor* normalAccessor = nullptr;
                const uint8_t* normalData = nullptr;
                size_t normalStride = 0;

                if (getAccessorData(
                        normalIt->second,
                        TINYGLTF_TYPE_VEC3,
                        TINYGLTF_COMPONENT_TYPE_FLOAT,
                        "NORMAL",
                        normalAccessor,
                        normalData,
                        normalStride,
                        elementSize))
                {
                    if (normalAccessor->count != vertexCount)
                    {
                        spdlog::error("glTF: NORMAL count does not match POSITION count");
                    }
                    else
                    {
                        for (size_t i = 0; i < vertexCount; ++i)
                            meshAsset->mVertices[firstVertex + i].Normal = readVec3(normalData, normalStride, i);
                    }
                }
            }
            // TEXCOORD_0 是可选属性；同样必须和 POSITION 数量一致。
            auto uvIt = primitive.attributes.find("TEXCOORD_0");
            if (uvIt != primitive.attributes.end())
            {
                const tinygltf::Accessor* uvAccessor = nullptr;
                const uint8_t* uvData = nullptr;
                size_t uvStride = 0;

                if (getAccessorData(
                        uvIt->second,
                        TINYGLTF_TYPE_VEC2,
                        TINYGLTF_COMPONENT_TYPE_FLOAT,
                        "TEXCOORD_0",
                        uvAccessor,
                        uvData,
                        uvStride,
                        elementSize))
                {
                    if (uvAccessor->count != vertexCount)
                    {
                        spdlog::error("glTF: TEXCOORD_0 count does not match POSITION count");
                    }
                    else
                    {
                        for (size_t i = 0; i < vertexCount; ++i)
                            meshAsset->mVertices[firstVertex + i].UV = readVec2(uvData, uvStride, i);
                    }
                }
            }

            if (primitive.indices >= 0)
            {// getAccessorData() 校验前   primitive.indices 越界
                // 索引分支预读 model.accessors[primitive.indices] 前，外层已检查 >= 0。
                if (static_cast<size_t>(primitive.indices) >= model.accessors.size())
                {
                    spdlog::error("glTF: invalid index accessor {}", primitive.indices);
                    rollbackPrimitive();
                    continue;
                }

                const tinygltf::Accessor* indexAccessor = nullptr;
                const uint8_t* indexData = nullptr;
                size_t indexStride = 0;

                if (!getAccessorData(
                        primitive.indices,
                        TINYGLTF_TYPE_SCALAR,
                        model.accessors[primitive.indices].componentType,
                        "INDICES",
                        indexAccessor,
                        indexData,
                        indexStride,
                        elementSize))
                {
                    rollbackPrimitive();
                    continue;
                }

                if (indexAccessor->componentType != TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE &&
                    indexAccessor->componentType != TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT &&
                    indexAccessor->componentType != TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT)
                {
                    spdlog::error("glTF: unsupported index component type {}", indexAccessor->componentType);
                    rollbackPrimitive();
                    continue;
                }

                if(indexAccessor->count == 0|| indexAccessor->count>std::numeric_limits<uint32_t>::max() - firstIndex)
                {
                    spdlog::error("glTF: primitive index count is " "invalid or overflows uint32_t");

                    rollbackPrimitive();
                    continue;
                }
                // 先构造局部索引。全部验证成功后再提交到 MeshAsset，
                // 避免单个坏索引留下不完整的 primitive。
                std::vector<uint32_t> primitiveIndices;
                primitiveIndices.reserve(indexAccessor->count);
                bool indicesValid = true;

                for (size_t indexPosition = 0; indexPosition < indexAccessor->count; ++indexPosition)
                {
                    uint32_t localIndex = 0;

                    if (indexAccessor->componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE)
                    {
                        uint8_t value = 0;
                        std::memcpy(&value, indexData + indexPosition * indexStride, sizeof(value));
                        localIndex = value;
                    }
                    else if (indexAccessor->componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT)
                    {
                        uint16_t value = 0;
                        std::memcpy(&value, indexData + indexPosition * indexStride, sizeof(value));
                        localIndex = value;
                    }
                    else
                    {
                        std::memcpy(&localIndex, indexData + indexPosition * indexStride, sizeof(localIndex));
                    }

                    if (localIndex >= vertexCount)
                    {
                        spdlog::error("glTF: index {} out of vertex range {}", localIndex, vertexCount);
                        indicesValid = false;
                        break;
                    }

                    if (firstVertex > std::numeric_limits<uint32_t>::max() - localIndex)
                    {
                        spdlog::error("glTF: index overflow");
                        indicesValid = false;
                        break;
                    }
                    // 索引是相对当前 primitive 顶点起点的，需要加 firstVertex 变成合并后 meshAsset 的全局索引。
                    primitiveIndices.push_back(firstVertex + localIndex);
                }

                if (!indicesValid)
                {
                    rollbackPrimitive();
                    continue;
                }

                meshAsset->mIndices.insert(
                    meshAsset->mIndices.end(),
                    primitiveIndices.begin(),
                    primitiveIndices.end());
            }
            else
            {
                // 无索引 primitive 自动生成连续索引，
                // 让运行时统一使用 vkCmdDrawIndexed。
                if(vertexCount > std::numeric_limits<uint32_t>::max() -  firstIndex)
                {
                    spdlog::error("glTF: generated index count " "overflows uint32_t");

                    rollbackPrimitive();
                    continue;
                }
                for (uint32_t localIndex = 0; localIndex < static_cast<uint32_t>(vertexCount); ++localIndex)
                    meshAsset->mIndices.push_back(firstVertex + localIndex);
            }

            const size_t appendedIndexCount = meshAsset->mIndices.size() - indexStart;
            if(appendedIndexCount == 0 || appendedIndexCount > std::numeric_limits<uint32_t>::max())
            {
                spdlog::error("glTF: generated primitive index count " "is invalid");

                rollbackPrimitive();
                continue;
            }

            const uint32_t indexCount = static_cast<uint32_t>(appendedIndexCount);
            // TRIANGLES 必须每三个索引组成一个三角形。
            if (indexCount == 0 || indexCount % 3 != 0)
            {
                spdlog::error("glTF: TRIANGLES primitive has invalid index count {}", indexCount);
                rollbackPrimitive();
                continue;
            }

            int32_t sourceMaterialIndex = primitive.material;
            if(sourceMaterialIndex >= static_cast<int32_t>(model.materials.size()))
            {
                spdlog::warn("glTF: primitive material index {} ""is out of range",sourceMaterialIndex);
                sourceMaterialIndex = -1;
            }
            //创建 metadata
            XJMeshPrimitive importedPrimitive;
            importedPrimitive.FirstIndex = firstIndex;
            importedPrimitive.IndexCount = indexCount;
            // 第一版让每个有效 primitive 对应一个独立材质槽。
            importedPrimitive.MaterialSlot = static_cast<uint32_t>(meshAsset->mPrimitives.size());
            importedPrimitive.SourceMaterialIndex = sourceMaterialIndex;
            importedPrimitive.Bounds = primitiveBounds;

            if (!importedPrimitive.IsValid(static_cast<uint32_t>(meshAsset->mIndices.size())))
            {
                spdlog::error("glTF: generated primitive draw range is invalid");
                rollbackPrimitive();
                continue;
            }

            meshAsset->mPrimitives.push_back(importedPrimitive);
        }

        return meshAsset;
    }

   
}
