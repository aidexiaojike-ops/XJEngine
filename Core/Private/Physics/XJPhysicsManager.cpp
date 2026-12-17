#include "Physics/XJPhysicsManager.h"

#include "Physics/XJPhysicsFactory.h"
#include "Physics/XJPhysicsWorld.h"
#include "Physics/XJPhysicsQueryService.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <spdlog/spdlog.h>

namespace XJ
{
    class XJPhysicsManager::Impl
    {
        public:
            struct BodyRecord
            {
                XJPhysicsBodyId Id;

                XJMotionType MotionType = XJMotionType::Static;
            };

            struct JointRecord
            {
                XJPhysicsJointId Id = 0;

                XJUUID EntityA{ 0 };
                XJUUID EntityB{ 0 };
            };

            std::unique_ptr<XJPhysicsWorld> World;
            std::unique_ptr<XJPhysicsQueryService> Query;
            EntityValidator ValidateEntity;
            std::unordered_map<XJUUID, BodyRecord> Bodies;

            // 使用原始打包值，避免公开 Jolt 类型。
            std::unordered_map<uint32_t, XJUUID> ReverseBodies;
            std::unordered_map< XJUUID, XJPhysicsCharacterId> Characters;
            std::unordered_map<XJUUID, JointRecord> Joints;
            std::unordered_set<XJUUID> PendingDestroy;
            std::vector<XJPhysicsCommand> PendingCommands;

            uint64_t TotalSteps = 0;

            bool IsReady() const
            {
                return World && World->IsInitialized();
            }

            bool IsAlive(XJUUID entity) const
            {
                if (entity == XJUUID(0))
                    return false;

                if (PendingDestroy.contains(entity))
                    return false;

                return !ValidateEntity || ValidateEntity(entity);
            }

            void DestroyRelatedJoints(XJUUID entity)
            {
                for (auto it = Joints.begin(); it != Joints.end();)
                {
                    const auto& joint = it->second;

                    if (joint.EntityA == entity ||  joint.EntityB == entity)
                    {
                        World->DestroyJoint(joint.Id);
                        it = Joints.erase(it);
                    }
                    else
                    {
                        ++it;
                    }
                }
            }

            void DestroyObject(XJUUID entity)
            {
                if (!IsReady())
                    return;

                DestroyRelatedJoints(entity);

                if (auto it = Characters.find(entity); it != Characters.end())
                {
                    World->DestroyCharacter(it->second);
                    Characters.erase(it);
                }

                if (auto it = Bodies.find(entity);  it != Bodies.end())
                {
                    const auto id = it->second.Id;

                    World->DestroyBody(id);
                    ReverseBodies.erase(id.Value);
                    Bodies.erase(it);
                }
            }

            void ExecuteCommands()
            {
                for (const auto& command : PendingCommands)
                {
                    if (!IsAlive(command.Entity))
                        continue;

                    const auto it = Bodies.find(command.Entity);

                    if (it == Bodies.end())
                        continue;

                    const auto& body = it->second;

                    switch (command.Type)
                    {
                        case XJPhysicsCommandType::Teleport:
                        {
                            World->SetBodyPose(
                                body.Id,
                                command.Position,
                                command.Rotation,
                                true);

                            break;
                        }

                        case XJPhysicsCommandType::AddForce:
                        {
                            if (body.MotionType == XJMotionType::Dynamic)
                            {
                                World->AddForce(body.Id, command.Vector);
                            }

                            break;
                        }

                        case XJPhysicsCommandType::AddImpulse:
                        {
                            if (body.MotionType == XJMotionType::Dynamic)
                            {
                                World->AddImpulse(
                                    body.Id,
                                    command.Vector);
                            }

                            break;
                        }

                        case XJPhysicsCommandType::SetLinearVelocity:
                        {
                            if (body.MotionType != XJMotionType::Static)
                            {
                                World->SetLinearVelocity( body.Id,  command.Vector);
                            }

                            break;
                        }
                    }
                }

                PendingCommands.clear();
            }
    };
    //初始化  销毁
    XJPhysicsManager::XJPhysicsManager() : mImpl(std::make_unique<Impl>())
    {
    }

    XJPhysicsManager::~XJPhysicsManager()
    {
        Shutdown();
    }

    XJPhysicsResult XJPhysicsManager::Initialize(const XJPhysicsWorldConfig& config, EntityValidator validator)
    {
        if (mImpl->World)
            return XJPhysicsResult::AlreadyInitialized;

        const auto result = XJPhysicsFactory::CreateWorld(config, mImpl->World);

        if (result != XJPhysicsResult::Success)
            return result;

        mImpl->ValidateEntity = std::move(validator);

        mImpl->Query = std::make_unique<XJPhysicsQueryService>(*mImpl->World,
                [this](uint32_t id, XJUUID& entity)
                {
                    return ResolveBodyEntity(id, entity);
                });

        mImpl->TotalSteps = 0;
        return XJPhysicsResult::Success;
    }

    bool XJPhysicsManager::IsInitialized() const
    {
        return mImpl && mImpl->IsReady();
    }

    void XJPhysicsManager::Shutdown()
    {
        if (!mImpl)
            return;

        // QueryService 引用了 World，必须优先释放。
        mImpl->Query.reset();

        DestroyAll();

        if (mImpl->World)
        {
            mImpl->World->Shutdown();
            mImpl->World.reset();
        }

        mImpl->ValidateEntity = {};

        mImpl->TotalSteps = 0;
    }
    //创建刚体
    XJPhysicsResult XJPhysicsManager::CreateBody(XJUUID entity, const XJPhysicsBodyDesc& desc)
    {
        if (!IsInitialized())
            return XJPhysicsResult::NotInitialized;

        if (!mImpl->IsAlive(entity))
            return XJPhysicsResult::InvalidArgument;

        if (mImpl->Bodies.contains(entity) ||  mImpl->Characters.contains(entity))
        {
            return XJPhysicsResult::AlreadyInitialized;
        }

        XJPhysicsBodyId id;

        const auto result =
            XJPhysicsFactory::CreateBody(
                *mImpl->World,
                desc,
                id);

        if (result != XJPhysicsResult::Success)
            return result;

        mImpl->Bodies.emplace(
            entity,
            Impl::BodyRecord{
                id,
                desc.MotionType
            });

        mImpl->ReverseBodies.emplace(id.Value, entity);

        return XJPhysicsResult::Success;
    }

    bool XJPhysicsManager::HasBody(XJUUID entity) const
    {
        return IsInitialized() && mImpl->IsAlive(entity) && mImpl->Bodies.contains(entity);
    }

    bool XJPhysicsManager::GetBodyPose(
        XJUUID entity,
        glm::dvec3& position,
        glm::dquat& rotation) const
    {
        if (!HasBody(entity))
            return false;

        const auto& record = mImpl->Bodies.at(entity);

        return mImpl->World->GetBodyPose(
            record.Id,
            position,
            rotation);
    }

    bool XJPhysicsManager::GetBodyMotionType(XJUUID entity, XJMotionType& outType) const
    {
        if (!HasBody(entity))
            return false;

        outType = mImpl->Bodies.at(entity).MotionType;
        return true;
    }


    XJPhysicsResult XJPhysicsManager::RebuildBody(XJUUID entity, const XJPhysicsBodyDesc& desc)
    {
        if (!IsInitialized())
            return XJPhysicsResult::NotInitialized;

        if (!mImpl->IsAlive(entity))
            return XJPhysicsResult::InvalidArgument;

        auto oldIt = mImpl->Bodies.find(entity);

        if (oldIt == mImpl->Bodies.end() &&
            !mImpl->Characters.contains(entity))
        {
            return CreateBody(entity, desc);
        }

        XJPhysicsBodyMotionState motionState;

        bool restoreMotion = false;

        if (oldIt != mImpl->Bodies.end() &&
            oldIt->second.MotionType == XJMotionType::Dynamic &&
            desc.MotionType == XJMotionType::Dynamic)
        {
            restoreMotion =
                mImpl->World->GetBodyMotionState(
                    oldIt->second.Id,
                    motionState);

            if (!restoreMotion)
                return XJPhysicsResult::BodyCreationFailed;
        }

        // 1. 先创建候选对象。
        XJPhysicsBodyId candidate;

        const auto result =
            XJPhysicsFactory::CreateBody(
                *mImpl->World,
                desc,
                candidate);

        // 2. 创建失败时旧对象继续存在。
        if (result != XJPhysicsResult::Success)
            return result;

        // 3. 恢复原动态刚体运动状态。
        if (restoreMotion)
        {
            if (desc.LockLinearX)
                motionState.LinearVelocity.x = 0.0;

            if (desc.LockLinearY)
                motionState.LinearVelocity.y = 0.0;

            if (desc.LockLinearZ)
                motionState.LinearVelocity.z = 0.0;

            if (desc.LockAngularX)
                motionState.AngularVelocity.x = 0.0;

            if (desc.LockAngularY)
                motionState.AngularVelocity.y = 0.0;

            if (desc.LockAngularZ)
                motionState.AngularVelocity.z = 0.0;

            if (!desc.AllowSleep)
                motionState.Active = true;

            if (!mImpl->World->SetBodyMotionState(
                    candidate,
                    motionState))
            {
                mImpl->World->DestroyBody(candidate);

                return XJPhysicsResult::BodyCreationFailed;
            }
        }

        // 4. 候选对象准备成功，释放旧对象和关联关节。
        mImpl->DestroyObject(entity);

        // 5. 注册新对象。
        mImpl->Bodies.emplace(
            entity,
            Impl::BodyRecord{
                candidate,
                desc.MotionType
            });

        mImpl->ReverseBodies.emplace(
            candidate.Value,
            entity);

        return XJPhysicsResult::Success;
    }

    //创建角色
    XJPhysicsResult XJPhysicsManager::CreateCharacter(XJUUID entity, const XJPhysicsCharacterDesc& desc)
    {
        if (!IsInitialized())
            return XJPhysicsResult::NotInitialized;

        if (!mImpl->IsAlive(entity))
            return XJPhysicsResult::InvalidArgument;

        if (mImpl->Bodies.contains(entity) ||
            mImpl->Characters.contains(entity))
        {
            return XJPhysicsResult::AlreadyInitialized;
        }

        XJPhysicsCharacterId id = 0;

        const auto result =
            XJPhysicsFactory::CreateCharacter(
                *mImpl->World,
                desc,
                id);

        if (result != XJPhysicsResult::Success)
            return result;

        mImpl->Characters.emplace(entity, id);

        return XJPhysicsResult::Success;
    }

    XJPhysicsResult XJPhysicsManager::RebuildCharacter(XJUUID entity, const XJPhysicsCharacterDesc& desc)
    {
        if (!IsInitialized())
            return XJPhysicsResult::NotInitialized;

        if (!mImpl->IsAlive(entity))
            return XJPhysicsResult::InvalidArgument;

        XJPhysicsCharacterId candidate = 0;

        const auto result =
            XJPhysicsFactory::CreateCharacter(
                *mImpl->World,
                desc,
                candidate);

        if (result != XJPhysicsResult::Success)
            return result;

        mImpl->DestroyObject(entity);

        mImpl->Characters.emplace(entity, candidate);

        return XJPhysicsResult::Success;
    }

    bool XJPhysicsManager::HasCharacter(XJUUID entity) const
    {
        return IsInitialized() && mImpl->IsAlive(entity) && mImpl->Characters.contains(entity);
    }

    bool XJPhysicsManager::UpdateCharacter(
        XJUUID entity,
        const glm::dvec3& desiredVelocity,
        double gravityFactor,
        double deltaTime)
    {
        if (!HasCharacter(entity))
            return false;

        if (!std::isfinite(desiredVelocity.x) ||
            !std::isfinite(desiredVelocity.y) ||
            !std::isfinite(desiredVelocity.z) ||
            !std::isfinite(gravityFactor) ||
            gravityFactor < 0.0 ||
            !std::isfinite(deltaTime) ||
            deltaTime <= 0.0)
        {
            return false;
        }

        return mImpl->World->UpdateCharacter(
            mImpl->Characters.at(entity),
            desiredVelocity,
            gravityFactor,
            deltaTime);
    }

    bool XJPhysicsManager::GetCharacterPose(
        XJUUID entity,
        glm::dvec3& position,
        glm::dquat& rotation) const
    {
        if (!HasCharacter(entity))
            return false;

        return mImpl->World->GetCharacterPose(
            mImpl->Characters.at(entity),
            position,
            rotation);
    }

    //关节管理

    XJPhysicsResult XJPhysicsManager::CreateJoint(
        XJUUID owner,
        const XJPhysicsJointDesc& desc)
    {
        if (!IsInitialized())
            return XJPhysicsResult::NotInitialized;

        if (owner != desc.EntityA ||
            desc.EntityA == desc.EntityB)
        {
            return XJPhysicsResult::InvalidArgument;
        }

        if (!HasBody(desc.EntityA) ||
            !HasBody(desc.EntityB))
        {
            return XJPhysicsResult::InvalidArgument;
        }

        if (mImpl->Joints.contains(owner))
            return XJPhysicsResult::AlreadyInitialized;

        const auto& bodyA = mImpl->Bodies.at(desc.EntityA);

        const auto& bodyB = mImpl->Bodies.at(desc.EntityB);

        // 至少一端需要可运动。
        if (bodyA.MotionType == XJMotionType::Static &&
            bodyB.MotionType == XJMotionType::Static)
        {
            return XJPhysicsResult::InvalidArgument;
        }

        XJPhysicsResolvedJointDesc resolved;

        resolved.BodyA = bodyA.Id;
        resolved.BodyB = bodyB.Id;
        resolved.Settings = desc;

        XJPhysicsJointId id = 0;

        const auto result =
            XJPhysicsFactory::CreateJoint(
                *mImpl->World,
                resolved,
                id);

        if (result != XJPhysicsResult::Success)
            return result;

        mImpl->Joints.emplace(
            owner,
            Impl::JointRecord{
                id,
                desc.EntityA,
                desc.EntityB
            });

        return XJPhysicsResult::Success;
    }

    bool XJPhysicsManager::HasJoint(XJUUID owner) const
    {
        if (!IsInitialized())
            return false;

        auto it = mImpl->Joints.find(owner);

        if (it == mImpl->Joints.end())
            return false;

        return mImpl->IsAlive(it->second.EntityA) &&
               mImpl->IsAlive(it->second.EntityB);
    }

    bool XJPhysicsManager::DestroyJoint(XJUUID owner)
    {
        if (!IsInitialized())
            return false;

        auto it = mImpl->Joints.find(owner);

        if (it == mImpl->Joints.end())
            return false;

        if (!mImpl->World->DestroyJoint(it->second.Id))
            return false;

        mImpl->Joints.erase(it);

        return true;
    }

    //延迟销毁

    void XJPhysicsManager::RequestDestroy(XJUUID entity)
    {
        if (!IsInitialized() ||
            entity == XJUUID(0))
        {
            return;
        }

        mImpl->PendingDestroy.insert(entity);
    }

    void XJPhysicsManager::FlushPendingChanges()
    {
        if (!IsInitialized())
            return;

        if (mImpl->PendingDestroy.empty())
            return;

        // 删除已经失效的物理命令。
        std::erase_if(
            mImpl->PendingCommands,

            [this](const XJPhysicsCommand& command)
            {
                return mImpl->PendingDestroy.contains(
                    command.Entity);
            });

        for (const auto& entity : mImpl->PendingDestroy)
        {
            mImpl->DestroyObject(entity);
        }

        mImpl->PendingDestroy.clear();
    }

    void XJPhysicsManager::DestroyAll()
    {
        if (mImpl->IsReady())
        {
            // 1. Joint
            for (const auto& [entity, joint] : mImpl->Joints)
            {
                mImpl->World->DestroyJoint(joint.Id);
            }

            // 2. Character
            for (const auto& [entity, character] :
                 mImpl->Characters)
            {
                mImpl->World->DestroyCharacter(character);
            }

            // 3. Body
            for (const auto& [entity, body] : mImpl->Bodies)
            {
                mImpl->World->DestroyBody(body.Id);
            }
        }

        mImpl->Joints.clear();
        mImpl->Characters.clear();
        mImpl->Bodies.clear();
        mImpl->ReverseBodies.clear();
        mImpl->PendingDestroy.clear();
        mImpl->PendingCommands.clear();
    }

    //物理命令队列
    bool XJPhysicsManager::EnqueueCommand(const XJPhysicsCommand& command)
    {
        if (!IsInitialized() || !mImpl->IsAlive(command.Entity))
        {
            return false;
        }

        const auto finiteVector = [](const glm::dvec3& value)
            {
                return std::isfinite(value.x) &&
                       std::isfinite(value.y) &&
                       std::isfinite(value.z);
            };

        switch (command.Type)
        {
            case XJPhysicsCommandType::Teleport:
            {
                if (!finiteVector(command.Position))
                    return false;

                const double lengthSquared =
                    glm::dot(
                        command.Rotation,
                        command.Rotation);

                if (!std::isfinite(lengthSquared) ||
                    std::abs(lengthSquared - 1.0) > 1.0e-4)
                {
                    return false;
                }

                break;
            }

            case XJPhysicsCommandType::AddForce:
            case XJPhysicsCommandType::AddImpulse:
            case XJPhysicsCommandType::SetLinearVelocity:
            {
                if (!finiteVector(command.Vector))
                    return false;

                break;
            }

            default:
                return false;
        }

        mImpl->PendingCommands.push_back(command);
        return true;
    }
    //物理步进和查询
    XJPhysicsResult XJPhysicsManager::Step(double deltaTime)
    {
        if (!IsInitialized())
            return XJPhysicsResult::NotInitialized;

        if (!std::isfinite(deltaTime) || deltaTime <= 0.0)
        {
            return XJPhysicsResult::InvalidArgument;
        }

        FlushPendingChanges();
        mImpl->ExecuteCommands();

        const auto result = mImpl->World->Step(deltaTime);

        if (result == XJPhysicsResult::Success)
            ++mImpl->TotalSteps;

        return result;
    }

    XJPhysicsQueryService* XJPhysicsManager::GetQueryService() const
    {
        return mImpl->Query.get();
    }

    bool XJPhysicsManager::ResolveBodyEntity(uint32_t bodyIdValue, XJUUID& outEntity) const
    {
        outEntity = XJUUID(0);

        if (!IsInitialized())
            return false;

        auto it =  mImpl->ReverseBodies.find(bodyIdValue);

        if (it == mImpl->ReverseBodies.end())
            return false;

        if (!mImpl->IsAlive(it->second))
            return false;

        outEntity = it->second;
        return true;
    }

    void XJPhysicsManager::TakeRawContacts(
        std::vector<XJPhysicsRawContact>& outContacts)
    {
        outContacts.clear();

        if (IsInitialized())
        {
            mImpl->World->TakeRawContacts(
                outContacts);
        }
    }
    //调试绘制和统计
    void XJPhysicsManager::CollectDebugLines( const glm::dvec3& eye, XJPhysicsDebugFrame& frame)
    {
        frame.Lines.clear();
        frame.Dropped = 0;

        if (!IsInitialized())
            return;

        mImpl->World->CollectDebugLines(eye, frame);
    }

    XJPhysicsStatistics XJPhysicsManager::GetStatistics() const
    {
        XJPhysicsStatistics stats;

        if (!IsInitialized())
            return stats;

        stats.BodyCount =
            static_cast<uint32_t>(mImpl->Bodies.size());

        stats.Characters =
            static_cast<uint32_t>(mImpl->Characters.size());

        stats.ActiveBodies =
            mImpl->World->GetActiveBodyCount();

        stats.TotalSteps =
            mImpl->TotalSteps;

        stats.PendingTeleports =
            static_cast<uint32_t>(
                std::count_if(
                    mImpl->PendingCommands.begin(),
                    mImpl->PendingCommands.end(),

                    [](const XJPhysicsCommand& command)
                    {
                        return command.Type ==
                            XJPhysicsCommandType::Teleport;
                    }));

        return stats;
    }
}