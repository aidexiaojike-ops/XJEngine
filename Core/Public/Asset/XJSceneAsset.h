#ifndef XJ_SCENE_ASSET_H
#define XJ_SCENE_ASSET_H
//磁盘上的 .xjscene 数据结构。它不是 ECS，不包含运行时指针。
//资产数据结构  FindEntity对UUID找到实体

#include "Asset/XJAsset.h"
#include "Physics/XJCharacterSettings.h"
#include "Physics/XJJointSettings.h"
#include "Script/Bytecode/XJScriptBytecode.h"
#include <unordered_map>
#include "Asset/XJAssetRef.h"
#include "ECS/XJUUID.h"
#include <glm/glm.hpp>
#include <vector>
#include <string>
#include <optional>

namespace XJ
{
    struct XJSceneTransformData
    {
        XJUUID UUID = 0;
        glm::vec3 Position {0.0f};
        glm::vec3 Rotation {0.0f};
        glm::vec3 Scale {1.0f};
    };

    struct XJSceneMeshRendererData
    {
        XJUUID UUID = 0;
        XJAssetRef Mesh;
        std::vector<XJAssetRef> Materials;
    };

    struct XJSceneCameraData
    {
        XJUUID UUID = 0;
        bool Enabled = false;
        float Fov = 60.0f;
        float NearClip = 0.1f;
        float FarClip = 1000.0f;
        bool Primary = false;
        bool Orbit = false;
        glm::vec3 Target{0.0f};
        float Radius = 6.0f;
    };

    struct XJSceneLightData
    {
        XJUUID UUID = 0;
        bool Enabled = false;
        int Type = 0; // 0 directional, 1 point, 2 spot
        glm::vec3 Color {1.0f};
        float Intensity = 1.0f;
        float Range = 10.0f;
        float InnerAngleDegrees = 20.0f;
        float OuterAngleDegrees = 30.0f;
    };
     // ---------------- 物理：碰撞体 ----------------

    // 单个碰撞形状的磁盘数据。
    // 字段与 ECS 侧的 XJColliderShape 一一对应，
    // 但这里用 int 存枚举，避免资产层依赖渲染/物理枚举。
    struct XJSceneColliderShapeData
    {
        uint32_t ShapeId = 0;

        // 对应 XJColliderShapeType：0=Box, 1=Sphere, 2=Capsule
        int Type = 0;

        glm::vec3 LocalPosition{ 0.0f };
        glm::vec3 LocalEuler{ 0.0f };

        // Box：三个轴的半长
        glm::vec3 Size{ 0.5f };

        // Sphere / Capsule
        float Radius = 0.5f;

        // Capsule：圆柱段半高（不含两端半球）
        float HalfHeight = 0.5f;

        bool IsSensor = false;
        bool UseRenderMesh = false;
        uint32_t MaxHullPoints = 256;
    };

    struct XJSceneColliderData
    {
        unsigned LayerId = 32;
        XJUUID UUID = 0;
        std::vector<XJSceneColliderShapeData> Shapes;
    };

    // ---------------- 物理：刚体 ----------------

    struct XJSceneRigidBodyData
    {
        XJUUID UUID = 0;

        // 对应 XJMotionType：0=Static, 1=Kinematic, 2=Dynamic
        int MotionType = 2;

        float Mass = 1.0f;
        float LinearDamping = 0.05f;
        float AngularDamping = 0.05f;
        float GravityFactor = 1.0f;

        bool AllowSleep = true;
        bool ContinuousCollision = false;

        // Body 级物理材质（阶段 2 决定的存放位置）
        float Friction = 0.2f;
        float Restitution = 0.0f;

        bool LockLinearX = false;
        bool LockLinearY = false;
        bool LockLinearZ = false;
        bool LockAngularX = false;
        bool LockAngularY = false;
        bool LockAngularZ = false;

        bool Enabled = true;
    };

    //脚本
    struct XJSceneScriptSlotData
    {
        XJUUID SlotId{0};
        bool Enabled = true;
        XJAssetRef Script;

        std::unordered_map<
            uint64_t,
            XJScriptValue>
            FieldOverrides;
    };

    struct XJSceneScriptData
    {
        XJUUID UUID{0};
        // 只用于加载阶段传播坏 JSON；不写入磁盘。
        bool Valid = true;

        std::vector<
            XJSceneScriptSlotData>
            Slots;
    };

    struct XJSceneModelInstanceData//场景模型实例数据
    {
        XJUUID UUID = 0;
        XJAssetRef Model;
        XJAssetRef Material;
    };

    struct XJSceneJointData
    {
        XJUUID UUID{0};          // 组件身份，不是门的 UUID
        XJJointSettings Settings;
        
    };

    struct XJSceneEntityData//场景 资产的entity
    {
        bool ActiveSelf = true;
        XJUUID UUID = 0;
        std::string Type = "Entity";
        std::string Name;

        XJUUID Parent = 0;
        std::vector<XJUUID> Children;

        bool HasTransform = false;
        bool HasMeshRenderer = false;
        bool HasCamera = false;
        bool HasLight = false;
        bool HasScript = false;

        // 物理组件标志。默认 false 是旧场景兼容的关键：
        // 没有这两个 key 的旧文件读进来后保持 false，不会凭空生成物理体。
        bool HasRigidBody = false;
        bool HasCharacterController = false;
        bool HasCollider = false;

        XJSceneTransformData Transform;
        XJSceneMeshRendererData MeshRenderer;
        XJSceneCameraData Camera;
        XJSceneLightData Light;
        XJSceneScriptData Script;
        XJSceneRigidBodyData RigidBody;
        XJUUID CharacterControllerUUID = 0;
        XJCharacterSettings CharacterController;
        XJSceneColliderData Collider;
        
        std::optional<XJSceneModelInstanceData> ModelInstance;
          // XJSceneEntityData 成员：无值 = 实体没有 Joint，有值但目标为 0 = 已加组件，尚未连接。
        std::optional<XJSceneJointData> Joint;
    };

    class XJSceneAsset : public XJAsset
    {
        public:
            XJSceneAsset(){ mType = XJAssetType::Scene;}

            std::vector<XJSceneEntityData> Entities;//场景里面所有的资产

            XJSceneEntityData* FindEntity(XJUUID uuid);//根据 UUID 查找实体
            const XJSceneEntityData* FindEntity(XJUUID uuid) const;
            bool ValidateJoints() const;
    };
    
}


#endif
