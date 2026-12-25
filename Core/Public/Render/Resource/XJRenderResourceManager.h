#ifndef XJ_RENDER_RESOURCE_MANAGER_H
#define XJ_RENDER_RESOURCE_MANAGER_H

#include "Render/Resource/XJRenderResourceContext.h"
#include "Render/Resource/XJRenderResourceKey.h"
#include "Render/Resource/XJRenderResourceCache.h"
#include "Render/Resource/XJRenderResourceStats.h"
#include "Render/Resource/XJMaterialScope.h"
#include "Render/Resource/XJMaterialFactory.h"
#include "Asset/XJAssetRef.h"

#include <memory>
#include <unordered_map>
#include <atomic>
#include <cstdint>

namespace XJ
{
    class XJMesh;
    class XJMeshAsset;
    class XJTexture;
    class XJSampler;
    class XJSurfaceMaterial;


    // 项目级渲染资源管理器。
    //
    // 一个管理器对应一个项目和一套 GPU Device。
    //
    // 负责
    // 1. GPU 资源创建入口
    // 2. GPU 资源缓存与复用
    // 3. 默认资源管理
    // 4. 材质实例创建
    // 5. 资源失效
    // 6. 资源统计
    class XJRenderResourceManager
    {
        public:

            XJRenderResourceManager();
            ~XJRenderResourceManager();


            XJRenderResourceManager(const XJRenderResourceManager&) = delete;
            XJRenderResourceManager& operator=(const XJRenderResourceManager&) = delete;
            XJRenderResourceManager(XJRenderResourceManager&&) = delete;
            XJRenderResourceManager& operator=(XJRenderResourceManager&&) = delete;


            // -----------------------------
            // 生命周期
            // -----------------------------

            bool Init(const XJRenderResourceContext& context);

            void Shutdown();

            bool IsInitialized() const
            {
                return mInitialized;
            }


            XJAssetRegistry* GetRegistry() const
            {
                return mContext.Registry;
            }


            // -----------------------------
            // Mesh
            // -----------------------------

            // 加载普通 Mesh 资产。
            // 当前主要用于内置 TJCube。
            std::shared_ptr<XJMesh>
                AcquireMesh(
                    XJAssetHandle handle);


            // 从模型资产中取得指定 GPU Mesh。
            std::shared_ptr<XJMesh>
                AcquireModelMesh(
                    XJAssetHandle modelHandle,
                    uint32_t meshIndex,
                    const XJMeshAsset& asset,
                    const XJResourceSourceStamp& source);


            // -----------------------------
            // Texture
            // -----------------------------

            std::shared_ptr<XJTexture>
                AcquireTexture(
                    XJAssetHandle handle,
                    const XJTextureCreateInfo&
                        createInfo = {});


            // -----------------------------
            // Sampler
            // -----------------------------

            std::shared_ptr<XJSampler>
                AcquireSampler(
                    const XJSamplerResourceKey&
                        key = {});


            // -----------------------------
            // Material
            // -----------------------------

            std::shared_ptr<XJSurfaceMaterial>
                AcquireMaterial(
                    XJAssetHandle handle,
                    XJMaterialScope& scope);


            std::shared_ptr<XJSurfaceMaterial>
                AcquireDefaultMaterial(
                    XJMaterialScope& scope);


            // 场景材质槽位统一解析入口。
            // 空引用使用默认材质。
            // 非空但无效的引用返回失败。
            std::shared_ptr<XJSurfaceMaterial>
                ResolveMaterial(
                    const XJAssetRef& ref,
                    XJMaterialScope& scope);


            // -----------------------------
            // 默认资源
            // -----------------------------

            const std::shared_ptr<XJTexture>&
                GetDefaultTexture() const
            {
                return mWhiteTexture;
            }


            const std::shared_ptr<XJTexture>&
                GetWhiteTexture() const
            {
                return mWhiteTexture;
            }


            const std::shared_ptr<XJTexture>&
                GetBlackTexture() const
            {
                return mBlackTexture;
            }


            const std::shared_ptr<XJTexture>&
                GetNormalTexture() const
            {
                return mNormalTexture;
            }


            const std::shared_ptr<XJSampler>&
                GetDefaultSampler() const
            {
                return mDefaultSampler;
            }


            // -----------------------------
            // 缓存管理
            // -----------------------------

            void CollectGarbage();


            void InvalidateAsset(
                XJAssetHandle handle);


            uint64_t GetAssetRevision(
                XJAssetHandle handle) const;


            XJRenderResourceStats
                GetStatistics() const;


        private:

            bool CheckAccess() const;


            bool CreateDefaultResources();


            // 确保 Scope 属于当前管理器。
            void PrepareScope(
                XJMaterialScope& scope);


        private:

            XJRenderResourceContext mContext;


            bool mInitialized = false;


            // 每次管理器初始化都分配新的标识。
            uint64_t mManagerId = 0;

            inline static std::atomic<uint64_t>
                sNextManagerId{1};


            // GPU 资源弱引用缓存。
            XJRenderResourceCache<
                XJMeshResourceKey,
                XJMesh
            > mMeshCache;


            XJRenderResourceCache<
                XJTextureResourceKey,
                XJTexture
            > mTextureCache;


            XJRenderResourceCache<
                XJSamplerResourceKey,
                XJSampler
            > mSamplerCache;


            // 主动失效版本号。
            std::unordered_map<
                XJAssetHandle,
                uint64_t
            > mAssetRevisions;


            // 默认资源由管理器强持有。
            std::shared_ptr<XJTexture>
                mWhiteTexture;

            std::shared_ptr<XJTexture>
                mBlackTexture;

            std::shared_ptr<XJTexture>
                mNormalTexture;

            std::shared_ptr<XJSampler>
                mDefaultSampler;


            // 所有 Scene 和 Prefab 共用同一个槽位分配器。
            XJMaterialFactory mMaterialFactory;
    };
}

#endif