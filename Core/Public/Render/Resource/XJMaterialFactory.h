#ifndef XJ_MATERIAL_FACTORY_H
#define XJ_MATERIAL_FACTORY_H

#include "Render/Resource/XJMaterial.h"

#include "Asset/XJMaterialAsset.h"

#include "ECS/Component/Material/XJSurfaceMaterialComponent.h"

#include <unordered_map>
#include <vector>
#include <memory>
#include <functional>
#include <mutex>
#include <typeindex>
#include <algorithm>
#include <atomic>
#include <filesystem>
#include <utility>

namespace XJ
{
    class XJMaterialFactory
    {
        public:

            // 材质工厂通过回调获取纹理。
            // 它不需要知道纹理来自哪个 Registry，
            // 也不需要知道纹理缓存的具体实现。
            using TextureResolver = std::function<std::shared_ptr<XJTexture>(XJAssetHandle)>;

            explicit XJMaterialFactory(
                TextureResolver resolver = {})
                : mTextureResolver(std::move(resolver))
            {
            }


            ~XJMaterialFactory() = default;


            XJMaterialFactory(const XJMaterialFactory&) = delete;
            XJMaterialFactory& operator=(const XJMaterialFactory&) = delete;


            // 从材质资产创建全新的运行时材质实例。
            std::shared_ptr<XJSurfaceMaterial>
                CreateFromAsset(
                    const XJMaterialAsset& asset,
                    const std::shared_ptr<XJTexture>&
                        defaultTexture,
                    const std::shared_ptr<XJSampler>&
                        defaultSampler);


            // 创建全新的默认材质实例。
            std::shared_ptr<XJSurfaceMaterial>
                CreateDefaultMaterial(
                    const std::shared_ptr<XJTexture>&
                        defaultTexture,
                    const std::shared_ptr<XJSampler>&
                        defaultSampler,
                    const std::filesystem::path&
                        shaderPath);


            // 查询当前类型仍然存活的材质数量。
            template<typename T>
            size_t GetMaterialSize() const
            {
                std::scoped_lock lock(mMutex);

                const std::type_index typeId =
                    std::type_index(typeid(T));

                auto it = mMaterials.find(typeId);

                if (it == mMaterials.end())
                    return 0;

                return static_cast<size_t>(
                    std::count_if(
                        it->second.begin(),
                        it->second.end(),
                        [](const auto& material)
                        {
                            return !material.expired();
                        }));
            }


            // 创建指定类型材质并分配上传槽位。
            template<typename T>
            std::shared_ptr<T> CreateMaterial()
            {
                auto material =
                    std::make_shared<T>();

                std::scoped_lock lock(mMutex);

                const std::type_index typeId =
                    std::type_index(typeid(T));

                auto& materials =
                    mMaterials[typeId];


                // InstanceId 标识当前槽位的实际拥有者。
                //
                // 即使槽位被重新利用，
                // 新材质也必须拥有不同的 InstanceId。
                material->mInstanceId =
                    sNextMaterialInstanceId.fetch_add(
                        1,
                        std::memory_order_relaxed);


                // 优先复用已经失效的中间槽位。
                for (uint32_t index = 0;
                     index < materials.size();
                     ++index)
                {
                    if (materials[index].expired())
                    {
                        material->mIndex = index;

                        materials[index] = material;

                        return material;
                    }
                }


                // 没有空闲槽位时才扩展数组。
                material->mIndex =
                    static_cast<uint32_t>(
                        materials.size());

                materials.push_back(material);

                return material;
            }


            void ClearExpiredMaterials();


        private:

            void ApplyTextureBindings(
                XJSurfaceMaterial& material,
                const XJMaterialAsset& asset,
                const std::shared_ptr<XJTexture>&
                    defaultTexture,
                const std::shared_ptr<XJSampler>&
                    defaultSampler);


            TextureResolver mTextureResolver;


            // 保护 CPU 侧槽位分配。
            // GPU 创建仍然需要在渲染线程上执行。
            mutable std::mutex mMutex;


            std::unordered_map<
                std::type_index,
                std::vector<
                    std::weak_ptr<XJMaterial>>
            > mMaterials;


            // 即使管理器重新创建，
            // 新材质也不会复用之前的 InstanceId。
            inline static std::atomic<uint64_t> sNextMaterialInstanceId{1};
    };
}

#endif