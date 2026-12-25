#ifndef XJ_RENDER_RESOURCE_CACHE_H
#define XJ_RENDER_RESOURCE_CACHE_H

#include <map>
#include <memory>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace XJ
{
    // 通用 GPU 资源弱引用缓存。
    //
    // Cache 只提供复用能力。
    // 资源的实际生命周期由持有 shared_ptr 的对象决定。
    //
    // 当前仅允许在渲染线程访问。
    template<typename Key, typename Resource>
    class XJRenderResourceCache
    {
        public:
            using ResourcePtr = std::shared_ptr<Resource>;
            using WeakResourcePtr = std::weak_ptr<Resource>;


            // 尝试获取已有资源。
            ResourcePtr Find(const Key& key)
            {
                auto it = mResources.find(key);

                if (it == mResources.end())
                {
                    ++mMissCount;
                    return nullptr;
                }

                // weak_ptr::lock()
                // 尝试获取资源的强引用。
                auto resource = it->second.lock();

                if (!resource)
                {
                    // 原资源已被释放。
                    // 顺便删除失效记录。
                    mResources.erase(it);

                    ++mMissCount;
                    return nullptr;
                }

                ++mHitCount;

                return resource;
            }


            // 加入缓存。
            void Insert(const Key& key, const ResourcePtr& resource)
            {
                if (!resource)
                    return;

                mResources.insert_or_assign(key, resource);
                ++mCreateCount;
            }


            // 尝试获取资源。
            // 缓存没有命中时调用创建函数。
            template<typename Creator>
            ResourcePtr GetOrCreate(const Key& key, Creator&& creator)
            {
                if (auto resource = Find(key))
                    return resource;

                auto resource = std::forward<Creator>(creator)();

                // 创建失败不写入缓存。
                // 下一次请求仍允许重试。
                if (!resource)
                    return nullptr;

                Insert(key, resource);
                return resource;
            }


            // 清理已经没有使用者的缓存记录。
            void CollectExpired()
            {
                std::erase_if(
                    mResources,
                    [](const auto& item)
                    {
                        return item.second.expired();
                    });
            }


            // 根据指定条件删除缓存记录。
            //
            // 主要用于资源重新导入以及热重载。
            template<typename Predicate>
            void InvalidateIf(Predicate&& predicate)
            {
                std::erase_if(
                    mResources,
                    [&](const auto& item)
                    {
                        return predicate(item.first);
                    });
            }


            // 清空缓存索引。
            // 已经被外部 shared_ptr 持有的资源仍然有效。
            void Clear()
            {
                mResources.clear();
            }


            size_t GetEntryCount() const
            {
                return mResources.size();
            }


            size_t GetLiveCount() const
            {
                size_t count = 0;

                for (const auto& [key, resource] :
                     mResources)
                {
                    if (!resource.expired())
                        ++count;
                }

                return count;
            }


            uint64_t GetHitCount() const
            {
                return mHitCount;
            }

            uint64_t GetMissCount() const
            {
                return mMissCount;
            }

            uint64_t GetCreateCount() const
            {
                return mCreateCount;
            }


            void ResetStatistics()
            {
                mHitCount = 0;
                mMissCount = 0;
                mCreateCount = 0;
            }


        private:
            std::map<Key, WeakResourcePtr> mResources;
            uint64_t mHitCount = 0;
            uint64_t mMissCount = 0;
            uint64_t mCreateCount = 0;
    };
}

#endif