#ifndef XJ_PHYSICS_TYPES_H
#define XJ_PHYSICS_TYPES_H

#include <cstdint>
#include "Physics/XJPhysicsLayers.h"

#include <glm/vec3.hpp>
#include <vector>
#include <glm/gtc/quaternion.hpp>

//引擎类型、结果码、句柄，
namespace XJ
{
    // 运动类型。与 Jolt 的 EMotionType 对应，但这是引擎自己的枚举，
    // 公开头文件不引用任何 Jolt 声明。
    enum class XJMotionType
    {
        Static = 0,
        Kinematic,
        Dynamic
    };

    // 统一结果码。不用 bool，因为后续查询和创建需要区分失败原因。
    enum class XJPhysicsResult
    {
        Success = 0,
        NotInitialized,
        AlreadyInitialized,
        InvalidArgument,
        ShapeCreationFailed,
        BodyCreationFailed,
        RuntimeUnavailable
    };

    enum class XJColliderShapeType
    {
        Box = 0,
        Sphere,
        Capsule,

        // 凸包：从点集生成。只适合 Dynamic/Kinematic。
        ConvexHull,
        // 三角网格：只能做 Static。
        // Jolt 的 MeshShape 不支持动态物体，且没有体积/惯性，
        // 强行给 Dynamic 用会导致行为异常。
        TriangleMesh,
        // 高度场：只能做 Static。
        HeightField
    };
    // 单个子形状的物理描述。
    // 这是"物理层"的描述，不含欧拉角——旋转在这里已经是四元数，
    // 欧拉角到四元数的转换由 ECS 层（XJPhysicsSystem）负责。
    struct XJPhysicsShapeDesc
    {
        XJColliderShapeType Type = XJColliderShapeType::Box;

        glm::dvec3 LocalPosition{ 0.0 };
        glm::dquat LocalRotation{ 1.0, 0.0, 0.0, 0.0 };

        glm::dvec3 HalfExtent{ 0.5 };   // Box：半长（沿三个轴）
        double Radius = 0.5;            // Sphere / Capsule
        double HalfHeight = 0.5;        // Capsule：圆柱段半高，不含两端半球

        // ---- ConvexHull ----
        // 凸包源点（局部空间）。不需要是凸包顶点，
        // Jolt 会自己算 hull；内部点/面点都可以直接给。
        std::vector<glm::dvec3> HullPoints;

        // ---- TriangleMesh ----
        // 局部空间的顶点与三角形索引。
        // 索引必须是 3 的倍数。
        std::vector<glm::dvec3> MeshVertices;
        std::vector<uint32_t> MeshIndices;

        // ---- HeightField ----
        // 方形采样，sampleCount 必须是 2^n + 1（如 33 / 65 / 129）。
        // 高度值按行主序：heights[y * sampleCount + x]。
        std::vector<float> HeightSamples;
        uint32_t HeightSampleCount = 0;
        // 世界尺寸：x/z 是格子总宽，y 是高度缩放。
        glm::dvec3 HeightScale{ 1.0 };
    };

    // 一个刚体的完整创建描述。
    // 一个实体 = 一个 Body；多个 Shape 会合成一个复合形状。
    struct XJPhysicsBodyDesc
    {
        std::vector<XJPhysicsShapeDesc> Shapes;

        glm::dvec3 Position{ 0.0 };
        glm::dquat Rotation{ 1.0, 0.0, 0.0, 0.0 };

        // 创建时烘焙进形状尺寸，运行期不再变化。
        glm::dvec3 Scale{ 1.0 };

        XJMotionType MotionType = XJMotionType::Static;
        unsigned LayerId = 32; // Unspecified in legacy scenes: derive from motion type.

        double Mass = 1.0;              // 仅 Dynamic 使用

        // Body 级材质（阶段 2 决定：不放 Collider）
        float Friction = 0.2f;
        float Restitution = 0.0f;

        float LinearDamping = 0.05f;
        float AngularDamping = 0.05f;
        float GravityFactor = 1.0f;

        bool AllowSleep = true;
        bool ContinuousCollision = false;  // true -> EMotionQuality::LinearCast
        bool IsSensor = false;

        // 轴向锁。true 表示该轴被锁定。
        bool LockLinearX = false;
        bool LockLinearY = false;
        bool LockLinearZ = false;
        bool LockAngularX = false;
        bool LockAngularY = false;
        bool LockAngularZ = false;
    };

    inline const char* XJPhysicsResultToString(XJPhysicsResult result)
    {
        switch(result)
        {
            case XJPhysicsResult::Success:           return "Success";
            case XJPhysicsResult::NotInitialized:    return "NotInitialized";
            case XJPhysicsResult::AlreadyInitialized:return "AlreadyInitialized";
            case XJPhysicsResult::InvalidArgument:   return "InvalidArgument";
            case XJPhysicsResult::ShapeCreationFailed:return "ShapeCreationFailed";
            case XJPhysicsResult::BodyCreationFailed:return "BodyCreationFailed";
            case XJPhysicsResult::RuntimeUnavailable:return "RuntimeUnavailable";
            default:                                 return "Unknown";
        }
    }

    // 刚体句柄：不透明值，只有物理世界能解释。
    // 内部就是 Jolt BodyID 的原始 32 位（索引 + 序列号）。
    // 序列号让实体销毁后的旧句柄被 Jolt 自动判为失效，
    // 避免"删了又建、旧句柄误伤新刚体"。
    struct XJPhysicsBodyId
    {
        // 0xFFFFFFFF 与 Jolt 的 BodyID::cInvalidBodyID 一致（已核对 5.7 源码）。
        static constexpr uint32_t kInvalid = 0xFFFFFFFFu;
        uint32_t Value = kInvalid;

        bool IsValid() const{return Value != kInvalid;}
    };

    struct XJPhysicsBodyMotionState//运动状态
    {
        glm::dvec3 LinearVelocity{ 0.0 };//线性速度
        glm::dvec3 AngularVelocity{ 0.0 };//角速度

        bool Active = true;
    };

    struct XJPhysicsWorldConfig//物理世界设置
    {
        XJPhysicsLayers Layers;
        glm::dvec3 Gravity{ 0.0, -9.81, 0.0 };

        uint32_t MaxBodies = 1024;
        uint32_t MaxBodyPairs = 4096;
        uint32_t MaxContactConstraints = 1024;

         // Jolt 每帧从这里分配临时内存，不够会断言。
        uint32_t TempAllocatorSize = 10u * 1024u * 1024u;

        // 0 = 单线程 JobSystem（确定性好、好调试）；
        // > 0 = 线程池，指定工作线程数。
        uint32_t WorkerThreadCount = 0;

        // 两个刚体接触时，摩擦/弹性如何合成。
        // Jolt 默认：摩擦 = sqrt(a*b)，弹性 = max(a,b)。
        enum class XJPhysicsMaterialCombine
        {
            GeometricMean = 0,   // 默认，适合大多数情况
            ArithmeticMean,      // 更"平均"，两侧手感接近
            Minimum,
            Maximum
        };
        
        XJPhysicsMaterialCombine MaterialCombine = XJPhysicsMaterialCombine::GeometricMean;
    };

    // ---------------- 碰撞层 ----------------

    // 对象层编号（与 XJJoltWorld.cpp 里的 ObjectLayers 保持一致）。
    // 位掩码的第 n 位对应第 n 层，查询接口用它过滤。
    namespace XJPhysicsLayer
    {
        constexpr uint32_t NonMovingBit = 1u << 0;   // 静态物体
        constexpr uint32_t MovingBit    = 1u << 1;   // 动态/运动学物体
        constexpr uint32_t All          = NonMovingBit | MovingBit;
    }

    // World 层返回的原始命中，BodyIdValue 是 Jolt BodyID 的 32 位打包值。
    // 这个结构只用于 World <-> QueryService 之间，不直接暴露给游戏逻辑。
    struct XJPhysicsRawHit
    {
        uint32_t BodyIdValue = 0;
        glm::dvec3 Point{0.0};
        glm::dvec3 Normal{0.0};
        double Distance = 0.0;
    };

    enum class XJPhysicsRawContactOp
    {
        Added = 0,
        Persisted,
        Removed
    };


    // World -> PhysicsSystem 之间的接触原始数据（不含 Jolt 类型）。
    struct XJPhysicsRawContact
    {
        XJPhysicsRawContactOp Op = XJPhysicsRawContactOp::Added;
        uint32_t BodyA = 0;
        uint32_t BodyB = 0;
        uint32_t SubA = 0;
        uint32_t SubB = 0;
        glm::dvec3 Point{ 0.0 };
        glm::dvec3 Normal{ 0.0 };
        bool Sensor = false;
    };

    enum class XJPhysicsJointType
    {
        Fixed = 0,   // 完全焊死
        Hinge,       // 铰链，单轴旋转
        Point,       // 球铰，两点重合但不限制旋转
        Distance     // 保持两点距离
    };

    enum class XJPhysicsJointState
    {
        Active = 0,
        Disabled
    };


}
#endif
