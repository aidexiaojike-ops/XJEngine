#include "Physics/XJPhysicsWorld.h"

#include "Physics/XJJoltConversions.h"
#include "Physics/XJJoltRuntime.h"
#include "Physics/XJJoltShapeFactory.h"

#include <Jolt/Jolt.h>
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

#include <spdlog/spdlog.h>

#include <cmath>
#include <memory>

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
                    JPH_ASSERT(inLayer < ObjectLayers::Count);
                    return mObjectToBroadPhase[inLayer];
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
                    switch (inLayer1)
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
                bool ShouldCollide(JPH::ObjectLayer inLayer1, JPH::ObjectLayer inLayer2) const override
                {
                    switch (inLayer1)
                    {
                        case ObjectLayers::NonMoving:
                            return inLayer2 == ObjectLayers::Moving;

                        case ObjectLayers::Moving:
                            return true;

                        default:
                            return false;
                    }
                }
        };

        JPH::ObjectLayer ToObjectLayer(XJMotionType motionType)//返回层
        {
            return motionType == XJMotionType::Static
                ? ObjectLayers::NonMoving
                : ObjectLayers::Moving;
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
        class XJLayerMaskObjectLayerFilter final : public JPH::ObjectLayerFilter
        {
            public: 
                explicit XJLayerMaskObjectLayerFilter(uint32_t mask) : mMask(mask){}

                bool ShouldCollide(JPH::ObjectLayer inLayer) const override
                {
                    if(inLayer >= 32)
                        return false;
                    // 位掩码判断必须用按位与：第 n 位对应 ObjectLayer n。
                    return (mMask & (uint32_t{1} << inLayer)) != 0;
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
            //Jolt 核心组件   作用和生命周期
            XJContactCollector ContactCollector;
            std::unique_ptr<JPH::PhysicsSystem> System;
            std::unique_ptr<JPH::TempAllocatorImpl> TempAllocator;
            std::unique_ptr<JPH::JobSystem> JobSystem;
            std::vector<XJRawContact> PendingRawContacts;
            XJPhysicsResult CreateBody(const XJPhysicsBodyDesc& desc, XJPhysicsBodyId& outBodyId);

            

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
            ToJoltMotionType(desc.MotionType), ToObjectLayer(desc.MotionType));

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

        // 顺序：先销毁引擎侧拥有的 Jolt 对象，再释放全局运行时。
        System.reset();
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
        if (!mImpl || !mImpl->IsReady())
            return XJPhysicsResult::NotInitialized;

        const JPH::ShapeRefC shape = XJJoltShapeFactory::CreateBox(halfExtent);
        if (!shape)
            return XJPhysicsResult::ShapeCreationFailed;

        return mImpl->CreateBody(shape.GetPtr(), position, rotation,
            XJMotionType::Static, 0.0, outBodyId);
    }

    XJPhysicsResult XJPhysicsWorld::CreateDynamicBox(const glm::dvec3& halfExtent,
        const glm::dvec3& position, const glm::dquat& rotation, double mass,
        XJPhysicsBodyId& outBodyId)
    {
        if (!mImpl || !mImpl->IsReady())
            return XJPhysicsResult::NotInitialized;

        const JPH::ShapeRefC shape = XJJoltShapeFactory::CreateBox(halfExtent);
        if (!shape)
            return XJPhysicsResult::ShapeCreationFailed;

        return mImpl->CreateBody(shape.GetPtr(), position, rotation,
            XJMotionType::Dynamic, mass, outBodyId);
    }

    XJPhysicsResult XJPhysicsWorld::CreateDynamicSphere(double radius,
        const glm::dvec3& position, const glm::dquat& rotation, double mass,
        XJPhysicsBodyId& outBodyId)
    {
        if (!mImpl || !mImpl->IsReady())
            return XJPhysicsResult::NotInitialized;

        const JPH::ShapeRefC shape = XJJoltShapeFactory::CreateSphere(radius);
        if (!shape)
            return XJPhysicsResult::ShapeCreationFailed;

        return mImpl->CreateBody(shape.GetPtr(), position, rotation,
            XJMotionType::Dynamic, mass, outBodyId);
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

}
