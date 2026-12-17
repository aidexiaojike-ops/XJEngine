#include "Physics/XJPhysicsSystem.h"
#include "Physics/XJPhysicsFactory.h"
#include "Physics/XJPhysicsManager.h"
#include "Physics/XJPhysicsQueryService.h"
#include "ECS/System/XJSystemScheduler.h"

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
    void TestManagerLifetime()
    {
        using namespace XJ;
        XJPhysicsManager manager;
        XJPhysicsBodyDesc desc;
        desc.Shapes.emplace_back();
        desc.MotionType = XJMotionType::Dynamic;
        const XJUUID id{1001};
        Check(manager.Initialize({}) == XJPhysicsResult::Success, "manager initializes");
        Check(manager.CreateBody(id, desc) == XJPhysicsResult::Success, "create body");
        Check(manager.CreateBody(id, desc) == XJPhysicsResult::AlreadyInitialized, "reject duplicate");
        Check(manager.CreateCharacter(id, {}) == XJPhysicsResult::AlreadyInitialized, "body excludes character");
        auto locked = desc;
        locked.LockLinearX = locked.LockLinearY = locked.LockLinearZ = true;
        locked.LockAngularX = locked.LockAngularY = locked.LockAngularZ = true;
        Check(XJPhysicsFactory::ValidateBody(locked) == XJPhysicsResult::InvalidArgument,
            "factory rejects fully locked dynamic bodies");

        XJPhysicsCommand command;
        command.Entity = id;
        command.Position = {42, 0, 0};
        Check(manager.EnqueueCommand(command), "queue teleport");
        manager.RequestDestroy(id);
        manager.RequestDestroy(id);
        Check(!manager.HasBody(id) && !manager.EnqueueCommand(command), "pending body inaccessible");
        Check(manager.GetStatistics().BodyCount == 1, "physical removal deferred");
        manager.FlushPendingChanges();
        Check(manager.GetStatistics().BodyCount == 0 && manager.GetStatistics().PendingTeleports == 0,
            "removal discards pending commands");
        Check(manager.CreateBody(id, desc) == XJPhysicsResult::Success, "reuse entity UUID");
        Check(manager.Step(kFixedDeltaTime) == XJPhysicsResult::Success, "step replacement");
        glm::dvec3 position;
        glm::dquat rotation;
        Check(manager.GetBodyPose(id, position, rotation) && std::abs(position.x) < .001,
            "old teleport never reaches replacement");
        manager.Shutdown();
        manager.Shutdown();
        Check(!manager.IsInitialized() && !manager.GetQueryService(), "idempotent shutdown");
    }

    void TestManagerRebuildAndJointLifetime()
    {
        using namespace XJ;
        XJPhysicsManager manager;
        XJPhysicsWorldConfig config;
        config.Gravity = {0, 0, 0};
        config.MaxBodies = 2;
        Check(manager.Initialize(config) == XJPhysicsResult::Success, "initialize rebuild world");
        const XJUUID a{2001}, b{2002};
        XJPhysicsBodyDesc desc;
        desc.Shapes.emplace_back();
        desc.MotionType = XJMotionType::Dynamic;
        desc.LinearDamping = 0;
        Check(manager.CreateBody(a, desc) == XJPhysicsResult::Success, "create moving body");
        XJPhysicsCommand command;
        command.Entity = a;
        command.Type = XJPhysicsCommandType::SetLinearVelocity;
        command.Vector = {6, 0, 0};
        Check(manager.EnqueueCommand(command) && manager.Step(kFixedDeltaTime) == XJPhysicsResult::Success,
            "set velocity");
        glm::dquat rotation;
        Check(manager.GetBodyPose(a, desc.Position, rotation), "get pose for replacement");
        desc.Mass = 2.0;
        Check(manager.RebuildBody(a, desc) == XJPhysicsResult::Success, "rebuild moving body");
        glm::dvec3 position;
        Check(manager.Step(kFixedDeltaTime) == XJPhysicsResult::Success &&
            manager.GetBodyPose(a, position, rotation) && std::abs(position.x - .2) < .001,
            "rebuild preserves velocity");

        desc.Position = {2, 0, 0};
        Check(manager.CreateBody(b, desc) == XJPhysicsResult::Success, "create target");
        XJPhysicsJointDesc joint;
        joint.Type = XJPhysicsJointType::Point;
        joint.EntityA = a;
        joint.EntityB = b;
        joint.WorldAnchorA = joint.WorldAnchorB = {1, 0, 0};
        Check(manager.CreateJoint(a, joint) == XJPhysicsResult::Success, "bind joint");
        // 两个槽位都已占用，候选刚体申请失败时不能拆掉旧关节。
        Check(manager.RebuildBody(a, desc) == XJPhysicsResult::BodyCreationFailed &&
            manager.HasBody(a) && manager.HasJoint(a), "capacity failure keeps body and joint");
        desc.Shapes.front().HalfExtent.x = -1;
        Check(manager.RebuildBody(a, desc) == XJPhysicsResult::InvalidArgument, "reject bad shape");
        Check(manager.HasJoint(a) && manager.GetStatistics().BodyCount == 2 &&
            manager.GetBodyPose(a, position, rotation) && std::abs(position.x - .2) < .001,
            "failed replacement preserves original body and joint");
        manager.RequestDestroy(b);
        manager.FlushPendingChanges();
        Check(!manager.HasJoint(a) && manager.HasBody(a) && !manager.HasBody(b),
            "remove dependent joint before target");
    }

    void TestWorldIsolation()
    {
        using namespace XJ;
        XJPhysicsManager a, b;
        XJPhysicsWorldConfig config;
        config.Gravity = {0, 0, 0};
        Check(a.Initialize({}) == XJPhysicsResult::Success && b.Initialize(config) == XJPhysicsResult::Success,
            "two independent worlds");
        XJPhysicsBodyDesc desc;
        desc.Shapes.emplace_back();
        desc.MotionType = XJMotionType::Dynamic;
        const XJUUID id{3001};
        Check(a.CreateBody(id, desc) == XJPhysicsResult::Success &&
            b.CreateBody(id, desc) == XJPhysicsResult::Success, "same UUID in different worlds");
        Check(a.Step(kFixedDeltaTime) == XJPhysicsResult::Success &&
            b.Step(kFixedDeltaTime) == XJPhysicsResult::Success, "step independent worlds");
        glm::dvec3 pa, pb;
        glm::dquat q;
        Check(a.GetBodyPose(id, pa, q) && b.GetBodyPose(id, pb, q) && pa.y < pb.y,
            "per-world gravity");
        a.Shutdown();
        Check(b.HasBody(id) && b.Step(kFixedDeltaTime) == XJPhysicsResult::Success,
            "other world survives shutdown");
    }

    void TestComponentTransitions()
    {
        using namespace XJ;
        XJScene scene;
        auto* entity = scene.CreateEntityWithTransform("Switch");
        AddBoxCollider(*entity, glm::vec3(.5f));
        XJPhysicsSystem physics(scene);
        physics.OnCreate();
        const auto hitBox = [&]() {
            std::optional<XJPhysicsHit> hit;
            Check(physics.GetQueryService()->Raycast({1, 2, 0}, {0, -1, 0}, 4,
                XJPhysicsLayer::All, hit) == XJPhysicsResult::Success, "query scaled body");
            return hit && hit->Entity == entity->XJGetUUID();
        };
        Check(!hitBox(), "ray misses original box");
        entity->GetComponent<XJTransformComponent>().SetLocalScale({4, 1, 1});
        physics.OnFixedUpdate(kFixedDeltaTime);
        Check(hitBox(), "scale change rebuilds collider and query mapping");
        auto& character = entity->AddComponent<XJCharacterControllerComponent>();
        character.DesiredVelocityX = 3.f;
        physics.OnFixedUpdate(kFixedDeltaTime);
        glm::dvec3 p;
        Check(physics.GetStatistics().BodyCount == 0 && physics.GetStatistics().Characters == 1 &&
            entity->GetComponent<XJTransformComponent>().ReadWorldPosition(p) == XJTransformStatus::Success &&
            p.x > 0, "character replaces body and writes pose");
        character.Enabled = false;
        physics.OnFixedUpdate(kFixedDeltaTime);
        Check(physics.GetStatistics().Characters == 0 && physics.GetStatistics().BodyCount == 0,
            "disabled character suppresses collider");
        character.Enabled = true;
        physics.OnFixedUpdate(kFixedDeltaTime);
        Check(physics.GetStatistics().Characters == 1, "character re-enabled");
        entity->RemoveComponent<XJCharacterControllerComponent>();
        physics.OnFixedUpdate(kFixedDeltaTime);
        Check(physics.GetStatistics().BodyCount == 1 && physics.GetStatistics().Characters == 0,
            "collider restored after character removal");
        entity->RemoveComponent<XJColliderComponent>();
        physics.OnFixedUpdate(kFixedDeltaTime);
        Check(!hitBox() && physics.GetStatistics().BodyCount == 0, "last component removed");
    }

    void TestFailedWorldRollsBackScheduler()
    {
        using namespace XJ;
        XJScene scene;
        XJPhysicsWorldConfig invalid;
        invalid.MaxBodies = 0;
        XJSystemScheduler scheduler;
        auto physics = std::make_shared<XJPhysicsSystem>(scene, invalid);
        Check(scheduler.AddSystem(physics, XJSystemPhase::Physics), "register bad world");
        Check(!scheduler.Start() && !scheduler.IsRunning() && !physics->GetQueryService(),
            "world initialization failure rolls back scheduler");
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
        replacement.LocalAnchorB = {1,0,0};
        expectAnchor(5);
        physics.MarkPhysicsDirty(*c);
        expectAnchor(5);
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
    TestManagerLifetime();
    TestManagerRebuildAndJointLifetime();
    TestWorldIsolation();
    TestComponentTransitions();
    TestFailedWorldRollsBackScheduler();

    spdlog::info("XJPhysicsSystemTests passed");
    return EXIT_SUCCESS;
}
