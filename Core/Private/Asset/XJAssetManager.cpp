#include "Asset/XJAssetManager.h"
#include "Asset/XJTextureAsset.h"
#include "Asset/XJMaterialAsset.h"
#include "Asset/XJModelAsset.h"
#include "Asset/XJScriptAsset.h"
#include "Asset/XJSceneAsset.h"
#include "Asset/XJAssetPathUtils.h"
#include <spdlog/spdlog.h>
#include <algorithm>
#include <type_traits>
#include <variant>

namespace XJ
{
    XJAssetManager::Entry& XJAssetManager::Observe(const XJAssetMeta& meta) const
    {
        Stamp stamp{meta.Type, meta.Name, meta.SourcePath, meta.ImportedPath};
        if (mSource.TrackFiles && !IsBuiltinAssetPath(meta.SourcePath))
        {
            std::error_code ec;
            stamp.Time = std::filesystem::last_write_time(meta.SourcePath, ec);
            if (!ec)
                stamp.Size = std::filesystem::file_size(meta.SourcePath, ec);
            stamp.Present = !ec;
        }

        auto& entry = mEntries[meta.Handle];
        if (!entry.Revision || entry.Source != stamp)
        {
            // 仅撤销缓存拥有权，已发给其他场景的 shared_ptr 继续有效。
            entry = {};
            entry.Source = std::move(stamp);
            entry.Revision = ++mSerial;
        }
        return entry;
    }

    uint64_t XJAssetManager::TextureRevision(XJAssetHandle h) const
    {
        auto meta = mRegistry.GetMeta(h);
        if (!meta || meta->Type != XJAssetType::Texture)
        {
            if (!meta) mEntries.erase(h);
            return 0;
        }
        return Observe(*meta).Revision;
    }

    void XJAssetManager::RefreshDependencies(Entry& entry) const
    {
        // 只沿 Material -> Texture 检查一层，避免递归依赖。
        for (auto& [texture, version] : entry.Textures)
        {
            const auto current = TextureRevision(texture);
            if (version != current)
            {
                version = current;
                entry.Value.reset();
                entry.Revision = ++mSerial;
            }
        }
    }

    uint64_t XJAssetManager::GetRevision(XJAssetHandle h) const
    {
        const auto meta = mRegistry.GetMeta(h);
        if (!meta)
        {
            mEntries.erase(h);
            return 0;
        }
        auto& entry = Observe(*meta);
        RefreshDependencies(entry);
        return entry.Revision;
    }

    void XJAssetManager::Invalidate(XJAssetHandle h)
    {
        // 版本按需分配。下次 Observe 一定得到更大的序号。
        mEntries.erase(h);
    }

    void XJAssetManager::InvalidateAll()
    {
        mEntries.clear(); // 不重置 mSerial，避免与外部旧 Key 冲突。
    }

    void XJAssetManager::TrimUnused()
    {
        for (auto& [h, entry] : mEntries)
            if (entry.Value.use_count() == 1)
                entry.Value.reset(); // 保留版本，避免 GPU 缓存无故失效。
    }

    size_t XJAssetManager::CachedCount() const
    {
        return std::count_if(mEntries.begin(), mEntries.end(),
            [](const auto& item) { return bool(item.second.Value); });
    }

    template<class T>
    std::shared_ptr<const T> XJAssetManager::Load(
        XJAssetHandle h, XJAssetType type, const XJAssetSource::Reader<T>& reader) const
    {
        if (!h || !reader) return nullptr;
        const auto meta = mRegistry.GetMeta(h);
        if (!meta)
        {
            mEntries.erase(h);
            return nullptr;
        }
        if (meta->Type != type) return nullptr;

        auto& entry = Observe(*meta);
        RefreshDependencies(entry);
        if (entry.Value)
            return std::static_pointer_cast<const T>(entry.Value);

        const uint64_t requested = entry.Revision;
        try
        {
            auto result = reader(*meta);
            if (!result) return nullptr; // 失败允许重试。
            result->mHandle = h;
            result->mType = type;
            result->mName = meta->Name;
            result->mPath = meta->SourcePath;

            // 读取期间发生文件变化或显式失效，丢弃过期结果。
            if (GetRevision(h) != requested) return nullptr;
            auto& target = mEntries.at(h);
            if constexpr (std::is_same_v<T, XJMaterialAsset>)
            {
                target.Textures.clear();
                auto track = [&](XJAssetHandle texture)
                {
                    if (texture && texture != h)
                        target.Textures.emplace_back(texture, TextureRevision(texture));
                };
                track(result->AlbedoTexture);
                track(result->NormalTexture);
                track(result->MetallicRoughnessTexture);
                for (const auto& [name, value] : result->Parameters)
                    if (auto texture = std::get_if<XJAssetHandle>(&value))
                        track(*texture);
            }
            // 保留脚本诊断，是否允许进入 Play 由场景验证决定。
            target.Value = result;
            return result;
        }
        catch (const std::exception& e)
        {
            spdlog::error("Asset {} read failed: {}", h, e.what());
            return nullptr;
        }
    }

    std::shared_ptr<const XJTextureAsset> XJAssetManager::LoadTexture(XJAssetHandle h) const
    {
        return Load(h, XJAssetType::Texture, mSource.ReadTexture);
    }

    std::shared_ptr<const XJMaterialAsset> XJAssetManager::LoadMaterial(XJAssetHandle h) const
    {
        return Load(h, XJAssetType::Material, mSource.ReadMaterial);
    }

    std::shared_ptr<const XJMeshAsset> XJAssetManager::LoadMesh(XJAssetHandle h) const
    {
        return Load(h, XJAssetType::Mesh, mSource.ReadMesh);
    }

    std::shared_ptr<const XJModelAsset> XJAssetManager::LoadModel(XJAssetHandle h) const
    {
        return Load(h, XJAssetType::Model, mSource.ReadModel);
    }

    std::shared_ptr<const XJScriptAsset> XJAssetManager::LoadScript(XJAssetHandle h) const
    {
        return Load(h, XJAssetType::Script, mSource.ReadScript);
    }

    std::shared_ptr<const XJSceneAsset> XJAssetManager::LoadScene(XJAssetHandle h) const
    {
        return Load(h, XJAssetType::Scene, mSource.ReadScene);
    }
}