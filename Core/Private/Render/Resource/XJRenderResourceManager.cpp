#include "Render/Resource/XJRenderResourceManager.h"

#include "Render/Resource/XJMesh.h"

#include "Render/Resource/XJTexture.h"

#include "Render/XJSampler.h"

#include "Render/Resource/XJMeshFactory.h"

#include "Render/Resource/XJTextureFactory.h"

#include "Render/Resource/XJSamplerFactory.h"

#include "Asset/XJAssetRegistry.h"

#include "Asset/Importer/XJTextureImporter.h"

#include "Asset/Importer/XJMaterialImporter.h"

#include "Graphic/XJVulkanDevice.h"

#include <spdlog/spdlog.h>

#include <exception>
#include <utility>

namespace XJ
{
    XJRenderResourceManager::XJRenderResourceManager()
        : mMaterialFactory(
        [this](XJAssetHandle handle)
        {
            return AcquireTexture(handle);
        })
    {
    }

    XJRenderResourceManager::~XJRenderResourceManager()
    {
        Shutdown();
    }

    bool XJRenderResourceManager::Init(
        const XJRenderResourceContext& context)
    {
        if (mInitialized)
        {
            spdlog::error(
                "RenderResourceManager already initialized.");

            return false;
        }

        if (!context.IsValid())
        {
            spdlog::error(
                "RenderResourceManager invalid context.");

            return false;
        }

        if (!context.Device->IsValid() ||
            !context.Device->IsOnRenderThread())
        {
            spdlog::error(
                "RenderResourceManager invalid device "
                "or render thread.");

            return false;
        }

        mContext = context;

        mManagerId = sNextManagerId.fetch_add(
                1,
                std::memory_order_relaxed);

        try
        {
            if (!CreateDefaultResources())
            {
                spdlog::error(
                    "Failed to create default render resources.");

                Shutdown();

                return false;
            }
        }
        catch (const std::exception& e)
        {
            spdlog::error(
                "RenderResourceManager initialization failed: {}",
                e.what());

            Shutdown();

            return false;
        }

        mInitialized = true;

        spdlog::info(
            "RenderResourceManager initialized. "
            "ManagerId={}",
            mManagerId);

        return true;
    }

    bool XJRenderResourceManager::CreateDefaultResources()
    {
        auto* device = mContext.Device;

        // 白色纹理。
        // 常用于没有提供 Albedo 贴图的情况。
        mWhiteTexture = XJTextureFactory::CreateSolidColorTexture(
                device,
                RGBAColor{
                    255,
                    255,
                    255,
                    255
                });

        // 黑色纹理。
        // 常用于默认自发光贴图。
        mBlackTexture = XJTextureFactory::CreateSolidColorTexture(
                device,
                RGBAColor{
                    0,
                    0,
                    0,
                    255
                });

        // 默认切线空间法线。
        // [0.5, 0.5, 1.0] 解码后近似 [0, 0, 1]。
        mNormalTexture = XJTextureFactory::CreateSolidColorTexture(
                device,
                RGBAColor{
                    128,
                    128,
                    255,
                    255
                });

        if (!mWhiteTexture ||
            !mBlackTexture ||
            !mNormalTexture)
        {
            return false;
        }

        // 保持当前 Editor 的默认采样行为。
        XJSamplerResourceKey samplerKey;

        samplerKey.Filter = VK_FILTER_NEAREST;

        samplerKey.AddressMode = VK_SAMPLER_ADDRESS_MODE_REPEAT;

        mDefaultSampler = XJSamplerFactory::Create(
                device,
                samplerKey);

        if (!mDefaultSampler)
            return false;

        // 默认 Sampler 同样可以参与缓存共享。
        mSamplerCache.Insert(
            samplerKey,
            mDefaultSampler);

        return true;
    }

    bool XJRenderResourceManager::CheckAccess() const
    {
        if (!mInitialized)
        {
            spdlog::error(
                "RenderResourceManager is not initialized.");

            return false;
        }

        if (!mContext.Device ||
            !mContext.Device->IsValid())
        {
            spdlog::error(
                "RenderResourceManager device is invalid.");

            return false;
        }

        if (!mContext.Device->IsOnRenderThread())
        {
            spdlog::error(
                "RenderResourceManager access requires "
                "render thread.");

            return false;
        }

        return true;
    }

    std::shared_ptr<XJMesh>
    XJRenderResourceManager::AcquireMesh(
        XJAssetHandle handle)
    {
        if (!CheckAccess() ||
            handle == 0)
        {
            return nullptr;
        }

        const auto meta = mContext.Registry->GetMeta(handle);

        if (!meta ||
            meta->Type != XJAssetType::Mesh)
        {
            spdlog::error(
                "Invalid mesh asset handle={}",
                handle);

            return nullptr;
        }

        XJMeshResourceKey key;

        key.Handle = handle;

        key.MeshIndex = 0;

        key.Revision = GetAssetRevision(handle);

        key.Source.SourcePath = meta->SourcePath;

        return mMeshCache.GetOrCreate(
            key,
            [&]() -> std::shared_ptr<XJMesh>
            {
                const std::string source = meta->SourcePath.generic_string();

                // 保留当前工程已有的内置 Mesh 路径。
                if (source == "builtin://mesh/TJCube" ||
                    source == "builtin:/mesh/TJCube")
                {
                    auto mesh = XJMeshFactory::CreateCubeMesh(
                            mContext.Device);

                    if (!mesh ||
                        !mesh->IsValid())
                    {
                        return nullptr;
                    }

                    return mesh;
                }

                spdlog::error(
                    "Unsupported mesh source: {}",
                    source);

                return nullptr;
            });
    }

    std::shared_ptr<XJMesh>
    XJRenderResourceManager::AcquireModelMesh(
        XJAssetHandle modelHandle,
        uint32_t meshIndex,
        const XJMeshAsset& asset,
        const XJResourceSourceStamp& source)
    {
        if (!CheckAccess() ||
            modelHandle == 0)
        {
            return nullptr;
        }

        const auto meta = mContext.Registry->GetMeta(modelHandle);

        if (!meta ||
            meta->Type != XJAssetType::Model ||
            meta->SourcePath != source.SourcePath)
        {
            spdlog::error(
                "Invalid model mesh source. Handle={}",
                modelHandle);

            return nullptr;
        }

        XJMeshResourceKey key;

        key.Handle = modelHandle;

        key.MeshIndex = meshIndex;

        key.Revision = GetAssetRevision(modelHandle);

        key.Source = source;

        return mMeshCache.GetOrCreate(
            key,
            [&]() -> std::shared_ptr<XJMesh>
            {
                auto mesh = XJMeshFactory::CreateFromAsset(
                        mContext.Device,
                        asset);

                if (!mesh ||
                    !mesh->IsValid() ||
                    mesh->GetSubmeshCount() == 0 ||
                    mesh->GetMaterialSlotCount() == 0)
                {
                    spdlog::error(
                        "Model GPU mesh creation failed. "
                        "Handle={}, MeshIndex={}",
                        modelHandle,
                        meshIndex);

                    return nullptr;
                }

                return mesh;
            });
    }

    std::shared_ptr<XJTexture>
    XJRenderResourceManager::AcquireTexture(
        XJAssetHandle handle,
        const XJTextureCreateInfo& createInfo)
    {
        if (!CheckAccess() ||
            handle == 0)
        {
            return nullptr;
        }

        const auto meta = mContext.Registry->GetMeta(handle);

        if (!meta ||
            meta->Type != XJAssetType::Texture)
        {
            spdlog::warn(
                "Invalid texture handle={}",
                handle);

            return nullptr;
        }

        XJTextureResourceKey key;

        key.Handle = handle;

        key.Revision = GetAssetRevision(handle);

        key.CreateInfo = createInfo;

        return mTextureCache.GetOrCreate(
            key,
            [&]() -> std::shared_ptr<XJTexture>
            {
                try
                {
                    // 从磁盘读取并解码 CPU TextureAsset。
                    auto textureAsset = XJTextureImporter::ImportTexture(
                            meta->SourcePath.string());

                    if (!textureAsset)
                    {
                        spdlog::warn(
                            "Texture import failed: {}",
                            meta->SourcePath.string());

                        return nullptr;
                    }

                    // 根据创建参数上传到 GPU。
                    auto texture = XJTextureFactory::
                            CreateTextureFromAsset(
                                mContext.Device,
                                *textureAsset,
                                createInfo);

                    if (!texture)
                    {
                        spdlog::warn(
                            "GPU texture creation failed: {}",
                            meta->SourcePath.string());

                        return nullptr;
                    }

                    spdlog::debug(
                        "GPU texture created: {}",
                        meta->SourcePath.string());

                    return texture;
                }
                catch (const std::exception& e)
                {
                    spdlog::error(
                        "Texture load exception: {}",
                        e.what());

                    return nullptr;
                }
            });
    }

    std::shared_ptr<XJSampler>
    XJRenderResourceManager::AcquireSampler(
        const XJSamplerResourceKey& key)
    {
        if (!CheckAccess())
            return nullptr;

        return mSamplerCache.GetOrCreate(
            key,
            [&]()
            {
                return XJSamplerFactory::Create(
                    mContext.Device,
                    key);
            });
    }

    void XJRenderResourceManager::PrepareScope(
        XJMaterialScope& scope)
    {
        // 同一作用域只能复用当前项目、当前设备创建的材质。
        if (scope.mOwnerId != mManagerId)
        {
            scope.Clear();
            scope.mOwnerId = mManagerId;
        }
    }

    std::shared_ptr<XJSurfaceMaterial>
    XJRenderResourceManager::AcquireMaterial(
        XJAssetHandle handle,
        XJMaterialScope& scope)
    {
        if (!CheckAccess() ||
            handle == 0)
        {
            return nullptr;
        }

        PrepareScope(scope);

        // 删除资产或切换类型后，旧作用域中的强引用不能让损坏的引用通过验证。
        const auto meta = mContext.Registry->GetMeta(handle);
        if (!meta || meta->Type != XJAssetType::Material)
        {
            scope.Invalidate(handle);
            spdlog::error("Invalid material handle={}", handle);
            return nullptr;
        }

        const auto revision = GetAssetRevision(handle);
        const auto cached = scope.mMaterials.find(handle);
        if (cached != scope.mMaterials.end() && cached->second.Revision == revision &&
            cached->second.Material)
        {
            return cached->second.Material;
        }

        try
        {
            // 读取材质资产。
            auto materialAsset = XJMaterialImporter::ImportMaterial(
                    meta->SourcePath.string());

            if (!materialAsset)
            {
                spdlog::error(
                    "Material import failed: {}",
                    meta->SourcePath.string());

                return nullptr;
            }

            // Importer 加载后补齐资产元数据。
            materialAsset->mHandle = meta->Handle;

            materialAsset->mName = meta->Name;

            materialAsset->mPath = meta->SourcePath;

            // 创建可修改的独立材质对象。
            auto material = mMaterialFactory.CreateFromAsset(
                    *materialAsset,
                    mWhiteTexture,
                    mDefaultSampler);

            if (!material ||
                !material->HasRuntimeParameterBlock())
            {
                spdlog::error(
                    "Runtime material creation failed: {}",
                    meta->SourcePath.string());

                return nullptr;
            }

            // 仅在当前作用域内缓存运行时材质。
            XJMaterialScope::Entry entry;

            entry.Revision = revision;

            entry.Material = material;

            scope.mMaterials.insert_or_assign(
                handle,
                std::move(entry));

            return material;
        }
        catch (const std::exception& e)
        {
            spdlog::error(
                "Material load exception: {}",
                e.what());

            return nullptr;
        }
    }

    std::shared_ptr<XJSurfaceMaterial>
    XJRenderResourceManager::AcquireDefaultMaterial(
        XJMaterialScope& scope)
    {
        if (!CheckAccess())
            return nullptr;

        PrepareScope(scope);

        if (scope.mDefaultMaterial)
            return scope.mDefaultMaterial;

        // 与显式材质走相同的失败路径，避免默认 Shader 载入异常中断场景验证。
        try
        {
            auto material = mMaterialFactory.CreateDefaultMaterial(
                mWhiteTexture, mDefaultSampler, mContext.DefaultShaderPath);
            if (!material || !material->HasRuntimeParameterBlock())
            {
                spdlog::error("Default material creation failed: {}", mContext.DefaultShaderPath.string());
                return nullptr;
            }
            scope.mDefaultMaterial = material;
            return material;
        }
        catch (const std::exception& e)
        {
            spdlog::error("Default material load failed: {}", e.what());
            return nullptr;
        }
    }

    std::shared_ptr<XJSurfaceMaterial>
    XJRenderResourceManager::ResolveMaterial(
        const XJAssetRef& ref,
        XJMaterialScope& scope)
    {
        // 没有提供材质引用。
        // 允许自动使用默认材质。
        if (ref.Handle == 0)
        {
            return AcquireDefaultMaterial(scope);
        }

        // 提供了明确引用，但类型错误。
        // 这种情况需要报告资产错误。
        if (ref.Type != XJAssetType::Material)
        {
            spdlog::error(
                "Material reference type mismatch. "
                "Handle={}",
                ref.Handle);

            return nullptr;
        }

        return AcquireMaterial(
            ref.Handle,
            scope);
    }

    uint64_t XJRenderResourceManager::GetAssetRevision(
        XJAssetHandle handle) const
    {
        const auto it = mAssetRevisions.find(handle);

        if (it == mAssetRevisions.end())
            return 0;

        return it->second;
    }

    void XJRenderResourceManager::InvalidateAsset(
        XJAssetHandle handle)
    {
        if (!CheckAccess() ||
            handle == 0)
        {
            return;
        }

        // 递增资源版本。
        //
        // 已经存在的 MaterialScope 可以通过版本号判断
        // 自己缓存的材质是否仍然有效。
        ++mAssetRevisions[handle];

        // 同一个 Model 可能有多个 GPU Mesh。
        // 需要删除该 Handle 对应的全部子 Mesh 缓存。
        mMeshCache.InvalidateIf(
            [handle](const XJMeshResourceKey& key)
            {
                return key.Handle == handle;
            });

        // 同一个 Texture 可能存在多个 Format 版本。
        mTextureCache.InvalidateIf(
            [handle](const XJTextureResourceKey& key)
            {
                return key.Handle == handle;
            });

        spdlog::debug(
            "Render asset invalidated. "
            "Handle={}, Revision={}",
            handle,
            GetAssetRevision(handle));
    }

    void XJRenderResourceManager::CollectGarbage()
    {
        if (!CheckAccess())
            return;

        mMeshCache.CollectExpired();

        mTextureCache.CollectExpired();

        mSamplerCache.CollectExpired();

        mMaterialFactory.ClearExpiredMaterials();
    }

    XJRenderResourceStats
    XJRenderResourceManager::GetStatistics() const
    {
        XJRenderResourceStats stats;

        if (!CheckAccess())
            return stats;

        auto readStats =
            [](const auto& cache)
            {
                XJResourceCacheStats result;

                result.EntryCount = cache.GetEntryCount();

                result.LiveCount = cache.GetLiveCount();

                result.HitCount = cache.GetHitCount();

                result.MissCount = cache.GetMissCount();

                result.CreateCount = cache.GetCreateCount();

                return result;
            };

        stats.Mesh = readStats(mMeshCache);

        stats.Texture = readStats(mTextureCache);

        stats.Sampler = readStats(mSamplerCache);

        stats.MaterialInstanceCount = mMaterialFactory.GetMaterialSize<
                XJSurfaceMaterial>();

        return stats;
    }

    void XJRenderResourceManager::Shutdown()
    {
        // 允许多次执行 Shutdown。
        if (!mInitialized &&
            !mContext.Device)
        {
            return;
        }

        mInitialized = false;

        // 清理弱引用索引。
        mMeshCache.Clear();

        mTextureCache.Clear();

        mSamplerCache.Clear();

        mAssetRevisions.clear();

        // 释放默认资源的强引用。
        mDefaultSampler.reset();

        mNormalTexture.reset();

        mBlackTexture.reset();

        mWhiteTexture.reset();

        mMaterialFactory.ClearExpiredMaterials();

        mMeshCache.ResetStatistics();

        mTextureCache.ResetStatistics();

        mSamplerCache.ResetStatistics();

        // 解除外部依赖。
        mContext = {};

        mManagerId = 0;

        spdlog::info(
            "RenderResourceManager shutdown.");
    }

}
