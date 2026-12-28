#ifndef XJ_MATERIAL_SCOPE_H
#define XJ_MATERIAL_SCOPE_H

#include "Asset/XJAsset.h"

#include <memory>
#include <unordered_map>
#include <cstdint>

namespace XJ
{
    class XJSurfaceMaterial;
    class XJRenderResourceManager;


    // 材质实例的共享范围。
    //
    // 一个编辑场景可以拥有自己的 Scope。
    // 一个运行时场景可以拥有自己的 Scope。
    // 每个需要独立材质参数的 Prefab 实例
    // 也可以拥有自己的 Scope。
    class XJMaterialScope
    {
        friend class XJRenderResourceManager;

        public:

            XJMaterialScope() = default;


            // 清空作用域持有的材质。
            //
            // ECS 中仍然持有的材质会继续存活。
            void Clear()
            {
                mMaterials.clear();
                mDefaultMaterial.reset();
                mOwnerId = 0;
            }


            void Invalidate(XJAssetHandle handle)
            {
                mMaterials.erase(handle);
            }


            // Inspector 已就地修改同一个实例。只同步此对象的版本，避免后续查找分裂成两个实例。
            void AcceptEdit(XJAssetHandle h, const XJSurfaceMaterial* instance, uint64_t revision)
            {
                auto it = mMaterials.find(h);
                if (revision && it != mMaterials.end() && it->second.Material.get() == instance)
                    it->second.Revision = revision;
            }

            size_t GetMaterialCount() const
            {
                return mMaterials.size() + (mDefaultMaterial ? 1u : 0u);
            }


        private:

            struct Entry
            {
                uint64_t Revision = 0;

                std::shared_ptr<XJSurfaceMaterial> Material;
            };


            // 防止不同项目或设备管理器
            // 错误复用同一个 Scope 的材质。
            uint64_t mOwnerId = 0;


            // Scope 内同一个材质资产只创建一次。
            std::unordered_map<
                XJAssetHandle,
                Entry
            > mMaterials;


            // 默认材质也是可变对象。
            // 因此同样属于当前作用域。
            std::shared_ptr<XJSurfaceMaterial>
                mDefaultMaterial;
    };
}

#endif
