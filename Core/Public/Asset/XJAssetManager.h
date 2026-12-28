#ifndef XJ_ASSET_MANAGER_H
#define XJ_ASSET_MANAGER_H

#include "Asset/XJAssetRegistry.h"
#include "Asset/XJAssetSource.h"
#include <memory>
#include <unordered_map>
#include <vector>
#include <utility>


namespace XJ
{

    // 每个 Project 一个实例。所有调用在宿主主线程串行执行。
    class XJAssetManager
    {
        public:
            XJAssetManager(XJAssetRegistry& registry, XJAssetSource source)
                : mRegistry(registry), mSource(std::move(source)) {}
            XJAssetManager(const XJAssetManager&) = delete;
            XJAssetManager& operator=(const XJAssetManager&) = delete;

            XJAssetRegistry& GetRegistry() const noexcept { return mRegistry; }
            bool IsValid() const noexcept { return mSource.IsValid(); }

            std::shared_ptr<const XJTextureAsset> LoadTexture(XJAssetHandle h) const;
            std::shared_ptr<const XJMaterialAsset> LoadMaterial(XJAssetHandle h) const;
            std::shared_ptr<const XJMeshAsset> LoadMesh(XJAssetHandle h) const;
            std::shared_ptr<const XJModelAsset> LoadModel(XJAssetHandle h) const;
            std::shared_ptr<const XJScriptAsset> LoadScript(XJAssetHandle h) const;
            std::shared_ptr<const XJSceneAsset> LoadScene(XJAssetHandle h) const;

            // 0 表示句柄不存在。GPU Key、材质 Scope、模型准备缓存共享此版本。
            uint64_t GetRevision(XJAssetHandle h) const;
            void Invalidate(XJAssetHandle h);
            void InvalidateAll();
            void TrimUnused();
            size_t CachedCount() const;

        private:
            struct Stamp
            {
                XJAssetType Type{};
                std::string Name;
                std::filesystem::path Path, Imported;
                std::filesystem::file_time_type Time{};
                std::uintmax_t Size{};
                bool Present = true;
                bool operator==(const Stamp&) const = default;
            };
            struct Entry
            {
                Stamp Source;
                uint64_t Revision = 0;
                std::shared_ptr<const XJAsset> Value;
                // 材质依赖的纹理版本。即使释放 CPU 定义，也保留依赖。
                std::vector<std::pair<XJAssetHandle, uint64_t>> Textures;
            };

            Entry& Observe(const XJAssetMeta& meta) const;
            uint64_t TextureRevision(XJAssetHandle h) const;
            void RefreshDependencies(Entry& entry) const;
            template<class T>
            std::shared_ptr<const T> Load(XJAssetHandle h, XJAssetType type,
                                          const XJAssetSource::Reader<T>& reader) const;

            XJAssetRegistry& mRegistry;
            XJAssetSource mSource;
            // const 查询可以填充缓存；这并不提供并发保护。
            mutable uint64_t mSerial = 0;
            mutable std::unordered_map<XJAssetHandle, Entry> mEntries;
    };
}
#endif