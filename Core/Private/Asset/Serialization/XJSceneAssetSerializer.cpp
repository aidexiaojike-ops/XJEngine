#include "Asset/Serialization/XJSceneAssetSerializer.h"
#include "ECS/XJEntityFactory.h"

#include "ECS/Component/Material/XJSurfaceMaterialComponent.h"
#include "ECS/Component/XJCameraComponent.h"
#include "ECS/Component/XJSceneAssetComponents.h"
#include "ECS/Component/XJTransformComponent.h"
#include "ECS/Component/XJLightComponent.h"
#include "ECS/Component/XJScriptComponent.h"
#include "ECS/XJEntity.h"
#include "ECS/XJScene.h"
#include "Asset/Serialization/XJJsonIO.h"
#include "ECS/XJReservedUUID.h"
#include "Script/Serialization/XJScriptValueCodec.h"
#include "Camera/XJCameraMath.h"
#include "ECS/Component/XJColliderComponent.h"
#include "ECS/Component/XJRigidBodyComponent.h"
#include "ECS/Component/XJCharacterControllerComponent.h"
#include "ECS/Component/XJPhysicsJointComponent.h"


#include <spdlog/spdlog.h>
#include <stdexcept>
#include <fstream>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <unordered_set>
#include <unordered_map>

namespace XJ
{

    static bool IsGeneratedModelNode(const XJNode* node)//判断是否是生成的模型节点
    {
        const auto* entity = dynamic_cast<const XJEntity*>(node);
        return entity && entity->HasComponent<XJGeneratedModelNodeComponent>();
    }

    static bool IsPersistentModelRef(const XJAssetRef& ref)//
    {
        return ref.IsValid() && ref.Type == XJAssetType::Model && !XJAsset::IsRuntimeHandle(ref.Handle);
    }


    static std::string UUIDToString(XJUUID uuid)
    {
        return std::to_string(static_cast<uint64_t>(uuid));
    }

    static uint64_t ReadUInt64(const nlohmann::json& j, const char* key, uint64_t fallback = 0)
    {
        return JsonReadUInt64Or(j, key, fallback);
    }

    static XJUUID ReadUUID(const nlohmann::json& j, const char* key)
    {
        return XJUUID(ReadUInt64(j, key, 0));
    }

    static nlohmann::json SerializeVec3(const glm::vec3& v)
    {
        return {v.x, v.y, v.z};
    }

    static nlohmann::json SerializeJoint(const XJSceneJointData& d) 
    {
        const auto& s = d.Settings;
        return {{"uuid", UUIDToString(d.UUID)}, {"type", "PhysicsJointComponent"},
                {"kind", static_cast<int>(s.Type)}, {"otherEntity", UUIDToString(s.OtherEntity)},
                {"enabled", s.Enabled}, {"localAnchorA", SerializeVec3(s.LocalAnchorA)},
                {"localAnchorB", SerializeVec3(s.LocalAnchorB)}, {"localAxisA", SerializeVec3(s.LocalAxisA)},
                {"localNormalA", SerializeVec3(s.LocalNormalA)}, {"limitMinRadians", s.LimitMinRadians},
                {"limitMaxRadians", s.LimitMaxRadians}, {"minDistance", s.MinDistance}, {"maxDistance", s.MaxDistance}};
    }

    static XJSceneJointData DeserializeJoint(const nlohmann::json& j) 
    {
        const auto uuid = [&](const char* key) -> XJUUID 
        {
            const auto text = j.at(key).get<std::string>();
            uint64_t value = 0;
            const char* end = text.data() + text.size();
            const auto parsed = std::from_chars(text.data(), end, value);

            if (parsed.ec != std::errc{} || parsed.ptr != end)
                throw std::invalid_argument(std::string("Invalid Joint UUID: ") + key);

            return XJUUID{value};
        };
        
        const auto vec = [&](const char* key) -> glm::vec3 
        {
            const auto& a = j.at(key);
        
            if (!a.is_array() || a.size() != 3)
                throw std::invalid_argument(std::string("Invalid Joint vec3: ") + key);
        
             return {a.at(0).get<float>(), a.at(1).get<float>(), a.at(2).get<float>()};
        };

        XJSceneJointData d;
        d.UUID = uuid("uuid");
        auto& s = d.Settings;
        s.OtherEntity = uuid("otherEntity");
        const auto& kind = j.at("kind");

        if (!kind.is_number_integer() || kind < 0 || kind > 3)
            throw std::invalid_argument("Invalid Joint kind");

        s.Type = static_cast<XJPhysicsJointType>(kind.get<int>());
        s.Enabled = j.at("enabled").get<bool>();
        s.LocalAnchorA = vec("localAnchorA"); s.LocalAnchorB = vec("localAnchorB");
        s.LocalAxisA = vec("localAxisA"); s.LocalNormalA = vec("localNormalA");
        s.LimitMinRadians = j.at("limitMinRadians").get<float>();
        s.LimitMaxRadians = j.at("limitMaxRadians").get<float>();
        s.MinDistance = j.at("minDistance").get<float>();
        s.MaxDistance = j.at("maxDistance").get<float>();

        if (d.UUID == 0)
             throw std::invalid_argument("Joint component UUID is zero");

        if (const char* why = s.Error()) 
            throw std::invalid_argument(why);

        return d;
    }

    static glm::vec3 DeserializeVec3(const nlohmann::json& j, const glm::vec3& fallback)
    {
        return JsonReadVec3Or(j, fallback);
    }
    /// @brief  序列化
    /// @param  
    /// @return 
    static nlohmann::json SerializeTransform(const XJSceneTransformData& t)
    {
        return {
            {"uuid", UUIDToString(t.UUID)},
            {"type", "TransformComponent"},
            {"pos", SerializeVec3(t.Position)},
            {"rot", SerializeVec3(t.Rotation)},
            {"scale", SerializeVec3(t.Scale)}
        };
    }

    static nlohmann::json SerializeMeshRenderer(const XJSceneMeshRendererData& mr)
    {
        auto materials = nlohmann::json::array();
        for (const auto& mat : mr.Materials)
            materials.push_back(mat.ToUri());

        return {
            {"uuid", UUIDToString(mr.UUID)},
            {"type", "MeshRendererComponent"},
            {"mesh", mr.Mesh.ToUri()},
            {"materials", materials}
        };
    }

    static nlohmann::json SerializeCamera(const XJSceneCameraData& c)
    {
        return {
            {"uuid", UUIDToString(c.UUID)},
            {"type", "CameraComponent"},
            {"enabled", c.Enabled},
            {"fov", c.Fov},
            {"near", c.NearClip},
            {"far", c.FarClip},
            {"primary", c.Primary},
            {"orbit", c.Orbit},
            {"target", SerializeVec3(c.Target)},
            {"radius", c.Radius}
        };
    }

    static nlohmann::json SerializeLight(const XJSceneLightData& l)
    {
        return {
            {"uuid", UUIDToString(l.UUID)},
            {"type", "LightComponent"},
            {"enabled", l.Enabled},
            {"lightType", l.Type},
            {"color", SerializeVec3(l.Color)},
            {"intensity", l.Intensity},
            {"range", l.Range},
            {"innerAngleDegrees", l.InnerAngleDegrees},
            {"outerAngleDegrees", l.OuterAngleDegrees}
        };
    }

    static nlohmann::json SerializeRigidBody(const XJSceneRigidBodyData& rb)
    {
        // 和 SerializeLight / SerializeCamera 一致：组件存在就全字段写出。
        // key 集合固定，JSON diff 稳定，读取侧统一用 JsonReadXxxOr 兜底。
        return {
            {"uuid", UUIDToString(rb.UUID)},
            {"type", "RigidBodyComponent"},
            {"motionType", rb.MotionType},
            {"mass", rb.Mass},
            {"linearDamping", rb.LinearDamping},
            {"angularDamping", rb.AngularDamping},
            {"gravityFactor", rb.GravityFactor},
            {"allowSleep", rb.AllowSleep},
            {"continuousCollision", rb.ContinuousCollision},
            {"friction", rb.Friction},
            {"restitution", rb.Restitution},
            {"lockLinearX", rb.LockLinearX},
            {"lockLinearY", rb.LockLinearY},
            {"lockLinearZ", rb.LockLinearZ},
            {"lockAngularX", rb.LockAngularX},
            {"lockAngularY", rb.LockAngularY},
            {"lockAngularZ", rb.LockAngularZ},
            {"enabled", rb.Enabled}
        };
    }

    static nlohmann::json SerializeCollider(const XJSceneColliderData& collider)
    {
        auto shapes = nlohmann::json::array();
        for (const auto& shape : collider.Shapes)
        {
            shapes.push_back({
                {"shapeId", shape.ShapeId},
                {"type", shape.Type},
                {"localPos", SerializeVec3(shape.LocalPosition)},
                {"localEuler", SerializeVec3(shape.LocalEuler)},
                {"size", SerializeVec3(shape.Size)},
                {"radius", shape.Radius},
                {"halfHeight", shape.HalfHeight},
                {"isSensor", shape.IsSensor},
                {"useRenderMesh", shape.UseRenderMesh},
                {"maxHullPoints", shape.MaxHullPoints}
            });
        }

        return {
            {"uuid", UUIDToString(collider.UUID)},
            {"layerId", collider.LayerId},
            {"type", "ColliderComponent"},
            {"shapes", std::move(shapes)}
        };
    }


    static nlohmann::json SerializeScriptValue(const XJScriptValue& value)
    {
        auto encoded = XJEncodeScriptValue(value);
    
        if (!encoded)
        {
            spdlog::error("Cannot serialize runtime-only or invalid script value.");
            throw std::invalid_argument("Invalid serialized script value");
        }
    
        return std::move(*encoded);
    }
    
    static std::optional<XJScriptValue> DeserializeScriptValue(
        const nlohmann::json& json,
        bool allowVec3)
    {
        return XJDecodeScriptValue(json, allowVec3);
    }

    static nlohmann::json SerializeScript(const XJSceneScriptData& script)
    {
        nlohmann::json slots = nlohmann::json::array();
        for (const auto& slot : script.Slots)
        {
            nlohmann::json overrides = nlohmann::json::array();
            std::vector<uint64_t> fieldIds;
            fieldIds.reserve(slot.FieldOverrides.size());
            for (const auto& [fieldId, value] : slot.FieldOverrides)
                fieldIds.push_back(fieldId);
            std::sort(fieldIds.begin(), fieldIds.end());
            for (uint64_t fieldId : fieldIds)
            {
                overrides.push_back({
                    {"fieldId", std::to_string(fieldId)},
                    {"value", SerializeScriptValue(slot.FieldOverrides.at(fieldId))}
                });
            }

            slots.push_back({
                {"slotId", UUIDToString(slot.SlotId)},
                {"enabled", slot.Enabled},
                {"script", slot.Script.ToUri()},
                {"overrides", std::move(overrides)}
            });
        }

        return {
            {"uuid", UUIDToString(script.UUID)},
            {"type", "ScriptComponent"},
            {"schemaVersion", 2},
            {"slots", std::move(slots)}
        };
    }

    static bool IsScriptDataSerializable(const XJSceneScriptData& script)
    {
        if (!script.Valid || script.UUID == 0)
            return false;
        std::unordered_set<uint64_t> slotIds;
        for (const auto& slot : script.Slots)
        {
            const uint64_t slotId = static_cast<uint64_t>(slot.SlotId);
            if (slotId == 0 || !slot.Script.IsValid() || slot.Script.Type != XJAssetType::Script ||
                !slotIds.insert(slotId).second)
                return false;
            for (const auto& [fieldId, value] : slot.FieldOverrides)
            {
                if (fieldId == 0)
                    return false;
                if (!XJIsSerializableScriptValue(value))
                    return false;
            }
        }
        return true;
    }

    static nlohmann::json SerializeEntity(const XJSceneEntityData& e)
    {
        nlohmann::json j;
        j["uuid"] = UUIDToString(e.UUID);
        j["type"] = e.Type.empty() ? "Entity" : e.Type;
        j["name"] = e.Name;
        j["active"] = e.ActiveSelf;

        if (e.Parent == 0)
            j["parent"] = nullptr;
        else
            j["parent"] = UUIDToString(e.Parent);

        auto children = nlohmann::json::array();
        for (auto child : e.Children)
            children.push_back(UUIDToString(child));
        j["children"] = children;

        j["components"] = nlohmann::json::object();

        if (e.HasTransform)
            j["components"]["transform"] = SerializeTransform(e.Transform);

        if (e.HasMeshRenderer && !e.ModelInstance)
            j["components"]["meshRenderer"] = SerializeMeshRenderer(e.MeshRenderer);
        
        if (e.ModelInstance)
        {
            j["components"]["modelInstance"] = {
                {"type", "ModelInstanceComponent"},
                {"uuid", UUIDToString(e.ModelInstance->UUID)},
                {"model", e.ModelInstance->Model.ToUri()}
            };
            if (e.ModelInstance->Material.IsValid())
                j["components"]["modelInstance"]["material"] = e.ModelInstance->Material.ToUri();
        }

        if (e.HasCamera)
            j["components"]["camera"] = SerializeCamera(e.Camera);

        if (e.HasLight)
            j["components"]["light"] = SerializeLight(e.Light);

        if (e.HasScript)
        {
            j["components"]["script"] = SerializeScript(e.Script);
        }

        if (e.HasCharacterController)
        {
            const auto& c = e.CharacterController;
            j["components"]["characterController"] = {
                {"uuid", UUIDToString(e.CharacterControllerUUID)}, {"type", "CharacterControllerComponent"},
                {"radius", c.Radius}, {"halfHeight", c.HalfHeight}, {"maxSlopeAngleDegrees", c.MaxSlopeAngleDegrees},
                {"stepHeight", c.StepHeight}, {"snapToGroundDistance", c.SnapToGroundDistance},
                {"gravityFactor", c.GravityFactor}, {"enabled", c.Enabled}
            };
        }
        if (e.HasRigidBody)
            j["components"]["rigidBody"] = SerializeRigidBody(e.RigidBody);

        if (e.Joint) 
            j["components"]["physicsJoint"] = SerializeJoint(*e.Joint);

        if (e.HasCollider)
            j["components"]["collider"] = SerializeCollider(e.Collider);

        return j;
    }
    /// @brief 反序列化
    /// @param 
    /// @return 
    static XJSceneTransformData DeserializeTransform(const nlohmann::json& j)
    {
        XJSceneTransformData t;
        t.UUID = ReadUUID(j, "uuid");
        if (j.is_object())
        {
            if (j.contains("pos"))
                t.Position = DeserializeVec3(j["pos"], t.Position);

            if (j.contains("rot"))
                t.Rotation = DeserializeVec3(j["rot"], t.Rotation);

            if (j.contains("scale"))
                t.Scale = DeserializeVec3(j["scale"], t.Scale);
        }
        return t;
    }

    static XJSceneMeshRendererData DeserializeMeshRenderer(const nlohmann::json& j)
    {
        XJSceneMeshRendererData mr;
        mr.UUID = ReadUUID(j, "uuid");
        mr.Mesh = XJAssetRef::FromUri(JsonReadStringOr(j, "mesh"), XJAssetType::Mesh);

        if (j.contains("materials") && j["materials"].is_array())
        {
            for (const auto& mat : j["materials"])
            {
                if (mat.is_string())
                    mr.Materials.push_back(XJAssetRef::FromUri(mat.get<std::string>(), XJAssetType::Material));
            }
        }

        return mr;
    }

    static XJSceneCameraData DeserializeCamera(const nlohmann::json& j)
    {
        XJSceneCameraData c;
        c.UUID = ReadUUID(j, "uuid");
        c.Enabled = JsonReadBoolOr(j, "enabled", true);
        c.Fov = JsonReadFloatOr(j, "fov", c.Fov);
        c.NearClip = JsonReadFloatOr(j, "near", c.NearClip);
        c.FarClip = JsonReadFloatOr(j, "far", c.FarClip);
        c.Primary = JsonReadBoolOr(j, "primary", false);
        c.Orbit = JsonReadBoolOr(j, "orbit", false);
        if (j.contains("target")) c.Target = DeserializeVec3(j["target"], c.Target);
        c.Radius = std::max(JsonReadFloatOr(j, "radius", c.Radius), 0.1f);
        return c;
    }

    static XJSceneLightData DeserializeLight(const nlohmann::json& j)
    {
        XJSceneLightData l;
        l.UUID = ReadUUID(j, "uuid");
        l.Enabled = JsonReadBoolOr(j, "enabled", true);
        l.Type = JsonReadIntOr(j, "lightType", JsonReadIntOr(j, "type", l.Type));
        if (j.is_object() && j.contains("color"))
            l.Color = DeserializeVec3(j["color"], l.Color);
        l.Intensity = JsonReadFloatOr(j, "intensity", l.Intensity);
        l.Range = JsonReadFloatOr(j, "range", l.Range);
        l.InnerAngleDegrees = JsonReadFloatOr(j, "innerAngleDegrees", l.InnerAngleDegrees);
        l.OuterAngleDegrees = JsonReadFloatOr(j, "outerAngleDegrees", l.OuterAngleDegrees);
        return l;
    }

    static XJSceneRigidBodyData DeserializeRigidBody(const nlohmann::json& j)
    {
        XJSceneRigidBodyData rb;
        if (!j.is_object())
            return rb;

        rb.UUID = ReadUUID(j, "uuid");
        rb.MotionType = JsonReadIntOr(j, "motionType", rb.MotionType);
        rb.Mass = JsonReadFloatOr(j, "mass", rb.Mass);
        rb.LinearDamping = JsonReadFloatOr(j, "linearDamping", rb.LinearDamping);
        rb.AngularDamping = JsonReadFloatOr(j, "angularDamping", rb.AngularDamping);
        rb.GravityFactor = JsonReadFloatOr(j, "gravityFactor", rb.GravityFactor);
        rb.AllowSleep = JsonReadBoolOr(j, "allowSleep", rb.AllowSleep);
        rb.ContinuousCollision = JsonReadBoolOr(j, "continuousCollision", rb.ContinuousCollision);
        rb.Friction = JsonReadFloatOr(j, "friction", rb.Friction);
        rb.Restitution = JsonReadFloatOr(j, "restitution", rb.Restitution);
        rb.LockLinearX = JsonReadBoolOr(j, "lockLinearX", false);
        rb.LockLinearY = JsonReadBoolOr(j, "lockLinearY", false);
        rb.LockLinearZ = JsonReadBoolOr(j, "lockLinearZ", false);
        rb.LockAngularX = JsonReadBoolOr(j, "lockAngularX", false);
        rb.LockAngularY = JsonReadBoolOr(j, "lockAngularY", false);
        rb.LockAngularZ = JsonReadBoolOr(j, "lockAngularZ", false);
        rb.Enabled = JsonReadBoolOr(j, "enabled", true);
        return rb;
    }

    static XJSceneColliderData DeserializeCollider(const nlohmann::json& j)
    {
        XJSceneColliderData collider;
        if (!j.is_object())
            return collider;

        collider.UUID = ReadUUID(j, "uuid");
        collider.LayerId = JsonReadUInt32Or(j, "layerId", 32);

        // shapes 缺失或类型不对 -> 空列表。物理系统会拒绝创建空碰撞体，
        // 但这不影响场景本身加载，其他组件照常。
        if (!j.contains("shapes") || !j["shapes"].is_array())
            return collider;

        for (const auto& shapeJson : j["shapes"])
        {
            if (!shapeJson.is_object())
                continue;

            XJSceneColliderShapeData shape;
            shape.ShapeId = JsonReadUInt32Or(shapeJson, "shapeId", 0);
            shape.Type = JsonReadIntOr(shapeJson, "type", 0);

            if (shapeJson.contains("localPos"))
                shape.LocalPosition = DeserializeVec3(shapeJson["localPos"], shape.LocalPosition);
            if (shapeJson.contains("localEuler"))
                shape.LocalEuler = DeserializeVec3(shapeJson["localEuler"], shape.LocalEuler);
            if (shapeJson.contains("size"))
                shape.Size = DeserializeVec3(shapeJson["size"], shape.Size);

            shape.Radius = JsonReadFloatOr(shapeJson, "radius", shape.Radius);
            shape.HalfHeight = JsonReadFloatOr(shapeJson, "halfHeight", shape.HalfHeight);
            shape.IsSensor = JsonReadBoolOr(shapeJson, "isSensor", false);
            shape.UseRenderMesh = JsonReadBoolOr(shapeJson, "useRenderMesh", false);
            shape.MaxHullPoints = JsonReadUInt32Or(shapeJson, "maxHullPoints", shape.MaxHullPoints);

            collider.Shapes.push_back(shape);
        }

        return collider;
    }

    static XJSceneScriptData DeserializeScript(const nlohmann::json& json)
    {
        XJSceneScriptData result;
        result.UUID = ReadUUID(json, "uuid");
        if (!json.is_object() || result.UUID == 0 ||
            !json.contains("slots") || !json["slots"].is_array())
        {
            result.Valid = false;
            return result;
        }

        uint64_t schemaVersion = 1;
        if (json.contains("schemaVersion") &&
            (!JsonReadUInt64(json["schemaVersion"], schemaVersion) ||
             (schemaVersion != 1 && schemaVersion != 2)))
        {
            result.Valid = false;
            return result;
        }

        std::unordered_set<uint64_t> slotIds;
        for (const auto& slotJson : json["slots"])
        {
            XJSceneScriptSlotData slot;
            slot.SlotId = ReadUUID(slotJson, "slotId");
            slot.Enabled = JsonReadBoolOr(slotJson, "enabled", true);
            slot.Script = XJAssetRef::FromUri(
                JsonReadStringOr(slotJson, "script"), XJAssetType::Script);

            const uint64_t slotId = static_cast<uint64_t>(slot.SlotId);
            if (!slotJson.is_object() || slotId == 0 || !slot.Script.IsValid() ||
                !slotIds.insert(slotId).second)
            {
                result.Valid = false;
            }

            
            if (slotJson.contains("overrides") && slotJson["overrides"].is_array())
            {
                for (const auto& overrideJson : slotJson["overrides"])
                {
                    const uint64_t fieldId = JsonReadUInt64Or(overrideJson, "fieldId", 0);
                    const auto value = overrideJson.contains("value")
                        ? DeserializeScriptValue(overrideJson["value"], schemaVersion >= 2)
                        : std::nullopt;
                    if (fieldId == 0 || !value || !slot.FieldOverrides.emplace(fieldId, *value).second)
                    {
                        result.Valid = false;
                        continue;
                    }
                }
            }
            else if (slotJson.contains("overrides"))
            {
                result.Valid = false;
            }

            
            result.Slots.push_back(std::move(slot));
        }
        return result;
    }

    static XJSceneEntityData DeserializeEntity(const nlohmann::json& j)
    {
        XJSceneEntityData e;
        e.UUID = ReadUUID(j, "uuid");
        e.Type = JsonReadStringOr(j, "type", std::string{"Entity"});
        e.Name = JsonReadStringOr(j, "name");
        e.ActiveSelf = JsonReadBoolOr(j, "active", true);

        if (j.contains("parent") && !j["parent"].is_null())
            e.Parent = XJUUID(ReadUInt64(j, "parent", 0));

        if (j.contains("children") && j["children"].is_array())
        {
            for (const auto& child : j["children"])
            {
                uint64_t childId = 0;
                if (JsonReadUInt64(child, childId))
                    e.Children.push_back(XJUUID(childId));
            }
        }

        if (!j.contains("components") || !j["components"].is_object())
            return e;

        const auto& components = j["components"];

        if (auto it = components.find("physicsJoint"); it != components.end())
            e.Joint = DeserializeJoint(*it);

        if (components.contains("transform"))
        {
            e.HasTransform = true;
            e.Transform = DeserializeTransform(components["transform"]);
        }

        if (components.contains("meshRenderer") && !components.contains("modelInstance"))
        {
            e.HasMeshRenderer = true;
            e.MeshRenderer = DeserializeMeshRenderer(components["meshRenderer"]);
        }

        if (const auto it = components.find("modelInstance"); it != components.end())
        {
            const XJAssetRef ref = XJAssetRef::FromUri(
                JsonReadStringOr(*it, "model"), XJAssetType::Model);
            
            if (!IsPersistentModelRef(ref))
                throw std::invalid_argument("invalid modelInstance.model");
            
            e.ModelInstance = XJSceneModelInstanceData{ReadUUID(*it, "uuid"), ref};
            if (it->contains("material"))
            {
                auto material = XJAssetRef::FromUri(JsonReadStringOr(*it, "material"), XJAssetType::Material);
                if (!material.IsValid() || XJAsset::IsRuntimeHandle(material.Handle))
                    throw std::invalid_argument("invalid modelInstance.material");
                e.ModelInstance->Material = material;
            }
        }

        if (components.contains("camera"))
        {
            e.HasCamera = true;
            e.Camera = DeserializeCamera(components["camera"]);
        }

        if (components.contains("light"))
        {
            e.HasLight = true;
            e.Light = DeserializeLight(components["light"]);
        }

        if (components.contains("script"))
        {
            e.HasScript = true;
            e.Script = DeserializeScript(components["script"]);
        }

        // 旧场景没有这两个 key，contains 为 false，Has* 保持 false。
        if (components.contains("characterController"))
        {
            const auto& j = components["characterController"];
            auto& c = e.CharacterController;
            e.HasCharacterController = true;
            e.CharacterControllerUUID = ReadUUID(j, "uuid");
            c.Radius = JsonReadFloatOr(j, "radius", c.Radius);
            c.HalfHeight = JsonReadFloatOr(j, "halfHeight", c.HalfHeight);
            c.MaxSlopeAngleDegrees = JsonReadFloatOr(j, "maxSlopeAngleDegrees", c.MaxSlopeAngleDegrees);
            c.StepHeight = JsonReadFloatOr(j, "stepHeight", c.StepHeight);
            c.SnapToGroundDistance = JsonReadFloatOr(j, "snapToGroundDistance", c.SnapToGroundDistance);
            c.GravityFactor = JsonReadFloatOr(j, "gravityFactor", c.GravityFactor);
            c.Enabled = JsonReadBoolOr(j, "enabled", c.Enabled);
        }
        if (components.contains("rigidBody"))
        {
            e.HasRigidBody = true;
            e.RigidBody = DeserializeRigidBody(components["rigidBody"]);
        }

        if (components.contains("collider"))
        {
            e.HasCollider = true;
            e.Collider = DeserializeCollider(components["collider"]);
        }

        return e;
    }

    static bool MigrateLegacyCameras(XJSceneAsset& asset)
    {
        if (std::none_of(asset.Entities.begin(), asset.Entities.end(),
            [](const auto& data) { return data.HasCamera && data.HasTransform; })) return true;

        // v2/v3 的相机不继承父级，并把 rot.x/y 解释成 yaw/pitch。
        // 在临时 ECS 中先还原新父链，再将旧世界姿态换算成新 Local。
        // 普通物体保留 Local；它们从 v4 开始真正继承父级。
        XJScene scene;
        std::unordered_map<XJUUID, XJEntity*> entities;
        for (const auto& data : asset.Entities)
        {
            auto* entity = XJEntityFactory::CreateWithUUID(scene, data.UUID, data.Name);
            if (!entity) return false;
            entity->SetActiveSelf(data.ActiveSelf);
            entities.emplace(data.UUID, entity);
            if (data.HasTransform &&
                entity->AddComponent<XJTransformComponent>().SetLocalTRSEuler(
                    glm::dvec3{data.Transform.Position}, glm::dvec3{data.Transform.Rotation},
                    glm::dvec3{data.Transform.Scale}) != XJTransformStatus::Success)
                return false;
        }
        for (const auto& data : asset.Entities)
        {
            if (data.Parent == 0) continue;
            const auto parent = entities.find(data.Parent);
            if (parent == entities.end()) return false;
            parent->second->XJAddChild(entities.at(data.UUID));
            if (entities.at(data.UUID)->XJGetParent() != parent->second) return false;
        }
        std::vector<std::pair<size_t, XJSceneEntityData*>> ordered;
        for (auto& data : asset.Entities)
        {
            if (!data.HasCamera || !data.HasTransform) continue;
            size_t depth = 0;
            for (auto* node = entities.at(data.UUID)->XJGetParent(); node; node = node->XJGetParent()) ++depth;
            ordered.emplace_back(depth, &data);
        }
        std::sort(ordered.begin(), ordered.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        for (const auto& [depth, data] : ordered)
        {
            auto& transform = entities.at(data->UUID)->GetComponent<XJTransformComponent>();
            const glm::vec3 outward = CameraMath::BuildForwardFromYawPitch(
                std::remainder(data->Transform.Rotation.x, 360.0f), data->Transform.Rotation.y);
            const glm::vec3 forward = data->Camera.Orbit ? -outward : outward;
            const glm::dvec3 position = data->Camera.Orbit
                ? glm::dvec3{data->Camera.Target} + glm::dvec3{outward} * static_cast<double>(data->Camera.Radius)
                : glm::dvec3{data->Transform.Position};
            if (transform.TrySetWorldPose(position, CameraMath::RotationFromForward(forward)) !=
                XJTransformStatus::Success)
            {
                spdlog::error("Legacy camera migration failed: parent cannot represent pose, entity={}",
                              static_cast<uint64_t>(data->UUID));
                return false;
            }
            data->Transform.Position = transform.GetLocalPosition();
            data->Transform.Rotation = transform.GetLocalEulerAngles();
        }
        return true;
    }

    bool XJSceneAssetSerializer::SaveToFile(const XJSceneAsset& sceneAsset, const std::filesystem::path& path)
    {
        if (!sceneAsset.ValidateJoints())
            return false;

        for (const auto& entity : sceneAsset.Entities)
        {
            if (entity.ModelInstance && (!entity.HasTransform || !IsPersistentModelRef(entity.ModelInstance->Model)))
            {
                spdlog::error("Scene save: invalid model instance on entity {}",
                              static_cast<uint64_t>(entity.UUID));
                return false;
            }

            if (entity.HasScript && !IsScriptDataSerializable(entity.Script))
                return false;
        }

        nlohmann::json root;
        root["version"] = 5;
        root["asset"] = {
            {"handle", std::to_string(sceneAsset.mHandle)},
            {"type", "Scene"},
            {"name", sceneAsset.mName}
        };

        root["objects"] = nlohmann::json::array();
        for (const auto& e : sceneAsset.Entities)
            root["objects"].push_back(SerializeEntity(e));

        

        return WriteJsonFileAtomic(path, root);
    }

    std::shared_ptr<XJSceneAsset> XJSceneAssetSerializer::LoadFromFile(const std::filesystem::path& path)
    {
        std::ifstream in(path);
        if (!in)
            return nullptr;
        
        nlohmann::json j;
        try
        {
            j = nlohmann::json::parse(in);
        }
        catch (const nlohmann::json::exception&)
        {
            return nullptr;
        }
    
        const int version = JsonReadIntOr(j, "version", 0);
        if (version != 2 && version != 3 && version != 4 && version != 5)
            return nullptr;
    
        auto asset = std::make_shared<XJSceneAsset>();
        if (j.contains("asset"))
        {
            asset->mHandle = ReadUInt64(j["asset"], "handle", 0);
            asset->mName = JsonReadStringOr(j["asset"], "name");
        }
    
        if (!j.contains("objects") || !j["objects"].is_array())
            return asset;
    
        try
        {
            for (const auto& objectJson : j["objects"])
            {
                if (!objectJson.is_object() || JsonReadStringOr(objectJson, "type") != "Entity")
                    continue;
            
                auto entity = DeserializeEntity(objectJson);

                if (entity.ModelInstance && !entity.HasTransform)
                    throw std::invalid_argument("model instance has no Transform");

                asset->Entities.push_back(std::move(entity));
            }
        }
        catch (const std::exception& e)
        {
            spdlog::error("Scene load failed '{}': {}", path.string(), e.what());
            
            return nullptr;
        }

        if (version < 4 && !MigrateLegacyCameras(*asset))
            return nullptr;

        if (!asset->ValidateJoints())
            return nullptr;

        return asset;
    }

    std::shared_ptr<XJSceneAsset> XJSceneAssetSerializer::BuildFromScene(const XJScene& scene, bool activeOnly)
    {
       
        auto asset = std::make_shared<XJSceneAsset>();

        for (const auto& [enttEntity, entityPtr] : scene.GetEntities())
        {
            if (!entityPtr)
                continue;
        
            const XJEntity& entity = *entityPtr;
            if (IsGeneratedModelNode(&entity))
                continue;           

            // 持久实体不能挂在生成节点上，否则它的 Parent 指向不会落盘的 UUID。
            if (IsGeneratedModelNode(entity.XJGetParent()))
            {
                spdlog::error("Scene snapshot: entity {} has a generated model node as parent",
                              static_cast<uint64_t>(entity.XJGetUUID()));
                return nullptr;
            }

            if (activeOnly && !entity.IsActiveInHierarchy()) continue;
        

            // 不保存 editor preview camera。
            if (entity.XJGetUUID() == XJUUID(XJ_PREVIEW_CAMERA_UUID))
                continue;
        
            XJSceneEntityData data = BuildEntityData(entity);
            if (activeOnly)
            {
                if (data.Joint && data.Joint->Settings.OtherEntity != 0)
                {
                    const auto* target = scene.FindEntityByUUID(data.Joint->Settings.OtherEntity);
                    if (target && !target->IsActiveInHierarchy())
                        data.Joint->Settings.OtherEntity = XJUUID{0};
                }
                data.Children.clear();
                for (const auto* child : entity.XJGetChildren())
                {
                    if (child && child->IsActiveSelf() && !IsGeneratedModelNode(child) &&
                        child->XJGetUUID() != XJUUID(XJ_PREVIEW_CAMERA_UUID))
                        data.Children.push_back(child->XJGetUUID());
                }
            }
            asset->Entities.push_back(data);
        }
    
        return asset;
    }

    std::shared_ptr<XJSceneAsset> XJSceneAssetSerializer::BuildPrefab(const XJEntity& root)
    {
        if (!root.IsValid() || IsGeneratedModelNode(&root) || root.XJGetUUID() == XJ_PREVIEW_CAMERA_UUID)
            return nullptr;

        auto asset = std::make_shared<XJSceneAsset>();
        asset->mName = root.XJGetName();
        std::vector<const XJEntity*> pending{&root};
        while (!pending.empty())
        {
            const auto* entity = pending.back();
            pending.pop_back();
            auto& data = asset->Entities.emplace_back(BuildEntityData(*entity));
            if (entity == &root)
                data.Parent = 0;

            // 模型内部节点由模型资产重建，不能再作为普通子实体落盘。
            std::erase(data.Children, XJUUID{XJ_PREVIEW_CAMERA_UUID});
            const auto& children = entity->XJGetChildren();
            for (auto it = children.rbegin(); it != children.rend(); ++it)
            {
                auto* child = dynamic_cast<const XJEntity*>(*it);
                if (child && !IsGeneratedModelNode(child) && child->XJGetUUID() != XJ_PREVIEW_CAMERA_UUID)
                    pending.push_back(child);
            }
        }

        // 外部实体不会随模板复制，跨子树的关节必须先解除。
        return asset->ValidateJoints() ? asset : nullptr;
    }

    XJSceneEntityData XJSceneAssetSerializer::BuildEntityData(const XJEntity& entity)
    {
        XJSceneEntityData data;
        data.UUID = entity.XJGetUUID();
        data.Type = "Entity";
        data.Name = entity.XJGetName();
        data.ActiveSelf = entity.IsActiveSelf();

        if (entity.HasParent())
            data.Parent = entity.XJGetParent()->XJGetUUID();

        for (const auto* child : entity.XJGetChildren())
        {
            if (child && !IsGeneratedModelNode(child))
                data.Children.push_back(child->XJGetUUID());
        }
        
        if (entity.HasComponent<XJModelInstanceComponent>())
        {
            const auto& component = entity.GetComponent<XJModelInstanceComponent>();
            data.ModelInstance = XJSceneModelInstanceData{
                component.XJGetUUID(), component.Model, component.Material
            };
        }

        if (entity.HasComponent<XJTransformComponent>())
        {
            auto& t = entity.GetComponent<XJTransformComponent>();
            data.HasTransform = true;
            data.Transform.UUID = t.XJGetUUID();
            data.Transform.Position = t.GetLocalPosition();
            data.Transform.Rotation = t.GetLocalEulerAngles();
            data.Transform.Scale = t.GetLocalScale();
        }

        if (!data.ModelInstance && entity.HasComponent<XJMeshAssetRefComponent>())
        {
            auto& mr = entity.GetComponent<XJMeshAssetRefComponent>();
            data.HasMeshRenderer = true;
            data.MeshRenderer.UUID = mr.XJGetUUID();
            data.MeshRenderer.Mesh = mr.Mesh;
        }

        if (!data.ModelInstance && entity.HasComponent<XJMaterialAssetRefComponent>())
        {
            data.HasMeshRenderer = true;
            data.MeshRenderer.Materials = entity.GetComponent<XJMaterialAssetRefComponent>().Materials;
        }

        if (entity.HasComponent<XJCameraComponent>())
        {
            auto& c = entity.GetComponent<XJCameraComponent>();
            data.HasCamera = true;
            data.Camera.UUID = c.XJGetUUID();
            data.Camera.Enabled = c.XJGetEnabled();
            data.Camera.Fov = c.XJGetFov();
            data.Camera.NearClip = c.XJGetNear();
            data.Camera.FarClip = c.XJGetFar();
            data.Camera.Orbit = c.XJGetCameraMode() == CameraMode::Orbit;
            data.Camera.Target = c.XJGetTarget();
            data.Camera.Radius = c.XJGetRadius();
        }

        if(entity.HasComponent<XJLightComponent>())
        {
            auto& l = entity.GetComponent<XJLightComponent>();
            data.HasLight = true;
            data.Light.UUID = l.XJGetUUID();
            data.Light.Enabled = l.XJGetEnable();
            data.Light.Type = static_cast<int>(l.XJGetLightType());
            data.Light.Color = l.XJGetColor();
            data.Light.Intensity = l.XJGetIntensity();
            data.Light.Range = l.XJGetRange();
            data.Light.InnerAngleDegrees = l.XJGetInnerAngleDegrees();
            data.Light.OuterAngleDegrees = l.XJGetOuterAngleDegrees();
        }

        if (entity.HasComponent<XJScriptComponent>())
        {
            const auto& component = entity.GetComponent<XJScriptComponent>();
        
            data.HasScript = true;
            data.Script.UUID = component.XJGetUUID();
        
            for (const auto& slot : component.GetSlots())
            {
                XJSceneScriptSlotData item;
                item.SlotId = slot.SlotId;
                item.Enabled = slot.Enabled;
                item.Script = slot.Script;
                item.FieldOverrides = slot.FieldOverrides;
            
                data.Script.Slots.push_back(std::move(item));
            }
        }

        if (entity.HasComponent<XJCharacterControllerComponent>())
        {
            const auto& c = entity.GetComponent<XJCharacterControllerComponent>();
            data.HasCharacterController = true;
            data.CharacterControllerUUID = c.XJGetUUID();
            data.CharacterController = c;
        }
        if (entity.HasComponent<XJRigidBodyComponent>())
        {
            const auto& rb = entity.GetComponent<XJRigidBodyComponent>();

            data.HasRigidBody = true;
            data.RigidBody.UUID = rb.XJGetUUID();
            data.RigidBody.MotionType = static_cast<int>(rb.MotionType);
            data.RigidBody.Mass = rb.Mass;
            data.RigidBody.LinearDamping = rb.LinearDamping;
            data.RigidBody.AngularDamping = rb.AngularDamping;
            data.RigidBody.GravityFactor = rb.GravityFactor;
            data.RigidBody.AllowSleep = rb.AllowSleep;
            data.RigidBody.ContinuousCollision = rb.ContinuousCollision;
            data.RigidBody.Friction = rb.Friction;
            data.RigidBody.Restitution = rb.Restitution;
            data.RigidBody.LockLinearX = rb.LockLinearX;
            data.RigidBody.LockLinearY = rb.LockLinearY;
            data.RigidBody.LockLinearZ = rb.LockLinearZ;
            data.RigidBody.LockAngularX = rb.LockAngularX;
            data.RigidBody.LockAngularY = rb.LockAngularY;
            data.RigidBody.LockAngularZ = rb.LockAngularZ;
            data.RigidBody.Enabled = rb.Enabled;
        }

        if (entity.HasComponent<XJColliderComponent>())
        {
            const auto& collider = entity.GetComponent<XJColliderComponent>();

            data.HasCollider = true;
            data.Collider.UUID = collider.XJGetUUID();
            data.Collider.LayerId = collider.LayerId;
            data.Collider.Shapes.reserve(collider.Shapes.size());

            for (const auto& shape : collider.Shapes)
            {
                XJSceneColliderShapeData shapeData;
                shapeData.ShapeId = shape.ShapeId;
                shapeData.Type = static_cast<int>(shape.Type);
                shapeData.LocalPosition = shape.LocalPosition;
                shapeData.LocalEuler = shape.LocalEulerDegrees;
                shapeData.Size = shape.Size;
                shapeData.Radius = shape.Radius;
                shapeData.HalfHeight = shape.HalfHeight;
                shapeData.IsSensor = shape.IsSensor;
                shapeData.UseRenderMesh = shape.bUseRenderMesh;
                shapeData.MaxHullPoints = shape.MaxHullPoints;

                data.Collider.Shapes.push_back(shapeData);
            }
        }

        if (entity.HasComponent<XJPhysicsJointComponent>()) 
        {
            const auto& c = entity.GetComponent<XJPhysicsJointComponent>();
            data.Joint = XJSceneJointData{c.XJGetUUID(), c.Settings};
        }


        return data;
    }
}
