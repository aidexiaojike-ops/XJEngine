#include "Asset/Instantiation/XJSceneInstantiator.h"
#include "Asset/Serialization/XJSceneAssetSerializer.h"
#include "Asset/XJSceneAsset.h"

#include "ECS/Component/XJColliderComponent.h"
#include "ECS/Component/XJCharacterControllerComponent.h"
#include "ECS/Component/XJRigidBodyComponent.h"
#include "ECS/Component/XJTransformComponent.h"
#include "ECS/XJEntity.h"
#include "ECS/XJScene.h"

#include "ECS/Component/XJPhysicsJointComponent.h"
#include <algorithm> 
#include <glm/trigonometric.hpp>

#include <spdlog/spdlog.h>

#include <glm/glm.hpp>

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string_view>

namespace
{
    void Check(bool condition, std::string_view message)
    {
        if (!condition)
        {
            spdlog::error("FAILED: {}", message);
            std::exit(EXIT_FAILURE);
        }
    }

    std::filesystem::path TempScenePath(const char* fileName)
    {
        return std::filesystem::temp_directory_path() / fileName;
    }

    // 造一个带物理组件的场景
    XJ::XJSceneAsset BuildPhysicsScene()
    {
        XJ::XJScene scene;

        XJ::XJEntity* ground = scene.CreateEntityWithTransform("Ground");
        ground->GetComponent<XJ::XJTransformComponent>()
            .SetLocalPosition(glm::dvec3(0.0, -0.5, 0.0));

        auto& groundCollider = ground->AddComponent<XJ::XJColliderComponent>();
        XJ::XJColliderShape groundShape;
        groundShape.ShapeId = 1;
        groundShape.Type = XJ::XJColliderShapeType::Box;
        groundShape.Size = glm::vec3(20.0f, 0.5f, 20.0f);
        groundCollider.Shapes.push_back(groundShape);

        XJ::XJEntity* box = scene.CreateEntityWithTransform("Box");
        box->GetComponent<XJ::XJTransformComponent>()
            .SetLocalPosition(glm::dvec3(0.0, 5.0, 0.0));

        auto& boxCollider = box->AddComponent<XJ::XJColliderComponent>();
        XJ::XJColliderShape boxShape;
        boxShape.ShapeId = 7;
        boxShape.Type = XJ::XJColliderShapeType::ConvexHull;
        boxShape.LocalPosition = glm::vec3(0.0f, 0.25f, 0.0f);
        boxShape.LocalEulerDegrees = glm::vec3(0.0f, 45.0f, 0.0f);
        boxShape.Size = glm::vec3(0.5f);
        boxShape.Radius = 0.4f;
        boxShape.HalfHeight = 0.75f;
        boxShape.IsSensor = true;
        boxShape.bUseRenderMesh = true;
        boxShape.MaxHullPoints = 73;
        boxCollider.Shapes.push_back(boxShape);

        auto& rb = box->AddComponent<XJ::XJRigidBodyComponent>();
        rb.MotionType = XJ::XJMotionType::Kinematic;
        rb.Mass = 3.5f;
        rb.LinearDamping = 0.11f;
        rb.AngularDamping = 0.22f;
        rb.GravityFactor = 0.5f;
        rb.AllowSleep = false;
        rb.ContinuousCollision = true;
        rb.Friction = 0.77f;
        rb.Restitution = 0.33f;
        rb.LockLinearX = true;
        rb.LockAngularZ = true;
        rb.Enabled = false;

        auto& character = scene.CreateEntityWithTransform("Player")
            ->AddComponent<XJ::XJCharacterControllerComponent>();
        character.Radius = 0.45f;
        character.HalfHeight = 0.75f;
        character.MaxSlopeAngleDegrees = 32.0f;
        character.StepHeight = 0.18f;
        character.SnapToGroundDistance = 0.24f;
        character.GravityFactor = 0.7f;
        character.Enabled = false;
        character.DesiredVelocityX = 4.0f;

        return *XJ::XJSceneAssetSerializer::BuildFromScene(scene);
    }

    void TestRoundTrip()
    {
        const XJ::XJSceneAsset source = BuildPhysicsScene();

        const std::filesystem::path path = TempScenePath("xj_physics_roundtrip.xjscene");
        Check(XJ::XJSceneAssetSerializer::SaveToFile(source, path), "scene saved");

        auto loaded = XJ::XJSceneAssetSerializer::LoadFromFile(path);
        Check(loaded != nullptr, "scene loaded");
        Check(loaded->Entities.size() == source.Entities.size(), "entity count preserved");

        // 找到 Box 实体，逐字段比对
        const XJ::XJSceneEntityData* boxData = nullptr;
        for (const auto& entity : loaded->Entities)
        {
            if (entity.Name == "Box")
            {
                boxData = &entity;
                break;
            }
        }

        Check(boxData != nullptr, "box entity found");
        Check(boxData->HasRigidBody, "rigid body flag preserved");
        Check(boxData->HasCollider, "collider flag preserved");

        Check(boxData->RigidBody.MotionType == 1, "motion type preserved");
        Check(std::abs(boxData->RigidBody.Mass - 3.5f) < 1.0e-5f, "mass preserved");
        Check(std::abs(boxData->RigidBody.LinearDamping - 0.11f) < 1.0e-5f, "linear damping");
        Check(std::abs(boxData->RigidBody.AngularDamping - 0.22f) < 1.0e-5f, "angular damping");
        Check(std::abs(boxData->RigidBody.GravityFactor - 0.5f) < 1.0e-5f, "gravity factor");
        Check(!boxData->RigidBody.AllowSleep, "allow sleep preserved");
        Check(boxData->RigidBody.ContinuousCollision, "ccd preserved");
        Check(std::abs(boxData->RigidBody.Friction - 0.77f) < 1.0e-5f, "friction preserved");
        Check(std::abs(boxData->RigidBody.Restitution - 0.33f) < 1.0e-5f, "restitution");
        Check(boxData->RigidBody.LockLinearX, "lock linear x preserved");
        Check(!boxData->RigidBody.LockLinearY, "lock linear y preserved");
        Check(boxData->RigidBody.LockAngularZ, "lock angular z preserved");
        Check(!boxData->RigidBody.Enabled, "enabled preserved");

        Check(boxData->Collider.Shapes.size() == 1, "shape count preserved");
        const auto& shape = boxData->Collider.Shapes.front();
        Check(shape.ShapeId == 7, "shape id preserved");
        Check(shape.Type == static_cast<int>(XJ::XJColliderShapeType::ConvexHull), "shape type preserved");
        Check(std::abs(shape.LocalPosition.y - 0.25f) < 1.0e-5f, "shape local pos");
        Check(std::abs(shape.LocalEuler.y - 45.0f) < 1.0e-5f, "shape local euler");
        Check(std::abs(shape.Radius - 0.4f) < 1.0e-5f, "shape radius");
        Check(std::abs(shape.HalfHeight - 0.75f) < 1.0e-5f, "shape half height");
        Check(shape.IsSensor, "shape sensor flag");

        // 再实例化一次，确认组件回来了
        XJ::XJScene restored;
        XJ::XJSceneInstantiateContext context;
        Check(XJ::XJSceneInstantiator::Instantiate(*loaded, restored, &context),
            "scene instantiated");

        XJ::XJEntity* restoredBox = nullptr;
        for (const auto& pair : restored.GetEntities())
        {
            if (pair.second && pair.second->XJGetName() == "Box")
            {
                restoredBox = pair.second.get();
                break;
            }
        }

        Check(restoredBox != nullptr, "restored box found");
        bool foundCharacter = false;
        for (const auto& entity : source.Entities)
        {
            if (entity.Name != "Player") continue;
            auto* player = restored.FindEntityByUUID(entity.UUID);
            Check(player && player->HasComponent<XJ::XJCharacterControllerComponent>(), "restored character");
            const auto& c = player->GetComponent<XJ::XJCharacterControllerComponent>();
            Check(c.XJGetUUID() == entity.CharacterControllerUUID, "character UUID preserved");
            Check(c.Radius == 0.45f && c.HalfHeight == 0.75f && c.MaxSlopeAngleDegrees == 32.0f &&
                c.StepHeight == 0.18f && c.SnapToGroundDistance == 0.24f && c.GravityFactor == 0.7f &&
                !c.Enabled, "character configuration preserved");
            Check(c.DesiredVelocityX == 0, "runtime movement is not serialized");
            foundCharacter = true;
        }
        Check(foundCharacter, "player captured in asset");
        Check(restoredBox->HasComponent<XJ::XJRigidBodyComponent>(), "rigid body restored");
        Check(restoredBox->HasComponent<XJ::XJColliderComponent>(), "collider restored");

        const auto& restoredBody = restoredBox->GetComponent<XJ::XJRigidBodyComponent>();
        Check(restoredBody.MotionType == XJ::XJMotionType::Kinematic, "restored motion type");
        Check(std::abs(restoredBody.Mass - 3.5f) < 1.0e-5f, "restored mass");
        Check(!restoredBody.Enabled, "restored enabled flag");

        const auto& restoredCollider =
            restoredBox->GetComponent<XJ::XJColliderComponent>();
        Check(restoredCollider.Shapes.size() == 1, "restored shape count");
        Check(restoredCollider.Shapes.front().bUseRenderMesh && restoredCollider.Shapes.front().MaxHullPoints == 73,
            "render mesh settings survive save, load and instantiation");
        Check(restoredCollider.Shapes.front().Type == XJ::XJColliderShapeType::ConvexHull,
            "restored shape type");

        std::error_code removeError;
        std::filesystem::remove(path, removeError);
    }

    // 旧场景（完全没有物理字段）必须能正常打开，且不生成物理组件
    void TestLegacySceneWithoutPhysics()
    {
        const std::filesystem::path path = TempScenePath("xj_physics_legacy.xjscene");

        {
            std::ofstream out(path, std::ios::trunc);
            Check(out.is_open(), "legacy scene file created");
            out << R"({
  "version": 4,
  "asset": { "handle": "1", "type": "Scene", "name": "Legacy" },
  "objects": [
    {
      "uuid": "100",
      "type": "Entity",
      "name": "PlainBox",
      "parent": null,
      "children": [],
      "components": {
        "transform": {
          "uuid": "101",
          "type": "TransformComponent",
          "pos": [1.0, 2.0, 3.0],
          "rot": [0.0, 0.0, 0.0],
          "scale": [1.0, 1.0, 1.0]
        }
      }
    }
  ]
})";
        }

        auto loaded = XJ::XJSceneAssetSerializer::LoadFromFile(path);
        Check(loaded != nullptr, "legacy scene loaded");
        Check(loaded->Entities.size() == 1, "legacy entity count");

        const auto& entity = loaded->Entities.front();
        Check(!entity.HasRigidBody, "legacy entity has no rigid body");
        Check(!entity.HasCollider, "legacy entity has no collider");
        Check(!entity.HasCharacterController, "legacy entity has no character controller");
        Check(entity.HasTransform, "legacy transform still present");

        XJ::XJScene restored;
        XJ::XJSceneInstantiateContext context;
        Check(XJ::XJSceneInstantiator::Instantiate(*loaded, restored, &context),
            "legacy scene instantiated");

        Check(restored.GetEntities().size() == 1, "legacy entity instantiated");

        std::error_code removeError;
        std::filesystem::remove(path, removeError);
    }

    // 反复保存/加载/实例化，检查没有状态残留
    void TestRepeatedRoundTrip()
    {
        for (int round = 0; round < 5; ++round)
        {
            const XJ::XJSceneAsset source = BuildPhysicsScene();

            const std::filesystem::path path =
                TempScenePath("xj_physics_repeat.xjscene");

            Check(XJ::XJSceneAssetSerializer::SaveToFile(source, path),
                "repeat save succeeds");

            auto loaded = XJ::XJSceneAssetSerializer::LoadFromFile(path);
            Check(loaded != nullptr, "repeat load succeeds");

            XJ::XJScene restored;
            XJ::XJSceneInstantiateContext context;
            Check(XJ::XJSceneInstantiator::Instantiate(*loaded, restored, &context),
                "repeat instantiate succeeds");

            std::error_code removeError;
            std::filesystem::remove(path, removeError);
        }
    }
    void TestJointRoundTrip() 
    {
        using namespace XJ;
        XJScene edit;
        auto* door = edit.CreateEntityWithUUIDAndTransform(101, "Door");
        auto* frame = edit.CreateEntityWithUUIDAndTransform(202, "Frame");
        auto& joint = door->AddComponent<XJPhysicsJointComponent>();
        const auto componentId = joint.XJGetUUID();
        auto& s = joint.Settings;
        s.Enabled = false; // 禁用也要持久化并验证 UUID
        s.Type = XJPhysicsJointType::Hinge;
        s.OtherEntity = frame->XJGetUUID();
        s.LocalAnchorA = {-1, .2f, 0}; s.LocalAnchorB = {0, .4f, .1f};
        s.LocalAxisA = {0,0,1}; s.LocalNormalA = {0,1,0};
        s.LimitMinRadians = 0; s.LimitMaxRadians = glm::radians(60.f);
        s.MinDistance = .2f; s.MaxDistance = 3.f;   

        frame->SetActiveSelf(false);
        auto play = XJSceneAssetSerializer::BuildFromScene(edit, true);
        XJScene runtime;
        Check(play && XJSceneInstantiator::Instantiate(*play, runtime), "play with inactive target");
        Check(!runtime.FindEntityByUUID(202) && runtime.FindEntityByUUID(101)->GetComponent<XJPhysicsJointComponent>().Settings.OtherEntity == 0,
              "inactive target omitted and disconnected only in play");
        Check(s.OtherEntity == 202, "editor joint unchanged by play snapshot");
        auto snapshot = XJSceneAssetSerializer::BuildFromScene(edit);
        Check(snapshot && snapshot->Entities.size() == 2, "joint snapshot created");
        // GetEntities 本身无序；显式把 B 放到后面，以免测试碰巧通过。
        std::sort(snapshot->Entities.begin(), snapshot->Entities.end(),
            [](const auto& a, const auto& b) { return uint64_t(a.UUID) < uint64_t(b.UUID); });
        const auto path = TempScenePath("xj_joint_roundtrip.xjscene");
        Check(XJSceneAssetSerializer::SaveToFile(*snapshot, path), "joint saved");
        auto loaded = XJSceneAssetSerializer::LoadFromFile(path);
        Check(loaded != nullptr, "joint read from disk");
        XJScene restored;
        Check(XJSceneInstantiator::Instantiate(*loaded, restored), "forward joint instantiated");
        auto* a = restored.FindEntityByUUID(101);
        Check(a && a->HasComponent<XJPhysicsJointComponent>(), "door owns joint");
        const auto& c = a->GetComponent<XJPhysicsJointComponent>();
        const auto& r = c.Settings;
        Check(c.XJGetUUID() == componentId && r.OtherEntity == 202 && restored.FindEntityByUUID(r.OtherEntity),
              "component ID and frame ID survive");
        Check(r.Type == s.Type && !r.Enabled && r.LocalAnchorA == s.LocalAnchorA &&
              r.LocalAnchorB == s.LocalAnchorB && r.LocalAxisA == s.LocalAxisA &&
              r.LocalNormalA == s.LocalNormalA && r.LimitMinRadians == 0 &&
              std::abs(r.LimitMaxRadians - glm::radians(60.f)) < 1e-6f &&
              r.MinDistance == s.MinDistance && r.MaxDistance == s.MaxDistance, "all joint fields survive");    

        auto& target = loaded->FindEntity(101)->Joint->Settings.OtherEntity;
        target = XJUUID{999};
        Check(!XJSceneInstantiator::Instantiate(*loaded, restored) && restored.FindEntityByUUID(101) == a,
              "broken B rejected before replacing old scene");
        target = XJUUID{0};
        Check(XJSceneAssetSerializer::SaveToFile(*loaded, path), "unconnected joint saves");
        auto emptyEnd = XJSceneAssetSerializer::LoadFromFile(path);
        Check(emptyEnd && XJSceneInstantiator::Instantiate(*emptyEnd, restored), "unconnected joint reopens");
        Check(restored.FindEntityByUUID(101)->GetComponent<XJPhysicsJointComponent>().Settings.OtherEntity == 0,
              "unconnected remains unconnected");
        std::filesystem::remove(path);
    }
}

int main()
{
    TestRoundTrip();
    TestJointRoundTrip();
    TestLegacySceneWithoutPhysics();
    TestRepeatedRoundTrip();

    spdlog::info("XJPhysicsSerializationTests passed");
    return EXIT_SUCCESS;
}
