#include "ECS/XJScene.h"

#include "ECS/XJEntity.h"
#include "ECS/XJEntityFactory.h"

#include <spdlog/spdlog.h>

namespace XJ
{

    //构造函数：初始化场景，创建根节点
    XJScene::XJScene()
    {
        mLifetimeToken = std::make_shared<uint8_t>(0);
        mRootNode = std::make_shared<XJNode>();
        mRootNode->XJSetName("RootNode");
    }
    //析构函数：在销毁场景时清理所有资源
    XJScene::~XJScene()
    {
        DestroyAllEntity();
        mRootNode.reset();
        mLifetimeToken.reset();
    }

    // 保留 Scene 原有入口，统一由工厂决定 UUID 和基础组件的创建方式。
    XJEntity* XJScene::CreateEntity(const std::string& name)
    {
        return XJEntityFactory::Create(*this, name);
    }

    XJEntity* XJScene::CreateEntityWithUUID(const XJUUID& id, const std::string& name)
    {
        return XJEntityFactory::CreateWithUUID(*this, id, name);
    }

    XJEntity* XJScene::CreateEntityWithTransform(const std::string& name)
    {
        return XJEntityFactory::CreateWithTransform(*this, name);
    }

    XJEntity* XJScene::CreateEntityWithUUIDAndTransform(const XJUUID& id, const std::string& name)
    {
        return XJEntityFactory::CreateWithUUIDAndTransform(*this, id, name);
    }

    XJEntity* XJScene::FindEntityByUUID(const XJUUID &id) const
    {
        if(id.mUUID == 0)
            return nullptr; // 如果 UUID 无效，直接返回空指针

        const auto it = mEntitiesByUUID.find(id);

        if (it == mEntitiesByUUID.end())
        {
            return nullptr;
        }

        return GetEntity(it->second);// 如果没有找到对应的实体，返回空指针
    }

    XJEntity* XJScene::CreateEntityInternal(const XJUUID& id, const std::string& name)
    {
        // 场景正在销毁全部实体时，禁止创建新实体。
        if (mDestroyingAll)
        {
            spdlog::error(
                "Cannot create entity while scene is being destroyed.");

            return nullptr;
        }

        // UUID 必须有效，并且在当前场景内唯一。
        if (!id || mEntitiesByUUID.contains(id))
        {
            spdlog::error(
                "Invalid or duplicate entity UUID={}, name='{}'",
                static_cast<uint64_t>(id),
                name);

            return nullptr;
        }

        // 创建 EnTT 底层实体。
        entt::entity enttEntity = mEcsRegistry.create();

        bool entityInserted = false;
        bool uuidInserted = false;

        try
        {
            // 创建引擎自己的实体包装对象。
            auto entity = std::make_shared<XJEntity>(enttEntity, this);

            // 注册到场景实体容器。
            entityInserted = mEntities.emplace(enttEntity, entity).second;

            if (!entityInserted)
            {
                spdlog::error(
                    "Entity registration failed.");

                mEcsRegistry.destroy(enttEntity);

                return nullptr;
            }

            // 建立 UUID 到 EnTT Entity 的映射。
            uuidInserted = mEntitiesByUUID.emplace(id, enttEntity).second;

            if (!uuidInserted)
            {
                mEntities.erase(enttEntity);
                mEcsRegistry.destroy(enttEntity);

                return nullptr;
            }

            // 初始化实体基础信息。
            entity->XJSetUUID(id);

            entity->XJSetName(name.empty() ? "Entity" : name);

            // 默认挂载到场景根节点。
            if (mRootNode)
            {
                mRootNode->XJAddChild(entity.get());
            }

            // 场景结构发生变化。
            ++mStructureRevision;

            return entity.get();
        }
        catch (...)
        {
            // 创建过程发生异常时，清理已经注册的数据。
            // 保证场景和 EnTT 的实体记录一致。

            if (uuidInserted)
                mEntitiesByUUID.erase(id);

            if (entityInserted)
                mEntities.erase(enttEntity);

            if (mEcsRegistry.valid(enttEntity))
                mEcsRegistry.destroy(enttEntity);

            throw;
        }
    }

     // DestroyEntity：立即销毁指定实体。不要在 registry.view().each() 内调用。
    void XJScene::DestroyEntity(const XJEntity* entity)
    {
        if (mScriptExecutionDepth != 0)
        {
            QueueDestroyEntity(entity);
            return;
        }

        DestroyEntityImmediate(entity);
    }

    void XJScene::QueueDestroyEntity(const XJEntity* entity)
    {
        if (!entity)
            return;
        const entt::entity ecsEntity = entity->GetEcsEntity();
        // 不接受其他 Scene 中数值相同的 EnTT ID。
        auto it = mEntities.find(ecsEntity);
        if (it == mEntities.end() || it->second.get() != entity ||
            !mEcsRegistry.valid(ecsEntity) || mDestroyingEntities.contains(ecsEntity))
            return;

        if (mPendingDestroySet.insert(ecsEntity).second)
            mPendingDestroyEntities.push_back(ecsEntity);
    }

    void XJScene::FlushDestroyQueue()
    {

        if(mScriptExecutionDepth != 0)
        {
            return;
        }

        std::vector<entt::entity> pending = std::move(mPendingDestroyEntities);
        mPendingDestroyEntities.clear();
        mPendingDestroySet.clear();

        for (entt::entity ecsEntity : pending)
        {
            XJEntity* entity = GetEntity(ecsEntity);
            if (entity)
                DestroyEntityImmediate(entity);
        }
    }

    void XJScene::DestroyEntityImmediate(const XJEntity* entity)
    {
        if (!entity)
            return;

        const entt::entity ecsEntity = entity->GetEcsEntity();
        const auto entityIt =  mEntities.find(ecsEntity);
        if (entityIt == mEntities.end() ||
            entityIt->second.get() != entity ||
            !mEcsRegistry.valid(ecsEntity))
        {
            return;
        }
    
        if(!mDestroyingEntities.insert(ecsEntity).second)
        {
            spdlog::warn("DestroyEntityImmediate skipped: entity is already being destroyed, entt={}", static_cast<uint32_t>(ecsEntity));
            return;
        }
         // 保持 wrapper 有效，回调中的场景创建也不会使它失效。
        const std::shared_ptr<XJEntity> entityOwner = entityIt->second;
        XJEntity* entityToDestroy = entityOwner.get();

        struct DestroyGuard
        {
            std::unordered_set<entt::entity>& Entities;
            entt::entity Entity;

            ~DestroyGuard()
            {
                Entities.erase(Entity);
            }
        } guard{mDestroyingEntities, ecsEntity};

        // 保存 ECS ID，而不是跨递归保留可能失效的 child 指针。
        std::vector<entt::entity> childIds;
        for (XJNode* child : entityToDestroy->XJGetChildren())
        {
            if (XJEntity* childEntity = dynamic_cast<XJEntity*>(child))
                childIds.push_back(childEntity->GetEcsEntity());
        }

        for (const entt::entity childId : childIds)
        {
            if (XJEntity* child = GetEntity(childId))
                DestroyEntityImmediate(child);
        }
        // 此时 UUID、registry、Transform 等组件仍然有效。
        // 通知中的递归删除/清空必须排队，避免重入正在销毁的实体。
        {
            ScriptExecutionScope notificationScope(*this);
            mBeforeEntityDestroy.publish(*entityToDestroy);
        }
        if (XJNode* parent = entityToDestroy->XJGetParent())
            parent->XJRemoveChild(entityToDestroy);


        const XJUUID uuid = entityToDestroy->XJGetUUID();
        const auto uuidIt = mEntitiesByUUID.find(uuid);
        if (uuidIt != mEntitiesByUUID.end() && uuidIt->second == entityToDestroy->GetEcsEntity())
            mEntitiesByUUID.erase(uuidIt);
    
        if (mEcsRegistry.valid(ecsEntity))
            mEcsRegistry.destroy(ecsEntity);

        mPendingDestroySet.erase(ecsEntity);
        // 回调可能创建实体导致 unordered_map rehash，不继续使用旧 iterator。
        mEntities.erase(ecsEntity);
        ++mStructureRevision;
    }

     
    void XJScene::DestroyAllEntity() // DestroyAllEntity：销毁场景中的所有实体
    {

        if (mScriptExecutionDepth != 0)
        {
            for (const auto& [ecsEntity, entity] : mEntities)
            {
                (void)ecsEntity;
                QueueDestroyEntity(entity.get());
            }
            return;
        }

        if (mDestroyingAll)
            return;

        mDestroyingAll = true;

        struct ResetGuard
        {
            bool& Flag;

            ~ResetGuard()
            {
                Flag = false;
            }
        } guard{mDestroyingAll};

        while (!mEntities.empty())
        {
            // 每个实体必须经过通知路径，不能直接 registry.clear()。
            const auto entity = mEntities.begin()->second;
            DestroyEntityImmediate(entity.get());
        }

        mPendingDestroyEntities.clear();
        mPendingDestroySet.clear();
        mEntitiesByUUID.clear();

        if (mRootNode)
            mRootNode->XJClearChildren();
    }

    // GetEntity：根据实体 ID 获取对应的实体对象
    XJEntity *XJScene::GetEntity(entt::entity enttEntity) const
    {
        auto it = mEntities.find(enttEntity);
        if (it == mEntities.end())
            return nullptr;

        if (!mEcsRegistry.valid(enttEntity))
            return nullptr;

        return it->second.get();
    }

    const std::unordered_map<entt::entity, std::shared_ptr<XJEntity>>& XJScene::GetEntities() const
    {
        return mEntities;
    }
}
