#include "Physics/XJPhysicsWorld.h"

#include "Physics/XJJoltConversions.h"
#include "Physics/XJJoltRuntime.h"
#include "Physics/XJJoltShapeFactory.h"
#include "Physics/XJPhysicsTypes.h"

#include <Jolt/Jolt.h>
#include <Jolt/Renderer/DebugRendererSimple.h>
#include <Jolt/Core/Reference.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayer.h>
#include <Jolt/Physics/Collision/ObjectLayer.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/NarrowPhaseQuery.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Physics/Constraints/FixedConstraint.h>
#include <Jolt/Physics/Constraints/HingeConstraint.h>
#include <Jolt/Physics/Constraints/PointConstraint.h>
#include <Jolt/Physics/Constraints/DistanceConstraint.h>
#include <Jolt/Physics/Body/BodyLockMulti.h>

#include <spdlog/spdlog.h>

#include <cmath>
#include <memory>
#include <algorithm>
#include <cmath>

namespace XJ
{
    namespace
    {

        enum class XJContactOp : uint8_t
        {
            Added,
            Persisted,
            Removed
        };

        // 工作线程只写这个结构，绝不触碰 ECS。
        //
        // 为什么必须带两个 SubShapeID：
        // 复合碰撞体（Compound）的每个子形状独立产生接触，
        // 只记录 Body 对会让"一个子形状分离"被误判成整体 Exit。
        struct XJRawContact
        {
            XJContactOp Op = XJContactOp::Added;

            uint32_t BodyA = 0;
            uint32_t BodyB = 0;
            uint32_t SubA = 0;
            uint32_t SubB = 0;

            glm::dvec3 Point{ 0.0 };
            glm::dvec3 Normal{ 0.0 };
            bool Sensor = false;
        };


        // 摩擦/弹性的四种合成规则。
        // 签名来自 ContactConstraintManager::CombineFunction。

        float CombineFrictionGeometricMean(const JPH::Body& body1, const JPH::SubShapeID&,
            const JPH::Body& body2, const JPH::SubShapeID&)
        {
            return std::sqrt(body1.GetFriction() * body2.GetFriction());
        }

        float CombineFrictionArithmeticMean(const JPH::Body& body1, const JPH::SubShapeID&,
            const JPH::Body& body2, const JPH::SubShapeID&)
        {
            return 0.5f * (body1.GetFriction() + body2.GetFriction());
        }

        float CombineFrictionMinimum(const JPH::Body& body1, const JPH::SubShapeID&,
            const JPH::Body& body2, const JPH::SubShapeID&)
        {
            return std::min(body1.GetFriction(), body2.GetFriction());
        }

        float CombineFrictionMaximum(const JPH::Body& body1, const JPH::SubShapeID&,
            const JPH::Body& body2, const JPH::SubShapeID&)
        {
            return std::max(body1.GetFriction(), body2.GetFriction());
        }

        float CombineRestitutionGeometricMean(const JPH::Body& body1, const JPH::SubShapeID&,
            const JPH::Body& body2, const JPH::SubShapeID&)
        {
            return std::sqrt(body1.GetRestitution() * body2.GetRestitution());
        }

        float CombineRestitutionArithmeticMean(const JPH::Body& body1, const JPH::SubShapeID&,
            const JPH::Body& body2, const JPH::SubShapeID&)
        {
            return 0.5f * (body1.GetRestitution() + body2.GetRestitution());
        }

        float CombineRestitutionMinimum(const JPH::Body& body1, const JPH::SubShapeID&,
            const JPH::Body& body2, const JPH::SubShapeID&)
        {
            return std::min(body1.GetRestitution(), body2.GetRestitution());
        }

        float CombineRestitutionMaximum(const JPH::Body& body1, const JPH::SubShapeID&,
            const JPH::Body& body2, const JPH::SubShapeID&)
        {
            return std::max(body1.GetRestitution(), body2.GetRestitution());
        }

        // Jolt 的 ContactListener 实现。
        // 约束：OnContactXxx 在物理工作线程执行，
        //       这里只允许"加锁 + 写队列"，任何 ECS 访问都会数据竞争。
        class XJContactCollector final : public JPH::ContactListener
        {
            public:
                void Clear()
                {
                    std::lock_guard<std::mutex> lock(mMutex);
                    mQueue.clear();
                }

                // 主线程调用：把队列整体换出来，锁只持有很短时间。
                void SwapOut(std::vector<XJRawContact>& outQueue)
                {
                    std::lock_guard<std::mutex> lock(mMutex);
                    outQueue.swap(mQueue);
                }

                void OnContactAdded(const JPH::Body& inBody1, const JPH::Body& inBody2,
                    const JPH::ContactManifold& inManifold,
                    JPH::ContactSettings& ioSettings) override
                {
                    PushManifold(XJContactOp::Added, inBody1, inBody2, inManifold, ioSettings);
                }

                void OnContactPersisted(const JPH::Body& inBody1, const JPH::Body& inBody2,
                    const JPH::ContactManifold& inManifold,
                    JPH::ContactSettings& ioSettings) override
                {
                    PushManifold(XJContactOp::Persisted, inBody1, inBody2, inManifold, ioSettings);
                }

                void OnContactRemoved(const JPH::SubShapeIDPair& inSubShapePair) override
                {
                    XJRawContact record;
                    record.Op = XJContactOp::Removed;
                    record.BodyA = inSubShapePair.GetBody1ID().GetIndexAndSequenceNumber();
                    record.BodyB = inSubShapePair.GetBody2ID().GetIndexAndSequenceNumber();
                    record.SubA = inSubShapePair.GetSubShapeID1().GetValue();
                    record.SubB = inSubShapePair.GetSubShapeID2().GetValue();

                    std::lock_guard<std::mutex> lock(mMutex);
                    mQueue.push_back(record);
                }

            private:
                void PushManifold(XJContactOp op, const JPH::Body& inBody1,
                    const JPH::Body& inBody2, const JPH::ContactManifold& inManifold,
                    const JPH::ContactSettings& ioSettings)
                {
                    if (inManifold.mRelativeContactPointsOn1.empty())
                        return;

                    XJRawContact record;
                    record.Op = op;
                    record.BodyA = inBody1.GetID().GetIndexAndSequenceNumber();
                    record.BodyB = inBody2.GetID().GetIndexAndSequenceNumber();
                    record.SubA = inManifold.mSubShapeID1.GetValue();
                    record.SubB = inManifold.mSubShapeID2.GetValue();

                    // 取第一个接触点即可：事件的语义是"两个实体是否在接触"，
                    // 不需要派发每一条流形点。
                    const JPH::RVec3 point =
                        inManifold.GetWorldSpaceContactPointOn1(0);
                    record.Point = ToGlmDVec3(point);
                    record.Normal = ToGlmDVec3(inManifold.mWorldSpaceNormal);

                    record.Sensor = ioSettings.mIsSensor ||
                        inBody1.IsSensor() || inBody2.IsSensor();

                    std::lock_guard<std::mutex> lock(mMutex);
                    mQueue.push_back(record);
                }

                std::mutex mMutex;
                std::vector<XJRawContact> mQueue;
        };
        // 阶段 1 只用两个对象层：静止和可动。
        // 阶段 5 做碰撞矩阵时，这一整段会被 XJPhysicsLayerConfig 替换。
        namespace ObjectLayers//对象层 (ObjectLayer)//它定义了“谁”和“谁”在逻辑上应该发生碰撞。
        {
            constexpr JPH::ObjectLayer NonMoving = 0;
            constexpr JPH::ObjectLayer Moving = 1;
            constexpr JPH::uint Count = 2;
        }

        namespace BroadPhaseLayerIds//宽阶段层 (BroadPhaseLayer)  物理引擎内部用于空间加速的粗粒度分类 比如BVH快速检索
        {
            constexpr JPH::BroadPhaseLayer NonMoving(0);
            constexpr JPH::BroadPhaseLayer Moving(1);
            constexpr JPH::uint Count = 2;
        }

        // 对象层 -> BroadPhase 层
        class XJBroadPhaseLayerInterface final : public JPH::BroadPhaseLayerInterface
        {
            public:
                XJBroadPhaseLayerInterface()//建立映射表
                //项目中所有 NonMoving（静态）类型的对象层，都归入 NonMoving 宽阶段层；所有 Moving（动态）类型的对象层，都归入 Moving 宽阶段层
                {
                    mObjectToBroadPhase[ObjectLayers::NonMoving] = BroadPhaseLayerIds::NonMoving;
                    mObjectToBroadPhase[ObjectLayers::Moving] = BroadPhaseLayerIds::Moving;
                }

                JPH::uint GetNumBroadPhaseLayers() const override//告知总数  多少宽阶段层
                {
                    return BroadPhaseLayerIds::Count;
                }

                JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer inLayer) const override//执行查询
                {
                    return mObjectToBroadPhase[inLayer & 1u];
                }

#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
                const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer inLayer) const override
                {
                    switch (inLayer.GetValue())
                    {
                        case 0:  return "NonMoving";
                        case 1:  return "Moving";
                        default: return "Invalid";
                    }
                }
#endif

            private:
                JPH::BroadPhaseLayer mObjectToBroadPhase[ObjectLayers::Count];
        };

        // BroadPhase 层的粗过滤
        class XJObjectVsBroadPhaseLayerFilter final : public JPH::ObjectVsBroadPhaseLayerFilter
        {
            public:
                bool ShouldCollide(JPH::ObjectLayer inLayer1, JPH::BroadPhaseLayer inLayer2) const override
                {
                    switch (inLayer1 & 1u)
                    {
                        case ObjectLayers::NonMoving:
                            // 静止物体之间不检测（地面之间不需要碰撞）
                            return inLayer2 == BroadPhaseLayerIds::Moving;

                        case ObjectLayers::Moving:
                            return true;

                        default:
                            return false;
                    }
                }
        };

        // 对象层两两过滤
        class XJObjectLayerPairFilter final : public JPH::ObjectLayerPairFilter
        {
            public:
                XJPhysicsLayers Layers;
                bool ShouldCollide(JPH::ObjectLayer inLayer1, JPH::ObjectLayer inLayer2) const override
                {
                    return ((inLayer1 | inLayer2) & 1u) && Layers.Allows(inLayer1 >> 1, inLayer2 >> 1);
                }
        };

        JPH::ObjectLayer ToObjectLayer(XJMotionType motionType, unsigned id = 32)
        {
            const unsigned moving = motionType != XJMotionType::Static;
            return JPH::ObjectLayer(((id < 32 ? id : moving) << 1) | moving);
        }

        JPH::EMotionType ToJoltMotionType(XJMotionType motionType)//返回状态
        {
            switch (motionType)
            {
                case XJMotionType::Static:    return JPH::EMotionType::Static;
                case XJMotionType::Kinematic: return JPH::EMotionType::Kinematic;
                case XJMotionType::Dynamic:   return JPH::EMotionType::Dynamic;
                default:                      return JPH::EMotionType::Static;
            }
        }

        // 六个 bool 轴向锁 -> Jolt 位掩码。
        // EAllowedDOFs 的位定义见 Jolt/Physics/Body/AllowedDOFs.h：
        //   0b000001 TranslationX  0b001000 RotationX
        //   0b000010 TranslationY  0b010000 RotationY
        //   0b000100 TranslationZ  0b100000 RotationZ
        // 全锁（mask == 0）是非法值，Jolt 会崩，调用方必须先拒绝。
        JPH::EAllowedDOFs ToAllowedDOFs(const XJPhysicsBodyDesc& desc)
        {
            JPH::uint8 mask = 0b111111;
            if (desc.LockLinearX)  mask &= ~JPH::uint8(0b000001);
            if (desc.LockLinearY)  mask &= ~JPH::uint8(0b000010);
            if (desc.LockLinearZ)  mask &= ~JPH::uint8(0b000100);
            if (desc.LockAngularX) mask &= ~JPH::uint8(0b001000);
            if (desc.LockAngularY) mask &= ~JPH::uint8(0b010000);
            if (desc.LockAngularZ) mask &= ~JPH::uint8(0b100000);
            return JPH::EAllowedDOFs(mask);
        }

        bool AreAllAxesLocked(const XJPhysicsBodyDesc& desc)
        {
            return desc.LockLinearX && desc.LockLinearY && desc.LockLinearZ &&
                desc.LockAngularX && desc.LockAngularY && desc.LockAngularZ;
        }

        // 把引擎的位掩码翻译成 Jolt 的对象层过滤。
        // 第 n 位 <-> ObjectLayer n，和 XJPhysicsLayer 的约定一致。
        class WireCollector final : public JPH::DebugRendererSimple {
        public:
            XJPhysicsDebugFrame* Output = nullptr;
            void DrawLine(JPH::RVec3Arg a, JPH::RVec3Arg b, JPH::ColorArg c) override {
                if (Output->Lines.size() >= XJPhysicsDebugFrame::MaxLines) { ++Output->Dropped; return; }
                Output->Lines.push_back({{a.GetX(),a.GetY(),a.GetZ()}, {b.GetX(),b.GetY(),b.GetZ()}, {c.r,c.g,c.b,c.a}});
            }
            void DrawText3D(JPH::RVec3Arg,const JPH::string_view&,JPH::ColorArg,float) override {}
        };
        class XJLayerMaskObjectLayerFilter final : public JPH::ObjectLayerFilter
        {
            public: 
                explicit XJLayerMaskObjectLayerFilter(uint32_t mask) : mMask(mask){}

                bool ShouldCollide(JPH::ObjectLayer inLayer) const override
                {
                    if((inLayer >> 1) >= 32)
                        return false;
                    // 位掩码判断必须用按位与：第 n 位对应 ObjectLayer n。
                    return (mMask & (uint32_t{1} << (inLayer >> 1))) != 0;
                }

            private:    
                uint32_t mMask;
        };
        // 命中点的表面法线需要锁住 Body 才能查询。
        // 查询失败时退回 -direction，保证调用方拿到一个合理的单位向量。
        glm::dvec3 ResolveRaycastNormal(const JPH::PhysicsSystem& system, const JPH::BodyID& bodyId, const JPH::SubShapeID& subShapeId,
            JPH::RVec3Arg point, const glm::dvec3& fallbackDirection)
        {
            JPH::BodyLockRead lock(system.GetBodyLockInterface(), bodyId);
            if (!lock.Succeeded())
                return -glm::normalize(fallbackDirection);

            const JPH::Vec3 normal = lock.GetBody().GetWorldSpaceSurfaceNormal(subShapeId, point);
            return ToGlmDVec3(normal);
        }

    }

    class XJPhysicsWorld::Impl
    {
        public:
            XJPhysicsResult Initialize(const XJPhysicsWorldConfig& config);
            void Shutdown();

            XJPhysicsResult CreateBody(const JPH::Shape* shape,
                const glm::dvec3& position, const glm::dquat& rotation,
                XJMotionType motionType, double mass, XJPhysicsBodyId& outBodyId);

            bool IsReady() const { return Initialized && System != nullptr; }
            //状态与配置字段
            XJPhysicsWorldConfig Config;//物理世界的初始化参数（重力、最大刚体数、子步数、线程数等）
            bool Initialized = false;//物理系统是否初始化成功
            bool RuntimeAcquired = false;//是否已通过 XJJoltRuntime::Acquire() 持有全局 Jolt 设施
            uint32_t BodyCount = 0;//当前创建的刚体数量，供统计/上限检查用

            // 声明顺序很重要：析构是反向的。
            // 过滤器必须比 PhysicsSystem 活得久，因为 Init 保存的是引用。
            //三个碰撞过滤器
            XJBroadPhaseLayerInterface BroadPhaseLayerInterface;//对象层 → 宽阶段层
            XJObjectVsBroadPhaseLayerFilter ObjectVsBroadPhaseLayerFilter;//对象层能否与某个宽阶段层碰撞
            XJObjectLayerPairFilter ObjectLayerPairFilter;//两个对象层之间是否碰撞
            std::shared_ptr<WireCollector> Wire;
            //Jolt 核心组件   作用和生命周期
            XJContactCollector ContactCollector;
            std::unique_ptr<JPH::PhysicsSystem> System;
            std::unique_ptr<JPH::TempAllocatorImpl> TempAllocator;
            std::unique_ptr<JPH::JobSystem> JobSystem;
            std::vector<XJRawContact> PendingRawContacts;
            XJPhysicsResult CreateBody(const XJPhysicsBodyDesc& desc, XJPhysicsBodyId& outBodyId);

            // 角色虚体。Jolt 不追踪它们，必须自己 Update。
            struct CharacterSlot
            {
                std::unique_ptr<JPH::CharacterVirtual> Character;
                float StepHeight;
                float SnapToGroundDistance;
            };

            std::unordered_map<XJCharacterId, CharacterSlot> Characters;
            XJCharacterId NextCharacterId = 1;

            // 关节。Jolt 要求 RemoveConstraint 后再 delete，
            // 所以这里持有所有权。
            struct JointSlot
            {
                //JPH::Ref<JPH::Constraint> Constraint;
                JPH::Ref<JPH::TwoBodyConstraint> Constraint;
                bool Enabled = true;
            };

            std::unordered_map<XJJointId, JointSlot> Joints;
            XJJointId NextJointId = 1;

    };
    XJPhysicsResult XJPhysicsWorld::Impl::CreateBody(const XJPhysicsBodyDesc& desc, XJPhysicsBodyId& outBodyId)
    {
        if (!IsReady())
            return XJPhysicsResult::NotInitialized;

        // ---- 参数校验（全部在喂给 Jolt 之前做完）----
        if (desc.Shapes.empty())
        {
            spdlog::error("CreateBody rejected empty shape list.");
            return XJPhysicsResult::InvalidArgument;
        }

        if (!std::isfinite(desc.Position.x) || !std::isfinite(desc.Position.y) ||
            !std::isfinite(desc.Position.z))
        {
            spdlog::error("CreateBody rejected non-finite position.");
            return XJPhysicsResult::InvalidArgument;
        }

        if (desc.MotionType == XJMotionType::Dynamic &&
            !(std::isfinite(desc.Mass) && desc.Mass > 0.0))
        {
            spdlog::error("CreateBody rejected non-positive dynamic mass: {}", desc.Mass);
            return XJPhysicsResult::InvalidArgument;
        }

        if (desc.MotionType != XJMotionType::Static && AreAllAxesLocked(desc))
        {
            // Jolt 的 EAllowedDOFs::None 会崩（AllowedDOFs.h 明确写了
            // "this is not valid and will crash. Use a static body instead."）
            spdlog::error(
                "CreateBody rejected body with all six axes locked. "
                "Use XJMotionType::Static instead.");
            return XJPhysicsResult::InvalidArgument;
        }

        // ---- 建形状（缩放在这里烘焙）----
        const JPH::ShapeRefC shape = XJJoltShapeFactory::BuildShape(desc);
        if (!shape)
            return XJPhysicsResult::ShapeCreationFailed;

        // ---- 组装 BodyCreationSettings ----
        JPH::BodyCreationSettings settings(shape.GetPtr(),
            ToJoltRVec3(desc.Position), ToJoltQuat(desc.Rotation),
            ToJoltMotionType(desc.MotionType), ToObjectLayer(desc.MotionType, desc.LayerId));

        settings.mFriction = desc.Friction;
        settings.mRestitution = desc.Restitution;
        settings.mLinearDamping = desc.LinearDamping;
        settings.mAngularDamping = desc.AngularDamping;
        settings.mGravityFactor = desc.GravityFactor;
        settings.mAllowSleeping = desc.AllowSleep;
        settings.mIsSensor = desc.IsSensor;
        settings.mMotionQuality = desc.ContinuousCollision
            ? JPH::EMotionQuality::LinearCast
            : JPH::EMotionQuality::Discrete;

        if (desc.MotionType != XJMotionType::Static)
            settings.mAllowedDOFs = ToAllowedDOFs(desc);

        if (desc.MotionType == XJMotionType::Dynamic)
        {
            settings.mOverrideMassProperties =
                JPH::EOverrideMassProperties::CalculateInertia;
            settings.mMassPropertiesOverride.mMass = float(desc.Mass);
        }

        JPH::BodyID bodyId = System->GetBodyInterface().CreateAndAddBody(
            settings, JPH::EActivation::Activate);

        if (bodyId.IsInvalid())
        {
            spdlog::error("CreateBody failed: Jolt returned an invalid body id.");
            return XJPhysicsResult::BodyCreationFailed;
        }

        outBodyId.Value = bodyId.GetIndexAndSequenceNumber();
        ++BodyCount;
        return XJPhysicsResult::Success;
    }

    XJPhysicsResult XJPhysicsWorld::Impl::Initialize(const XJPhysicsWorldConfig& config)
    {
        if(Initialized)//重入检查
            return XJPhysicsResult::AlreadyInitialized;

        if(config.MaxBodies == 0|| config.MaxBodyPairs == 0|| config.MaxContactConstraints == 0 || config.TempAllocatorSize == 0)//容量配置校验
        {
            spdlog::error("XJPhysicsWorld::Initialize rejected zero-sized capacity config.");
            return XJPhysicsResult::InvalidArgument;
        }

        if(!std::isfinite(config.Gravity.x) || !std::isfinite(config.Gravity.y)||!std::isfinite(config.Gravity.z))// 重力有限性校验
        {
            spdlog::error("XJPhysicsWorld::Initialize rejected non-finite gravity.");
            return XJPhysicsResult::InvalidArgument;
        }

        Config = config;//保存配置
        ObjectLayerPairFilter.Layers = config.Layers;

        if (!XJJoltRuntime::Acquire())//获取全局 Jolt 运行时
        {
            spdlog::error("XJPhysicsWorld::Initialize failed: Jolt runtime unavailable.");
            return XJPhysicsResult::RuntimeUnavailable;
        }

        RuntimeAcquired = true;

        TempAllocator = std::make_unique<JPH::TempAllocatorImpl>(Config.TempAllocatorSize);//构造临时分配器

        if (Config.WorkerThreadCount == 0)//按线程数选择作业系统
        {
            JobSystem = std::make_unique<JPH::JobSystemSingleThreaded>(
                static_cast<JPH::uint>(JPH::cMaxPhysicsJobs));
        }
        else
        {
            JobSystem = std::make_unique<JPH::JobSystemThreadPool>(
                static_cast<JPH::uint>(JPH::cMaxPhysicsJobs),
                static_cast<JPH::uint>(JPH::cMaxPhysicsBarriers),
                static_cast<int>(Config.WorkerThreadCount));
        }

        System = std::make_unique<JPH::PhysicsSystem>();//构造物理系统

        // inNumBodyMutexes = 0 表示自动选择，见 PhysicsSystem.h:53。
        System->Init(Config.MaxBodies, 0, Config.MaxBodyPairs,
            Config.MaxContactConstraints, BroadPhaseLayerInterface,
            ObjectVsBroadPhaseLayerFilter, ObjectLayerPairFilter);

        System->SetContactListener(&ContactCollector);
        System->SetGravity(ToJoltVec3(Config.Gravity));

        // 材质合并规则。
        // Jolt 默认的弹性是 max()，但很多项目期望"低弹性物体压住高弹性"，
        // 这里暴露成配置项，默认保持 Jolt 行为（几何平均 / 最大）。
        using XJPhysicsMaterialCombine = XJPhysicsWorldConfig::XJPhysicsMaterialCombine;
        switch (Config.MaterialCombine)
        {
            case XJPhysicsMaterialCombine::GeometricMean:
                System->SetCombineFriction(&CombineFrictionGeometricMean);
                System->SetCombineRestitution(&CombineRestitutionGeometricMean);
                break;

            case XJPhysicsMaterialCombine::ArithmeticMean:
                System->SetCombineFriction(&CombineFrictionArithmeticMean);
                System->SetCombineRestitution(&CombineRestitutionArithmeticMean);
                break;

            case XJPhysicsMaterialCombine::Minimum:
                System->SetCombineFriction(&CombineFrictionMinimum);
                System->SetCombineRestitution(&CombineRestitutionMinimum);
                break;

            case XJPhysicsMaterialCombine::Maximum:
                System->SetCombineFriction(&CombineFrictionMaximum);
                System->SetCombineRestitution(&CombineRestitutionMaximum);
                break;
        }

        Initialized = true;
        spdlog::info("XJPhysicsWorld initialized: maxBodies={}, workerThreads={}",
            Config.MaxBodies, Config.WorkerThreadCount);

        return XJPhysicsResult::Success;
    }

    void XJPhysicsWorld::Impl::Shutdown()
    {
        // 幂等：显式 Shutdown 之后再析构会走到这里，必须安全返回。
        // 否则第二次调用时 System 已是 nullptr，
        // 下面的 SetContactListener 会解引用空指针。
        if (!System && !TempAllocator && !JobSystem && !RuntimeAcquired)
            return;

        // 先解绑，避免 World 销毁过程中回调进入已释放的对象。
        if (System)
        {
            System->SetContactListener(nullptr);
            ContactCollector.Clear();
        }

        Characters.clear();
        // 关节必须先于 PhysicsSystem 释放。
        Joints.clear();
        // 顺序：先销毁引擎侧拥有的 Jolt 对象，再释放全局运行时。
        System.reset();
        Wire.reset();
        TempAllocator.reset();
        JobSystem.reset();

        PendingRawContacts.clear();
        BodyCount = 0;
        Initialized = false;

        if (RuntimeAcquired)
        {
            XJJoltRuntime::Release();
            RuntimeAcquired = false;
        }
    }

    XJPhysicsResult XJPhysicsWorld::Impl::CreateBody(const JPH::Shape* shape,
        const glm::dvec3& position, const glm::dquat& rotation,
        XJMotionType motionType, double mass, XJPhysicsBodyId& outBodyId)//创建"刚体"  形状 位置 选择 状态 时有效  输出刚体
    {
        if (!IsReady())
            return XJPhysicsResult::NotInitialized;

        if (shape == nullptr)
            return XJPhysicsResult::ShapeCreationFailed;

        if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z))
        {
            spdlog::error("CreateBody rejected non-finite position.");
            return XJPhysicsResult::InvalidArgument;
        }

        if (motionType == XJMotionType::Dynamic && !(std::isfinite(mass) && mass > 0.0))
        {
            spdlog::error("CreateBody rejected non-positive dynamic mass: {}", mass);
            return XJPhysicsResult::InvalidArgument;
        }

        JPH::BodyCreationSettings settings(shape, ToJoltRVec3(position),
            ToJoltQuat(rotation), ToJoltMotionType(motionType),
            ToObjectLayer(motionType));// 构造 BodyCreationSettings

        if (motionType == XJMotionType::Dynamic)
        {
            // CalculateInertia = 用给定质量 + 按形状密度算出的惯性张量
            settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
            settings.mMassPropertiesOverride.mMass = float(mass);
        }

        JPH::BodyID bodyId = System->GetBodyInterface().CreateAndAddBody(
            settings, JPH::EActivation::Activate);

        if (bodyId.IsInvalid())
        {
            spdlog::error("CreateBody failed: Jolt returned an invalid body id.");
            return XJPhysicsResult::BodyCreationFailed;
        }

        outBodyId.Value = bodyId.GetIndexAndSequenceNumber();
        ++BodyCount;
        return XJPhysicsResult::Success;
    }

    XJPhysicsWorld::XJPhysicsWorld()
        : mImpl(std::make_unique<Impl>())
    {
    }

    XJPhysicsWorld::~XJPhysicsWorld()
    {
        if (mImpl)
            mImpl->Shutdown();
    }

    XJPhysicsWorld::XJPhysicsWorld(XJPhysicsWorld&&) noexcept = default;
    XJPhysicsWorld& XJPhysicsWorld::operator=(XJPhysicsWorld&&) noexcept = default;

    XJPhysicsResult XJPhysicsWorld::Initialize(const XJPhysicsWorldConfig& config)
    {
        return mImpl ? mImpl->Initialize(config) : XJPhysicsResult::RuntimeUnavailable;
    }

    uint32_t XJPhysicsWorld::GetActiveBodyCount() const {
        return mImpl && mImpl->IsReady() ? mImpl->System->GetNumActiveBodies(JPH::EBodyType::RigidBody) : 0;
    }

    void XJPhysicsWorld::CollectDebugLines(const glm::dvec3& eye, XJPhysicsDebugFrame& frame) {
        frame.Lines.clear(); frame.Dropped = 0;
        if (!mImpl || !mImpl->IsReady()) return;
        // Main thread only; Jolt permits one debug renderer per process.
        static std::weak_ptr<WireCollector> shared;
        if (!mImpl->Wire) mImpl->Wire = shared.lock();
        if (!mImpl->Wire) {
            mImpl->Wire = std::make_shared<WireCollector>(); shared = mImpl->Wire;
        }
        auto& wire = *mImpl->Wire;
        wire.Output = &frame;
        wire.SetCameraPos(ToJoltRVec3(eye));
        JPH::BodyManager::DrawSettings settings;
        settings.mDrawShape = settings.mDrawShapeWireframe = true;
        mImpl->System->DrawBodies(settings, &wire);
        for (const auto& [id, slot] : mImpl->Characters) {
            const auto& c = *slot.Character;
            c.GetShape()->Draw(&wire,c.GetCenterOfMassTransform(),JPH::Vec3::sReplicate(1),JPH::Color::sGreen,false,true);
        }
        wire.NextFrame(); wire.Output = nullptr;
    }

    void XJPhysicsWorld::Shutdown()
    {
        if (mImpl)
            mImpl->Shutdown();
    }

    bool XJPhysicsWorld::IsInitialized() const
    {
        return mImpl && mImpl->IsReady();
    }

    ///
    ///创造的碰撞物体
    ///
    XJPhysicsResult XJPhysicsWorld::CreateStaticPlane(const glm::dvec3& normal,
        const glm::dvec3& pointOnPlane, XJPhysicsBodyId& outBodyId)
    {
        if (!mImpl || !mImpl->IsReady())
            return XJPhysicsResult::NotInitialized;
        //// 1.调用方先自己创建 box 形状
        const JPH::ShapeRefC shape = XJJoltShapeFactory::CreatePlane(normal, pointOnPlane);
        if (!shape)
            return XJPhysicsResult::ShapeCreationFailed;

        // 平面形状的平面方程在局部空间，所以刚体放在原点。  // 2.再交给 CreateBody 建刚体
        return mImpl->CreateBody(shape.GetPtr(), glm::dvec3(0.0), glm::dquat(1.0, 0.0, 0.0, 0.0),
            XJMotionType::Static, 0.0, outBodyId);
    }

    XJPhysicsResult XJPhysicsWorld::CreateStaticBox(const glm::dvec3& halfExtent,
        const glm::dvec3& position, const glm::dquat& rotation, XJPhysicsBodyId& outBodyId)
    {
        XJPhysicsBodyDesc desc;

        desc.MotionType = XJMotionType::Static;
        desc.Position = position;
        desc.Rotation = rotation;

        XJPhysicsShapeDesc shape;
        shape.Type = XJColliderShapeType::Box;
        shape.HalfExtent = halfExtent;

        desc.Shapes.push_back(std::move(shape));

        return CreateBody(desc, outBodyId);
    }

    XJPhysicsResult XJPhysicsWorld::CreateDynamicBox(const glm::dvec3& halfExtent,
        const glm::dvec3& position, const glm::dquat& rotation, double mass,
        XJPhysicsBodyId& outBodyId)
    {
        XJPhysicsBodyDesc desc;

        desc.MotionType = XJMotionType::Dynamic;
        desc.Position = position;
        desc.Rotation = rotation;
        desc.Mass = mass;

        XJPhysicsShapeDesc shape;
        shape.Type = XJColliderShapeType::Box;
        shape.HalfExtent = halfExtent;

        desc.Shapes.push_back(std::move(shape));

        return CreateBody(desc, outBodyId);
    }

    XJPhysicsResult XJPhysicsWorld::CreateDynamicSphere(double radius,
        const glm::dvec3& position, const glm::dquat& rotation, double mass,
        XJPhysicsBodyId& outBodyId)
    {
        XJPhysicsBodyDesc desc;

        desc.MotionType = XJMotionType::Dynamic;
        desc.Position = position;
        desc.Rotation = rotation;
        desc.Mass = mass;

        XJPhysicsShapeDesc shape;
        shape.Type = XJColliderShapeType::Sphere;
        shape.Radius = radius;

        desc.Shapes.push_back(std::move(shape));

        return CreateBody(desc, outBodyId);
    }


    bool XJPhysicsWorld::DestroyBody(XJPhysicsBodyId bodyId)//
    {
        if (!mImpl || !mImpl->IsReady() || !bodyId.IsValid())
            return false;

        const JPH::BodyID joltId(bodyId.Value);//从打包值还原 Jolt ID
        if (joltId.IsInvalid())
            return false;

        JPH::BodyInterface& bodies = mImpl->System->GetBodyInterface();//检查刚体是否真的在物理世界里
        if (!bodies.IsAdded(joltId))
            return false;

        // 必须先 RemoveBody 再 DestroyBody，顺序反了会断言。
        bodies.RemoveBody(joltId);//刚体从物理世界（PhysicsSystem）的活动列表中移除——它会从宽阶段空间树、激活列表、接触约束里摘除，不再参与模拟和碰撞检测。但刚体对象本身仍存在。
        bodies.DestroyBody(joltId);//释放刚体对象本身（归还到内部对象池），ID 变为无效。

        if (mImpl->BodyCount > 0)
            --mImpl->BodyCount;

        return true;
    }


    XJPhysicsResult XJPhysicsWorld::Step(double deltaTime)//推进物理模拟
    {
        if (!mImpl || !mImpl->IsReady())
            return XJPhysicsResult::NotInitialized;

        if (!(std::isfinite(deltaTime) && deltaTime > 0.0))//合法性校验  
        {
            spdlog::error("XJPhysicsWorld::Step rejected invalid delta time: {}", deltaTime);
            return XJPhysicsResult::InvalidArgument;
        }

        const JPH::EPhysicsUpdateError error = mImpl->System->Update(
            float(deltaTime), 1, mImpl->TempAllocator.get(), mImpl->JobSystem.get());//步进时长  碰撞检测子步数  每帧临时内存池  多线程作业后端

        // 把工作线程收集到的原始接触换到主线程缓冲区。
        mImpl->ContactCollector.SwapOut(mImpl->PendingRawContacts);
        // 缓存不够不是致命错误，加大 MaxBodyPairs / MaxContactConstraints 即可。
        // 这里只提示，不中断模拟。
        if (error != JPH::EPhysicsUpdateError::None)//容量警告，不中断
        {
            spdlog::warn("Jolt update reported capacity issue, flags={}",
                static_cast<uint32_t>(error));
        }

        return XJPhysicsResult::Success;
    }

    bool XJPhysicsWorld::CastRayRaw(const glm::dvec3& origin, const glm::dvec3& direction, double maxDistance, uint32_t LayerMask,
        XJPhysicsRawHit& outHit)const
    {
        if(!mImpl || !mImpl->IsReady())
            return false;

        // RRayCast 的 direction 是"起点 + 方向向量"，长度即射线长度。
        const glm::dvec3 scaledDirection = direction * maxDistance;
        const JPH::RRayCast ray(ToJoltRVec3(origin), ToJoltVec3(scaledDirection));

        JPH::RayCastSettings settings;// 默认：命中最接近的表面，不返回背面
        JPH::ClosestHitCollisionCollector<JPH::CastRayCollector> collector;

        const XJLayerMaskObjectLayerFilter objectFilter(LayerMask);
        mImpl->System->GetNarrowPhaseQuery().CastRay(ray, settings, collector, {}, objectFilter);

        if(!collector.HadHit())
            return false;

        const JPH::RayCastResult& result = collector.mHit;
        const JPH::RVec3 point = ray.GetPointOnRay(result.mFraction);

        outHit.BodyIdValue = result.mBodyID.GetIndexAndSequenceNumber();
        outHit.Point = ToGlmDVec3(point);
        // 注意：距离是 fraction * 射线总长度，不是 fraction 本身。
        outHit.Distance = double(result.mFraction) * maxDistance;
        outHit.Normal = ResolveRaycastNormal(*mImpl->System, result.mBodyID, result.mSubShapeID2, point, direction);

        return true;
    }

    bool XJPhysicsWorld::CastSphereRaw(const glm::dvec3& center, double radius,
        const glm::dvec3& direction, double maxDistance, uint32_t layerMask,
        XJPhysicsRawHit& outHit) const
    {
        if(!mImpl || !mImpl->IsReady())
            return false;

        JPH::SphereShape tempShape{ float(radius) };

        // 球心在 center，沿 direction 扫掠 maxDistance。
        const JPH::RShapeCast shapeCast = JPH::RShapeCast::sFromWorldTransform(
            &tempShape,
            JPH::Vec3::sReplicate(1.0f),
            JPH::RMat44::sTranslation(ToJoltRVec3(center)),
            ToJoltVec3(direction * maxDistance));

        JPH::ShapeCastSettings settings;
        JPH::ClosestHitCollisionCollector<JPH::CastShapeCollector> collector;

        const XJLayerMaskObjectLayerFilter objectFilter(layerMask);
        mImpl->System->GetNarrowPhaseQuery().CastShape(shapeCast, settings, ToJoltRVec3(center), collector, {}, objectFilter);

        if(!collector.HadHit())
            return false;

        const JPH::ShapeCastResult& result = collector.mHit;

        outHit.BodyIdValue = result.mBodyID2.GetIndexAndSequenceNumber();
        outHit.Distance = double(result.mFraction) * maxDistance;

        // Jolt reports the target surface point relative to the supplied base offset.
        const glm::dvec3 contactAxis = ToGlmDVec3(
            result.mPenetrationAxis.NormalizedOr(JPH::Vec3::sZero()));
        outHit.Point = center + glm::dvec3(ToGlmVec3(result.mContactPointOn2));

        // 球扫掠的接触法线：Jolt 约定用 -penetrationAxis 归一化。
        outHit.Normal = -contactAxis;
        return true;
    }

    void XJPhysicsWorld::OverlapSphereRaw(const glm::dvec3& center, double radius,
        uint32_t layerMask, std::vector<uint32_t>& outBodyIds) const
    {
        outBodyIds.clear();
        if (!mImpl || !mImpl->IsReady())
            return;

        JPH::SphereShape tempShape{ float(radius) };
        JPH::CollideShapeSettings settings;   // mMaxSeparationDistance = 0 表示只收重叠
        JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;

        const XJLayerMaskObjectLayerFilter objectFilter(layerMask);
        mImpl->System->GetNarrowPhaseQuery().CollideShape(
            &tempShape,
            JPH::Vec3::sReplicate(1.0f),
            JPH::RMat44::sTranslation(ToJoltRVec3(center)),
            settings,
            ToJoltRVec3(center),
            collector,
            {},
            objectFilter);

        outBodyIds.reserve(collector.mHits.size());
        for (const JPH::CollideShapeResult& hit : collector.mHits)
            outBodyIds.push_back(hit.mBodyID2.GetIndexAndSequenceNumber());
    }
    

    bool XJPhysicsWorld::GetBodyPose(XJPhysicsBodyId bodyId,
        glm::dvec3& outPosition, glm::dquat& outRotation) const//读取刚体位姿
    {
        if (!mImpl || !mImpl->IsReady() || !bodyId.IsValid())
            return false;
        //// ② 还原 Jolt ID
        const JPH::BodyID joltId(bodyId.Value);
        const JPH::BodyInterface& bodies = mImpl->System->GetBodyInterface();
        if (!bodies.IsAdded(joltId))// ③ 确认刚体还在世界里
            return false;

        JPH::RVec3 position;
        JPH::Quat rotation;
        bodies.GetPositionAndRotation(joltId, position, rotation);

        outPosition = ToGlmDVec3(position);
        outRotation = ToGlmDQuat(rotation);
        return true;
    }

    bool XJPhysicsWorld::GetLinearVelocity(XJPhysicsBodyId bodyId,
        glm::dvec3& outVelocity) const//读取线速度
    {
        if (!mImpl || !mImpl->IsReady() || !bodyId.IsValid())
            return false;

        const JPH::BodyID joltId(bodyId.Value);
        const JPH::BodyInterface& bodies = mImpl->System->GetBodyInterface();
        if (!bodies.IsAdded(joltId))
            return false;

        outVelocity = ToGlmDVec3(bodies.GetLinearVelocity(joltId));
        return true;
    }

    bool XJPhysicsWorld::GetBodyMotionState(XJPhysicsBodyId bodyId, XJPhysicsBodyMotionState& outState) const
    {
        if (!mImpl || !mImpl->IsReady() || !bodyId.IsValid())
            return false;

        const JPH::BodyID id(bodyId.Value);
        const auto& bodies = mImpl->System->GetBodyInterface();
        if (!bodies.IsAdded(id))
            return false;

        JPH::Vec3 linear;
        JPH::Vec3 angular;

        bodies.GetLinearAndAngularVelocity(id, linear, angular);

        outState.LinearVelocity = ToGlmDVec3(linear);
        outState.AngularVelocity = ToGlmDVec3(angular);
        outState.Active = bodies.IsActive(id);

        return true;
    }

    bool XJPhysicsWorld::SetBodyMotionState(XJPhysicsBodyId bodyId, const XJPhysicsBodyMotionState& state)
    {
        if (!mImpl || !mImpl->IsReady() || !bodyId.IsValid())
        {
            return false;
        }

        const auto finite =  [](const glm::dvec3& v)
        {
            return std::isfinite(v.x) &&
                   std::isfinite(v.y) &&
                   std::isfinite(v.z);
        };

        if (!finite(state.LinearVelocity) || !finite(state.AngularVelocity))
        {
            return false;
        }

        const JPH::BodyID id(bodyId.Value);

        auto& bodies =
            mImpl->System->GetBodyInterface();

        if (!bodies.IsAdded(id))
            return false;

        if (bodies.GetMotionType(id) != JPH::EMotionType::Dynamic)
        {
            return false;
        }

        bodies.SetLinearAndAngularVelocity(
            id,
            ToJoltVec3(state.LinearVelocity),
            ToJoltVec3(state.AngularVelocity));

        if (state.Active)
            bodies.ActivateBody(id);
        else
            bodies.DeactivateBody(id);

        return true;
    }


    bool XJPhysicsWorld::IsBodyActive(XJPhysicsBodyId bodyId) const//查询是否激活
    {
        if (!mImpl || !mImpl->IsReady() || !bodyId.IsValid())
            return false;

        const JPH::BodyID joltId(bodyId.Value);
        const JPH::BodyInterface& bodies = mImpl->System->GetBodyInterface();
        if (!bodies.IsAdded(joltId))
            return false;

        return bodies.IsActive(joltId);
    }

    uint32_t XJPhysicsWorld::GetBodyCount() const//刚体计数
    {
        return mImpl ? mImpl->BodyCount : 0u;
    }
    XJPhysicsResult XJPhysicsWorld::CreateBody(const XJPhysicsBodyDesc& desc, XJPhysicsBodyId& outBodyId)
    {
        if (!mImpl || !mImpl->IsReady())
            return XJPhysicsResult::NotInitialized;

        return mImpl->CreateBody(desc, outBodyId);
    }

    bool XJPhysicsWorld::SetBodyPose(XJPhysicsBodyId bodyId, const glm::dvec3& position, const glm::dquat& rotation, bool activate)
    {
        if (!mImpl || !mImpl->IsReady() || !bodyId.IsValid())
            return false;

        if (!std::isfinite(position.x) || !std::isfinite(position.y) ||
            !std::isfinite(position.z))
            return false;

        const JPH::BodyID joltId(bodyId.Value);
        JPH::BodyInterface& bodies = mImpl->System->GetBodyInterface();
        if (!bodies.IsAdded(joltId))
            return false;

        bodies.SetPositionAndRotation(joltId, ToJoltRVec3(position),
            ToJoltQuat(rotation),
            activate ? JPH::EActivation::Activate : JPH::EActivation::DontActivate);
        return true;
    }

    bool XJPhysicsWorld::SetLinearVelocity(XJPhysicsBodyId bodyId,
        const glm::dvec3& velocity)
    {
        if (!mImpl || !mImpl->IsReady() || !bodyId.IsValid())
            return false;

        const JPH::BodyID joltId(bodyId.Value);
        JPH::BodyInterface& bodies = mImpl->System->GetBodyInterface();
        if (!bodies.IsAdded(joltId))
            return false;

        bodies.SetLinearVelocity(joltId, ToJoltVec3(velocity));
        return true;
    }

    XJPhysicsResult XJPhysicsWorld::CreateCharacter(const glm::dvec3& position,
        double radius, double halfHeight, double maxSlopeDegrees,
        double stepHeight, double snapToGroundDistance,
        XJCharacterId& outId)
    {
        outId = 0;

        if (!mImpl || !mImpl->IsReady())
            return XJPhysicsResult::NotInitialized;

        if (!(std::isfinite(radius) && radius > 0.0) ||
            !(std::isfinite(halfHeight) && halfHeight >= 0.0))
        {
            spdlog::error("CreateCharacter rejected invalid capsule dimensions.");
            return XJPhysicsResult::InvalidArgument;
        }

        if (!std::isfinite(maxSlopeDegrees) || maxSlopeDegrees <= 0.0 ||
            maxSlopeDegrees >= 90.0)
        {
            spdlog::error("CreateCharacter rejected invalid slope angle {}.",
                maxSlopeDegrees);
            return XJPhysicsResult::InvalidArgument;
        }

        // 角色的碰撞形状是一个胶囊。注意 Jolt 的胶囊是 Y 轴对齐的。
        JPH::RefConst<JPH::Shape> capsuleShape = JPH::RotatedTranslatedShapeSettings(
                JPH::Vec3::sZero(),
                JPH::Quat::sIdentity(),
                new JPH::CapsuleShape(float(halfHeight), float(radius)))
                .Create()
                .Get();

        if (!capsuleShape)
        {
            spdlog::error("CreateCharacter failed to build capsule shape.");
            return XJPhysicsResult::ShapeCreationFailed;
        }

        JPH::CharacterVirtualSettings settings;
        settings.mShape = capsuleShape;
        settings.mMaxSlopeAngle =
            JPH::DegreesToRadians(float(maxSlopeDegrees));
        settings.mPredictiveContactDistance = float(snapToGroundDistance);
        settings.mCharacterPadding = 0.02f;

        const XJCharacterId id = mImpl->NextCharacterId++;

        auto character = std::make_unique<JPH::CharacterVirtual>(
            &settings,
            ToJoltRVec3(position),
            JPH::Quat::sIdentity(),
            mImpl->System.get());

        mImpl->Characters.emplace(id, Impl::CharacterSlot{std::move(character), float(stepHeight), float(snapToGroundDistance) });

        outId = id;
        spdlog::info("Character created: id={}, radius={}, halfHeight={}", id, radius, halfHeight);
        return XJPhysicsResult::Success;
    }

        bool XJPhysicsWorld::DestroyCharacter(XJCharacterId characterId)
    {
        if (!mImpl || !mImpl->IsReady() || characterId == 0)
            return false;

        return mImpl->Characters.erase(characterId) > 0;
    }

    bool XJPhysicsWorld::UpdateCharacter(XJCharacterId characterId,
        const glm::dvec3& desiredVelocity, double gravityFactor, double deltaTime)
    {
        if (!mImpl || !mImpl->IsReady() || characterId == 0)
            return false;

        if (!(std::isfinite(deltaTime) && deltaTime > 0.0))
            return false;

        const auto it = mImpl->Characters.find(characterId);
        if (it == mImpl->Characters.end())
            return false;

        JPH::CharacterVirtual& character = *it->second.Character;

        // 期望速度由调用方给；重力在这里加上去，
        // 这样角色在斜坡上会自然下滑，而不是悬空。
        const JPH::Vec3 gravity = ToJoltVec3(mImpl->Config.Gravity) *
            float(gravityFactor);

        const JPH::Vec3 velocity =
            ToJoltVec3(desiredVelocity) + gravity * float(deltaTime);

        character.SetLinearVelocity(velocity);

        JPH::CharacterVirtual::ExtendedUpdateSettings updateSettings;
        updateSettings.mStickToFloorStepDown =
            JPH::Vec3(0.0f, -it->second.SnapToGroundDistance, 0.0f);
        updateSettings.mWalkStairsStepUp =
            JPH::Vec3(0.0f, it->second.StepHeight, 0.0f);

        // 过滤器：角色和所有层碰撞。
        // 如果以后要给角色加"忽略触发器"，在这里换 ObjectLayerFilter。
        const auto actorLayer = ToObjectLayer(XJMotionType::Kinematic, 1);

        character.ExtendedUpdate(
            float(deltaTime),
            gravity,
            updateSettings,
            mImpl->System->GetDefaultBroadPhaseLayerFilter(actorLayer),
            mImpl->System->GetDefaultLayerFilter(actorLayer),
            JPH::BodyFilter(),                 // 默认全通过
            JPH::ShapeFilter(),                // 默认全通过
            *mImpl->TempAllocator);

        return true;
    }
    bool XJPhysicsWorld::GetCharacterPose(XJCharacterId characterId,
        glm::dvec3& outPosition, glm::dquat& outRotation) const
    {
        if (!mImpl || characterId == 0)
            return false;

        const auto it = mImpl->Characters.find(characterId);
        if (it == mImpl->Characters.end())
            return false;

        outPosition = ToGlmDVec3(it->second.Character->GetPosition());
        outRotation = ToGlmDQuat(it->second.Character->GetRotation());
        return true;
    }

    bool XJPhysicsWorld::IsCharacterGrounded(XJCharacterId characterId) const
    {
        if (!mImpl || characterId == 0)
            return false;

        const auto it = mImpl->Characters.find(characterId);
        if (it == mImpl->Characters.end())
            return false;

        return it->second.Character->GetGroundState() ==
            JPH::CharacterVirtual::EGroundState::OnGround;
    }

    
    bool XJPhysicsWorld::AddForce(XJPhysicsBodyId bodyId, const glm::dvec3& force)
    {
        if (!mImpl || !mImpl->IsReady() || !bodyId.IsValid())
            return false;

        const JPH::BodyID joltId(bodyId.Value);
        JPH::BodyInterface& bodies = mImpl->System->GetBodyInterface();
        if (!bodies.IsAdded(joltId))
            return false;

        bodies.AddForce(joltId, ToJoltVec3(force), JPH::EActivation::Activate);
        return true;
    }

    bool XJPhysicsWorld::AddImpulse(XJPhysicsBodyId bodyId, const glm::dvec3& impulse)
    {
        if (!mImpl || !mImpl->IsReady() || !bodyId.IsValid())
            return false;

        const JPH::BodyID joltId(bodyId.Value);
        JPH::BodyInterface& bodies = mImpl->System->GetBodyInterface();
        if (!bodies.IsAdded(joltId))
            return false;

        bodies.AddImpulse(joltId, ToJoltVec3(impulse));
        return true;
    }

    void XJPhysicsWorld::TakeRawContacts(std::vector<XJPhysicsRawContact>& outContacts)
    {
        outContacts.clear();
        if (!mImpl || !mImpl->IsReady())
            return;

        // XJRawContact 是工作线程侧的私有结构，这里逐字段转换成
        // 公开的 XJPhysicsRawContact，避免把内部枚举暴露出去。
        outContacts.reserve(mImpl->PendingRawContacts.size());
        for (const XJRawContact& raw : mImpl->PendingRawContacts)
        {
            XJPhysicsRawContact contact;
            contact.BodyA = raw.BodyA;
            contact.BodyB = raw.BodyB;
            contact.SubA = raw.SubA;
            contact.SubB = raw.SubB;
            contact.Point = raw.Point;
            contact.Normal = raw.Normal;
            contact.Sensor = raw.Sensor;

            switch (raw.Op)
            {
                case XJContactOp::Added:
                    contact.Op = XJPhysicsRawContactOp::Added;
                    break;
                case XJContactOp::Persisted:
                    contact.Op = XJPhysicsRawContactOp::Persisted;
                    break;
                case XJContactOp::Removed:
                    contact.Op = XJPhysicsRawContactOp::Removed;
                    break;
            }

            outContacts.push_back(contact);
        }

        mImpl->PendingRawContacts.clear();
    }

    XJPhysicsResult XJPhysicsWorld::CreateJoint(XJPhysicsJointType type,
        uint32_t bodyAValue, uint32_t bodyBValue,
        const glm::dvec3& worldAnchorA, const glm::dvec3& worldAnchorB,
        const glm::dvec3& hingeAxis, const glm::dvec3& hingeNormal,
        double limitMinRadians, double limitMaxRadians,
        double minDistance, double maxDistance,
        XJJointId& outId)
    {
        outId = 0;

        if (!mImpl || !mImpl->IsReady())
            return XJPhysicsResult::NotInitialized;

        const JPH::BodyID bodyA(bodyAValue);
        const JPH::BodyID bodyB(bodyBValue);

        if (bodyA.IsInvalid() || bodyB.IsInvalid())
            return XJPhysicsResult::InvalidArgument;

        JPH::Ref<JPH::TwoBodyConstraint> constraint;

        if (bodyA == bodyB)
            return XJPhysicsResult::InvalidArgument;

        const JPH::BodyID ids[] = {bodyA, bodyB};

        JPH::BodyLockMultiWrite locks(mImpl->System->GetBodyLockInterface(), ids, 2);
        auto* a = locks.GetBody(0);
        auto* b = locks.GetBody(1);

        if (!a || !b) 
            return XJPhysicsResult::BodyCreationFailed;

        switch (type)
        {
            case XJPhysicsJointType::Fixed:
            {
                JPH::FixedConstraintSettings settings;
                settings.mSpace = JPH::EConstraintSpace::WorldSpace;
                settings.mAutoDetectPoint = false;
                settings.mPoint1 = ToJoltRVec3(worldAnchorA);
                settings.mPoint2 = ToJoltRVec3(worldAnchorB);
                constraint = settings.Create(*a, *b);
                break;
            }

            case XJPhysicsJointType::Hinge:
            {
                JPH::HingeConstraintSettings settings;
                settings.mSpace = JPH::EConstraintSpace::WorldSpace;
                settings.mPoint1 = ToJoltRVec3(worldAnchorA);
                settings.mPoint2 = ToJoltRVec3(worldAnchorB);
                settings.mHingeAxis1 = ToJoltVec3(glm::normalize(hingeAxis));
                settings.mHingeAxis2 = settings.mHingeAxis1;
                settings.mNormalAxis1 = ToJoltVec3(glm::normalize(hingeNormal));
                settings.mNormalAxis2 = settings.mNormalAxis1;
                settings.mLimitsMin = static_cast<float>(-limitMaxRadians);
                settings.mLimitsMax = static_cast<float>(-limitMinRadians);
                constraint = settings.Create(*a, *b);
                break;
            }

            case XJPhysicsJointType::Point:
            {
                JPH::PointConstraintSettings settings;
                settings.mSpace = JPH::EConstraintSpace::WorldSpace;
                settings.mPoint1 = ToJoltRVec3(worldAnchorA);
                settings.mPoint2 = ToJoltRVec3(worldAnchorB);
                constraint = settings.Create(*a, *b);
                break;
            }

            case XJPhysicsJointType::Distance:
            {
                JPH::DistanceConstraintSettings settings;
                settings.mSpace = JPH::EConstraintSpace::WorldSpace;
                settings.mPoint1 = ToJoltRVec3(worldAnchorA);
                settings.mPoint2 = ToJoltRVec3(worldAnchorB);
                settings.mMinDistance = float(minDistance);
                settings.mMaxDistance = float(maxDistance);
                constraint = settings.Create(*a, *b);
                break;
            }

            default:
                spdlog::error("CreateJoint: unknown joint type.");
                return XJPhysicsResult::InvalidArgument;
        }

        locks.ReleaseLocks();
        if (!constraint)
        {
            spdlog::error("CreateJoint: Jolt returned a null constraint.");
            return XJPhysicsResult::BodyCreationFailed;
        }

        mImpl->System->AddConstraint(constraint);

        const XJJointId id = mImpl->NextJointId++;
        mImpl->Joints.emplace(id, Impl::JointSlot{ constraint, true });

        outId = id;
        return XJPhysicsResult::Success;
    }

    bool XJPhysicsWorld::DestroyJoint(XJJointId jointId)
    {
        if (!mImpl || !mImpl->IsReady() || jointId == 0)
            return false;

        const auto it = mImpl->Joints.find(jointId);
        if (it == mImpl->Joints.end())
            return false;

        // 顺序：先从世界移除，再释放引用。
        if (it->second.Enabled)
            mImpl->System->RemoveConstraint(it->second.Constraint);

        mImpl->Joints.erase(it);
        return true;
    }

    bool XJPhysicsWorld::SetJointEnabled(XJJointId jointId, bool enabled)
    {
        if (!mImpl || !mImpl->IsReady() || jointId == 0)
            return false;

        const auto it = mImpl->Joints.find(jointId);
        if (it == mImpl->Joints.end() || it->second.Enabled == enabled)
            return false;

        if (enabled)
            mImpl->System->AddConstraint(it->second.Constraint);
        else
            mImpl->System->RemoveConstraint(it->second.Constraint);

        it->second.Enabled = enabled;
        return true;
    }

}
