#include "Physics/XJPhysicsSystem.h"

#include "ECS/Component/XJColliderComponent.h"
#include "ECS/Component/XJCharacterControllerComponent.h"
#include "ECS/Component/XJRigidBodyComponent.h"
#include "ECS/Component/XJTransformComponent.h"
#include "ECS/Component/XJPhysicsJointComponent.h"
#include "ECS/XJEntity.h"
#include "ECS/XJScene.h"

#include <spdlog/spdlog.h>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>
#include <algorithm>
#include <glm/glm.hpp>

#include <cmath>
#include <cstdlib>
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

    constexpr float kFixedDeltaTime = 1.0f / 60.0f;

    // 给实体加一个 Box 碰撞体
    void AddBoxCollider(XJ::XJEntity& entity, const glm::vec3& halfExtent,
        bool isSensor = false)
    {
        XJ::XJColliderShape shape;
        shape.Type = XJ::XJColliderShapeType::Box;
        shape.Size = halfExtent;
        shape.IsSensor = isSensor;

        auto& collider = entity.AddComponent<XJ::XJColliderComponent>();
        collider.Shapes.push_back(shape);
    }
    void TestJointRebinding()
    {
        using namespace XJ;
        XJScene scene;
        auto* a = scene.CreateEntityWithTransform("Owner");
        auto* b = scene.CreateEntityWithTransform("First");
        auto* c = scene.CreateEntityWithTransform("Second");
        c->GetComponent<XJTransformComponent>().SetLocalPosition({4,0,0});
        for (auto* e : {a, b, c}) AddBoxCollider(*e, glm::vec3(.1f), true);
        auto& body = a->AddComponent<XJRigidBodyComponent>();
        body.MotionType = XJMotionType::Dynamic;
        body.AllowSleep = false;
        auto& first = a->AddComponent<XJPhysicsJointComponent>().Settings;
        first.Type = XJPhysicsJointType::Point;
        first.OtherEntity = b->XJGetUUID();
        XJPhysicsWorldConfig config;
        config.Gravity = {0,0,0};
        XJPhysicsSystem physics(scene, config);
        physics.OnCreate();
        const auto expectAnchor = [&](double x) {
            for (int i = 0; i < 120; ++i) physics.OnFixedUpdate(kFixedDeltaTime);
            glm::dvec3 position;
            Check(a->GetComponent<XJTransformComponent>().ReadWorldPosition(position) == XJTransformStatus::Success &&
                  std::abs(position.x - x) < .05, "joint uses current target and component");
        };
        expectAnchor(0);
        first.OtherEntity = c->XJGetUUID();
        expectAnchor(4);
        a->RemoveComponent<XJPhysicsJointComponent>();
        auto& replacement = a->AddComponent<XJPhysicsJointComponent>().Settings;
        replacement.Type = XJPhysicsJointType::Point;
        replacement.OtherEntity = c->XJGetUUID();
        replacement.LocalAnchorB = {2,0,0};
        expectAnchor(6);
        physics.OnDestroy();
    }

    void TestRotatedDoorHinge() 
    {
        using namespace XJ;
        XJScene scene;
        auto* group = scene.CreateEntityWithTransform("Assembly");
        auto* door = scene.CreateEntityWithTransform("Door");
        auto* frame = scene.CreateEntityWithTransform("Frame");
        group->XJAddChild(door); group->XJAddChild(frame);
        auto& g = group->GetComponent<XJTransformComponent>();
        Check(g.SetLocalTRSEuler({7,3,-2}, {0,0,90}, {1,1,1}) == XJTransformStatus::Success, "rotate assembly");
        door->GetComponent<XJTransformComponent>().SetLocalPosition({1,0,0});
        frame->GetComponent<XJTransformComponent>().SetLocalPosition({-.3,0,0});
        AddBoxCollider(*door, {.92f,.12f,.1f});
        AddBoxCollider(*frame, {.05f,.05f,.05f}); // Collider-only -> static body
        auto& rb = door->AddComponent<XJRigidBodyComponent>();
        rb.MotionType = XJMotionType::Dynamic;
        rb.AllowSleep = false;
        auto& s = door->AddComponent<XJPhysicsJointComponent>().Settings;
        s.OtherEntity = frame->XJGetUUID(); s.Type = XJPhysicsJointType::Hinge;
        s.LocalAnchorA = {-1,0,0}; s.LocalAnchorB = {.3f,0,0};
        s.LocalAxisA = {0,1,0}; s.LocalNormalA = {1,0,0};
        s.LimitMinRadians = 0.f; s.LimitMaxRadians = glm::radians(60.f);

        XJPhysicsWorldConfig cfg;
        cfg.Gravity = {0,0,-9.81}; // 初始力臂为世界 +Y，铰链轴为世界 -X
        XJPhysicsSystem physics(scene, cfg);
        physics.OnCreate();
        const glm::dvec3 pivot{7,3,-2}, initialRadial{0,1,0}, worldAxis{-1,0,0};
        double peak = 0, finalAngle = 0;
        for (int i = 0; i < 240; ++i) {
            physics.OnFixedUpdate(kFixedDeltaTime);
            XJTransformWorldState w;
            Check(door->GetComponent<XJTransformComponent>().EvaluateWorld(w) == XJTransformStatus::Success, "read door pose");
            glm::dvec3 hingePoint{w.Matrix * glm::dvec4(s.LocalAnchorA, 1.0)};
            Check(glm::length(hingePoint - pivot) < .04, "door edge stays at rotated frame pivot");
            glm::dvec3 radial = glm::normalize(glm::dvec3{w.Matrix[3]} - pivot);
            Check(std::abs(glm::dot(radial, worldAxis)) < .04, "rotation stays in the hinge plane");
            finalAngle = std::atan2(glm::dot(worldAxis, glm::cross(initialRadial, radial)), glm::dot(initialRadial, radial));
            peak = std::max(peak, finalAngle);
        }
        Check(physics.GetStatistics().BodyCount == 2, "both door bodies exist");
        Check(peak <= glm::radians(65.0) && finalAngle >= glm::radians(55.0), "door moves and stops near +60 degrees");
        physics.OnDestroy();
    }

    // 静态地面 + 动态箱子，跑 120 步看是否落地
    void TestDynamicBoxFallsOnColliderOnlyGround()
    {
        XJ::XJScene scene;
        XJ::XJPhysicsSystem physics(scene);

        physics.OnCreate();
        Check(physics.GetStatistics().BodyCount == 0, "no bodies before entities");

        // 地面：只有 Collider，应该自动变成 Static
        XJ::XJEntity* ground = scene.CreateEntityWithTransform("Ground");
        Check(ground != nullptr, "ground created");
        AddBoxCollider(*ground, glm::vec3(20.0f, 0.5f, 20.0f));
        ground->GetComponent<XJ::XJTransformComponent>()
            .SetLocalPosition(glm::dvec3(0.0, -0.5, 0.0));

        // 箱子：RigidBody + Collider，Dynamic
        XJ::XJEntity* box = scene.CreateEntityWithTransform("Box");
        Check(box != nullptr, "box created");
        AddBoxCollider(*box, glm::vec3(0.5f));
        auto& rigidBody = box->AddComponent<XJ::XJRigidBodyComponent>();
        rigidBody.MotionType = XJ::XJMotionType::Dynamic;
        rigidBody.Mass = 1.0f;
        box->GetComponent<XJ::XJTransformComponent>()
            .SetLocalPosition(glm::dvec3(0.0, 5.0, 0.0));

        // 让物理系统看到这两个实体
        physics.MarkPhysicsDirty(*ground);
        physics.MarkPhysicsDirty(*box);

        for (int i = 0; i < 120; ++i)
            physics.OnFixedUpdate(kFixedDeltaTime);

        Check(physics.GetStatistics().BodyCount == 2, "two bodies created");

        glm::dvec3 position{};
        Check(box->GetComponent<XJ::XJTransformComponent>()
                      .ReadWorldPosition(position) == XJ::XJTransformStatus::Success,
            "box world position readable");

        Check(std::abs(position.y - 0.5) < 0.1, "box rests on ground");

        physics.OnDestroy();
        Check(physics.GetStatistics().BodyCount == 0, "bodies destroyed");
    }

    // Enabled=false 不创建 Body；改回 true + MarkDirty 后创建
    void TestDisabledRigidBodyCreatesNoBody()
    {
        XJ::XJScene scene;
        XJ::XJPhysicsSystem physics(scene);
        physics.OnCreate();

        XJ::XJEntity* entity = scene.CreateEntityWithTransform("Disabled");
        AddBoxCollider(*entity, glm::vec3(0.5f));
        auto& rigidBody = entity->AddComponent<XJ::XJRigidBodyComponent>();
        rigidBody.MotionType = XJ::XJMotionType::Dynamic;
        rigidBody.Enabled = false;

        physics.MarkPhysicsDirty(*entity);
        physics.OnFixedUpdate(kFixedDeltaTime);
        Check(physics.GetStatistics().BodyCount == 0, "disabled body not created");

        rigidBody.Enabled = true;
        physics.MarkPhysicsDirty(*entity);
        physics.OnFixedUpdate(kFixedDeltaTime);
        Check(physics.GetStatistics().BodyCount == 1, "enabled body created");

        physics.OnDestroy();
    }

    // RigidBody 没有 Collider -> 不创建，只警告
    void TestRigidBodyWithoutColliderIsIgnored()
    {
        XJ::XJScene scene;
        XJ::XJPhysicsSystem physics(scene);
        physics.OnCreate();

        XJ::XJEntity* entity = scene.CreateEntityWithTransform("NoCollider");
        auto& rigidBody = entity->AddComponent<XJ::XJRigidBodyComponent>();
        rigidBody.MotionType = XJ::XJMotionType::Dynamic;

        physics.MarkPhysicsDirty(*entity);
        physics.OnFixedUpdate(kFixedDeltaTime);

        Check(physics.GetStatistics().BodyCount == 0, "body without collider ignored");

        physics.OnDestroy();
    }

    // 混合 sensor 标志 -> 拒绝创建
    void TestMixedSensorFlagsRejected()
    {
        XJ::XJScene scene;
        XJ::XJPhysicsSystem physics(scene);
        physics.OnCreate();

        XJ::XJEntity* entity = scene.CreateEntityWithTransform("Mixed");
        auto& collider = entity->AddComponent<XJ::XJColliderComponent>();

        XJ::XJColliderShape normal;
        normal.Type = XJ::XJColliderShapeType::Box;
        normal.Size = glm::vec3(0.5f);
        normal.IsSensor = false;
        collider.Shapes.push_back(normal);

        XJ::XJColliderShape sensor = normal;
        sensor.IsSensor = true;
        collider.Shapes.push_back(sensor);

        physics.MarkPhysicsDirty(*entity);
        physics.OnFixedUpdate(kFixedDeltaTime);

        Check(physics.GetStatistics().BodyCount == 0, "mixed sensor flags rejected");

        physics.OnDestroy();
    }

    // 六轴全锁 -> 拒绝创建
    void TestAllAxesLockedRejected()
    {
        XJ::XJScene scene;
        XJ::XJPhysicsSystem physics(scene);
        physics.OnCreate();

        XJ::XJEntity* entity = scene.CreateEntityWithTransform("Locked");
        AddBoxCollider(*entity, glm::vec3(0.5f));

        auto& rigidBody = entity->AddComponent<XJ::XJRigidBodyComponent>();
        rigidBody.MotionType = XJ::XJMotionType::Dynamic;
        rigidBody.LockLinearX = true;
        rigidBody.LockLinearY = true;
        rigidBody.LockLinearZ = true;
        rigidBody.LockAngularX = true;
        rigidBody.LockAngularY = true;
        rigidBody.LockAngularZ = true;

        physics.MarkPhysicsDirty(*entity);
        physics.OnFixedUpdate(kFixedDeltaTime);

        Check(physics.GetStatistics().BodyCount == 0, "all axes locked rejected");

        physics.OnDestroy();
    }

    // 传送请求在下一个 fixed step 生效
    void TestTeleportApplied()
    {
        XJ::XJScene scene;
        XJ::XJPhysicsSystem physics(scene);
        physics.OnCreate();

        XJ::XJEntity* entity = scene.CreateEntityWithTransform("Teleporting");
        AddBoxCollider(*entity, glm::vec3(0.5f));
        auto& rigidBody = entity->AddComponent<XJ::XJRigidBodyComponent>();
        rigidBody.MotionType = XJ::XJMotionType::Dynamic;
        rigidBody.GravityFactor = 0.0f;   // 关掉重力，位置才稳定

        physics.MarkPhysicsDirty(*entity);
        physics.OnFixedUpdate(kFixedDeltaTime);

        Check(physics.RequestTeleport(*entity, glm::dvec3(3.0, 7.0, 0.0),
                  glm::dquat(1.0, 0.0, 0.0, 0.0)),
            "teleport queued");

        physics.OnFixedUpdate(kFixedDeltaTime);

        glm::dvec3 position{};
        entity->GetComponent<XJ::XJTransformComponent>().ReadWorldPosition(position);
        Check(std::abs(position.y - 7.0) < 0.1, "teleport applied");

        physics.OnDestroy();
    }

    // 实体销毁后 Body 必须被移除
    void TestEntityDestroyRemovesBody()
    {
        XJ::XJScene scene;
        XJ::XJPhysicsSystem physics(scene);
        physics.OnCreate();

        XJ::XJEntity* entity = scene.CreateEntityWithTransform("Doomed");
        AddBoxCollider(*entity, glm::vec3(0.5f));
        auto& rigidBody = entity->AddComponent<XJ::XJRigidBodyComponent>();
        rigidBody.MotionType = XJ::XJMotionType::Dynamic;

        physics.MarkPhysicsDirty(*entity);
        physics.OnFixedUpdate(kFixedDeltaTime);
        Check(physics.GetStatistics().BodyCount == 1, "body created");

        scene.DestroyEntity(entity);
        physics.OnFixedUpdate(kFixedDeltaTime);

        Check(physics.GetStatistics().BodyCount == 0, "body removed after destroy");

        physics.OnDestroy();
    }

    // 重复 Play/Stop 不应泄漏
    void TestRepeatedCreateDestroy()
    {
        for (int round = 0; round < 5; ++round)
        {
            XJ::XJScene scene;
            XJ::XJPhysicsSystem physics(scene);
            physics.OnCreate();

            XJ::XJEntity* entity = scene.CreateEntityWithTransform("Box");
            AddBoxCollider(*entity, glm::vec3(0.5f));
            auto& rigidBody = entity->AddComponent<XJ::XJRigidBodyComponent>();
            rigidBody.MotionType = XJ::XJMotionType::Dynamic;

            physics.MarkPhysicsDirty(*entity);
            for (int i = 0; i < 10; ++i)
                physics.OnFixedUpdate(kFixedDeltaTime);

            Check(physics.GetStatistics().BodyCount == 1, "body exists on every round");
            physics.OnDestroy();
        }
    }
}

int main()
{
    {
        XJ::XJScene scene;
        auto* player=scene.CreateEntityWithTransform("PreviewPlayer");
        AddBoxCollider(*player,glm::vec3(10));
        auto& character=player->AddComponent<XJ::XJCharacterControllerComponent>();
        XJ::XJPhysicsDebugFrame frame;
        XJ::XJPhysicsSystem::BuildPreviewWire(scene,frame);
        Check(!frame.Lines.empty(),"character wireframe available without Play");
        for (const auto& line:frame.Lines)
            Check(std::abs(line.A.x)<1 && std::abs(line.B.x)<1,"inactive collider omitted from preview");
        character.Enabled=false;
        XJ::XJPhysicsSystem::BuildPreviewWire(scene,frame);
        Check(frame.Lines.empty(),"disabled character clears previous preview");
    }
    TestDynamicBoxFallsOnColliderOnlyGround();
    TestDisabledRigidBodyCreatesNoBody();
    TestRigidBodyWithoutColliderIsIgnored();
    TestMixedSensorFlagsRejected();
    TestAllAxesLockedRejected();
    TestTeleportApplied();
    TestEntityDestroyRemovesBody();
    TestRepeatedCreateDestroy();
    TestRotatedDoorHinge();
    TestJointRebinding();

    spdlog::info("XJPhysicsSystemTests passed");
    return EXIT_SUCCESS;
}
