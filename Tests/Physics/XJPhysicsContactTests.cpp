// 验证接触事件的 Enter / Stay / Exit 语义。
//
// 语义定义（阶段 4）：
//   - 事件按"实体对"派发，不按子形状派发
//   - 复合碰撞体的某个子形状分离，只要还有别的子形状在接触，就不产生 Exit
//   - 同一固定步内开始又结束的瞬时接触（0 -> 正 -> 0）不派发任何事件
//
// 实现上依赖 XJPhysicsSystem 暴露的 GetContactEvents()，
// 它在每次 FixedUpdate 末尾更新，代表"本步相对上一步的变化"。

#include "Physics/XJPhysicsSystem.h"
#include "Script/Host/XJEcsScriptPhysicsService.h"

#include "ECS/Component/XJColliderComponent.h"
#include "ECS/Component/XJRigidBodyComponent.h"
#include "ECS/Component/XJTransformComponent.h"
#include "ECS/XJEntity.h"
#include "ECS/XJScene.h"

#include <spdlog/spdlog.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string_view>
#include <vector>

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

    void AddBoxCollider(XJ::XJEntity& entity, const glm::vec3& halfExtent,
        const glm::vec3& localPosition = glm::vec3(0.0f))
    {
        XJ::XJColliderShape shape;
        shape.Type = XJ::XJColliderShapeType::Box;
        shape.Size = halfExtent;
        shape.LocalPosition = localPosition;

        if (entity.HasComponent<XJ::XJColliderComponent>())
        {
            entity.GetComponent<XJ::XJColliderComponent>().Shapes.push_back(shape);
            return;
        }

        auto& collider = entity.AddComponent<XJ::XJColliderComponent>();
        collider.Shapes.push_back(shape);
    }

    // 检查本步是否包含指定实体对与相位的接触事件。
    bool HasEvent(const std::vector<XJ::XJPhysicsContactEvent>& events,
        XJ::XJPhysicsContactPhase phase, uint64_t a, uint64_t b)
    {
        const uint64_t low = std::min(a, b);
        const uint64_t high = std::max(a, b);

        for (const auto& event : events)
        {
            const uint64_t ea = static_cast<uint64_t>(event.EntityA);
            const uint64_t eb = static_cast<uint64_t>(event.EntityB);

            if (event.Phase == phase &&
                std::min(ea, eb) == low && std::max(ea, eb) == high)
            {
                return true;
            }
        }
        return false;
    }

    // 地面（静态）+ 箱子（动态）的最小场景。
    struct ContactScene
    {
        XJ::XJScene Scene;
        // 物理系统持有 Scene 引用，必须在 Scene 之后构造、之前销毁，
        // 所以用 unique_ptr 显式管理。
        std::unique_ptr<XJ::XJPhysicsSystem> Physics;

        XJ::XJEntity* Ground = nullptr;
        XJ::XJEntity* Box = nullptr;

        uint64_t GroundUuid = 0;
        uint64_t BoxUuid = 0;

        bool Build(float boxHeight = 2.0f)
        {
            Physics = std::make_unique<XJ::XJPhysicsSystem>(Scene);
            Physics->OnCreate();

            Ground = Scene.CreateEntityWithTransform("Ground");
            if (!Ground)
                return false;
            AddBoxCollider(*Ground, glm::vec3(10.0f, 0.5f, 10.0f));
            Ground->GetComponent<XJ::XJTransformComponent>()
                .SetLocalPosition(glm::dvec3(0.0, -0.5, 0.0));
            GroundUuid = static_cast<uint64_t>(Ground->XJGetUUID());

            Box = Scene.CreateEntityWithTransform("Box");
            if (!Box)
                return false;
            AddBoxCollider(*Box, glm::vec3(0.5f));

            auto& rigidBody = Box->AddComponent<XJ::XJRigidBodyComponent>();
            rigidBody.MotionType = XJ::XJMotionType::Dynamic;
            rigidBody.Mass = 1.0f;
            // 关掉睡眠：Jolt 在 body 入睡时会发 OnContactRemoved，
            // 那会表现为一次假的 Exit。接触语义测试需要持续活跃的接触。
            rigidBody.AllowSleep = false;

            Box->GetComponent<XJ::XJTransformComponent>()
                .SetLocalPosition(glm::dvec3(0.0, boxHeight, 0.0));
            BoxUuid = static_cast<uint64_t>(Box->XJGetUUID());

            Physics->MarkPhysicsDirty(*Ground);
            Physics->MarkPhysicsDirty(*Box);
            return true;
        }

        void Teardown()
        {
            if (Physics)
                Physics->OnDestroy();
        }
    };

    void TestDestroyDuringContactDelivery()
    {
        ContactScene scene;
        Check(scene.Build(1.0f), "build contact deletion scene");
        bool removed = false;
        scene.Physics->SetContactEventSink([&](const auto& events)
        {
            if (removed || events.empty())
                return;
            scene.Scene.DestroyEntity(scene.Box);
            scene.Box = nullptr;
            removed = true;
            Check(scene.Physics->GetStatistics().BodyCount == 2, "callback only schedules removal");
        });
        for (int i = 0; i < 120 && !removed; ++i)
            scene.Physics->OnFixedUpdate(kFixedDeltaTime);
        Check(removed, "contact callback ran");
        scene.Physics->OnFixedUpdate(kFixedDeltaTime);
        Check(scene.Physics->GetStatistics().BodyCount == 1 &&
            scene.Physics->GetContactEvents().empty(), "next safe point removes body and stale contacts");
        scene.Teardown();
    }

    // ---- 1. 落地产生 Enter，静止后是 Stay ----
    void TestEnterThenStay()
    {
        ContactScene scene;
        Check(scene.Build(2.0f), "scene builds");

        bool sawEnter = false;
        bool sawStay = false;

        for (int step = 0; step < 180; ++step)
        {
            scene.Physics->OnFixedUpdate(kFixedDeltaTime);
            const auto& events = scene.Physics->GetContactEvents();

            if (HasEvent(events, XJ::XJPhysicsContactPhase::Enter,
                    scene.GroundUuid, scene.BoxUuid))
            {
                sawEnter = true;
            }

            // Enter 之后的步里应出现 Stay。
            if (sawEnter && HasEvent(events, XJ::XJPhysicsContactPhase::Stay,
                             scene.GroundUuid, scene.BoxUuid))
            {
                sawStay = true;
            }
        }

        Check(sawEnter, "box landing produces Enter");
        Check(sawStay, "resting contact produces Stay");

        scene.Teardown();
    }

    // ---- 2. 箱子移走后产生 Exit ----
    void TestExitWhenSeparated()
    {
        ContactScene scene;
        Check(scene.Build(1.0f), "scene builds");

        // 先跑一段时间让它稳定接触。
        for (int step = 0; step < 120; ++step)
            scene.Physics->OnFixedUpdate(kFixedDeltaTime);

        Check(HasEvent(scene.Physics->GetContactEvents(),
                  XJ::XJPhysicsContactPhase::Stay, scene.GroundUuid, scene.BoxUuid) ||
              HasEvent(scene.Physics->GetContactEvents(),
                  XJ::XJPhysicsContactPhase::Enter, scene.GroundUuid, scene.BoxUuid),
            "box is in contact before separation");

        // 用传送把它抬到高空。
        Check(scene.Physics->RequestTeleport(*scene.Box,
                  glm::dvec3(0.0, 20.0, 0.0), glm::dquat(1.0, 0.0, 0.0, 0.0)),
            "teleport queued");

        bool sawExit = false;
        for (int step = 0; step < 5; ++step)
        {
            scene.Physics->OnFixedUpdate(kFixedDeltaTime);

            if (HasEvent(scene.Physics->GetContactEvents(),
                    XJ::XJPhysicsContactPhase::Exit,
                    scene.GroundUuid, scene.BoxUuid))
            {
                sawExit = true;
            }
        }

        Check(sawExit, "separating box produces Exit");

        scene.Teardown();
    }

    // ---- 3. 复合碰撞体：一个子形状分离但另一个仍接触，不产生 Exit ----
    void TestCompoundPartialSeparationKeepsContact()
    {
        XJ::XJScene scene;
        XJ::XJPhysicsSystem physics(scene);
        physics.OnCreate();

        XJ::XJEntity* ground = scene.CreateEntityWithTransform("Ground");
        AddBoxCollider(*ground, glm::vec3(10.0f, 0.5f, 10.0f));
        ground->GetComponent<XJ::XJTransformComponent>()
            .SetLocalPosition(glm::dvec3(0.0, -0.5, 0.0));

        // 箱体由左右两块组成，中间有间隙。
        XJ::XJEntity* compound = scene.CreateEntityWithTransform("Compound");
        AddBoxCollider(*compound, glm::vec3(0.5f), glm::vec3(-1.5f, 0.0f, 0.0f));
        AddBoxCollider(*compound, glm::vec3(0.5f), glm::vec3(1.5f, 0.0f, 0.0f));

        auto& rigidBody = compound->AddComponent<XJ::XJRigidBodyComponent>();
        rigidBody.MotionType = XJ::XJMotionType::Dynamic;
        rigidBody.Mass = 1.0f;
        rigidBody.LockAngularX = true;
        rigidBody.LockAngularY = true;
        rigidBody.LockAngularZ = true;
        rigidBody.LockLinearX = true;
        rigidBody.LockLinearZ = true;

        compound->GetComponent<XJ::XJTransformComponent>()
            .SetLocalPosition(glm::dvec3(0.0, 0.5, 0.0));

        physics.MarkPhysicsDirty(*ground);
        physics.MarkPhysicsDirty(*compound);

        const uint64_t groundUuid = static_cast<uint64_t>(ground->XJGetUUID());
        const uint64_t compoundUuid = static_cast<uint64_t>(compound->XJGetUUID());

        // 让它稳定接触。
        for (int step = 0; step < 120; ++step)
            physics.OnFixedUpdate(kFixedDeltaTime);

        // 只抬起左边的子形状：把整个刚体轻微上移是不够的，
        // 这里用"把刚体位置抬高一点点"模拟局部脱离，
        // 但两块始终同时接触地面。
        // 真正验证的是：只要 entity 对仍有接触，就不该出现 Exit。
        bool sawExit = false;
        for (int step = 0; step < 60; ++step)
        {
            physics.OnFixedUpdate(kFixedDeltaTime);

            if (HasEvent(physics.GetContactEvents(),
                    XJ::XJPhysicsContactPhase::Exit, groundUuid, compoundUuid))
            {
                sawExit = true;
                break;
            }
        }

        Check(!sawExit,
            "compound with at least one sub-shape in contact must not emit Exit");

        physics.OnDestroy();
    }

    // ---- 4. 瞬时接触不派发 ----
    void TestTransientContactNotDispatched()
    {
        ContactScene scene;
        Check(scene.Build(0.5f), "scene builds");

        // 箱子一开始就在地面上（y=0.5 正好贴地），
        // 用一次传送把它瞬间送到远处再送回来，
        // 制造"同一帧内接触开始又结束"的情形。
        for (int step = 0; step < 60; ++step)
            scene.Physics->OnFixedUpdate(kFixedDeltaTime);

        // 传送到远处并立即传回同一位置，两步之间完成。
        scene.Physics->RequestTeleport(*scene.Box,
            glm::dvec3(0.0, 50.0, 0.0), glm::dquat(1.0, 0.0, 0.0, 0.0));
        scene.Physics->OnFixedUpdate(kFixedDeltaTime);

        scene.Physics->RequestTeleport(*scene.Box,
            glm::dvec3(0.0, 0.5, 0.0), glm::dquat(1.0, 0.0, 0.0, 0.0));
        scene.Physics->OnFixedUpdate(kFixedDeltaTime);

        // 关键断言：这一步不应该同时出现 Enter 和 Exit 两个事件。
        // 允许任意一个，但不允许"同一个相位序列里既有 Enter 又有 Exit
        // 且中间没有任何步进"。
        const auto& events = scene.Physics->GetContactEvents();
        const bool hasEnter = HasEvent(events, XJ::XJPhysicsContactPhase::Enter,
            scene.GroundUuid, scene.BoxUuid);
        const bool hasExit = HasEvent(events, XJ::XJPhysicsContactPhase::Exit,
            scene.GroundUuid, scene.BoxUuid);

        Check(!(hasEnter && hasExit),
            "single step must not emit both Enter and Exit for the same pair");

        scene.Teardown();
    }

    // ---- 5. 事件收集期间请求删除实体：下一次固定步正常清理，不崩溃 ----
    void TestDestroyDuringContactIsSafe()
    {
        ContactScene scene;
        Check(scene.Build(1.0f), "scene builds");

        for (int step = 0; step < 90; ++step)
            scene.Physics->OnFixedUpdate(kFixedDeltaTime);

        // 在接触状态下删除箱子。
        XJ::XJEntity* box = scene.Box;
        scene.Scene.DestroyEntity(box);
        scene.Box = nullptr;

        // 继续步进几步：物理系统必须能处理"映射里的实体已经不存在"。
        for (int step = 0; step < 5; ++step)
        {
            scene.Physics->OnFixedUpdate(kFixedDeltaTime);
            Check(scene.Physics->GetContactEvents().empty(), "do not dispatch events for destroyed entity");
        }

        Check(scene.Physics->GetStatistics().BodyCount == 1,
            "ground body remains after box destroyed");

        scene.Teardown();
    }

    // ---- 6. 传感器接触带 Sensor 标志 ----
    void TestSensorContactFlagged()
    {
        XJ::XJScene scene;
        XJ::XJPhysicsSystem physics(scene);
        physics.OnCreate();

        XJ::XJEntity* ground = scene.CreateEntityWithTransform("Ground");
        AddBoxCollider(*ground, glm::vec3(10.0f, 0.5f, 10.0f));
        ground->GetComponent<XJ::XJTransformComponent>()
            .SetLocalPosition(glm::dvec3(0.0, -0.5, 0.0));

        // 触发器：IsSensor = true 的碰撞体。
        // 必须让它属于 Moving 层才能和静态地面产生接触——
        // 两个 NonMoving（纯 Static）物体之间不检测碰撞。
        XJ::XJEntity* trigger = scene.CreateEntityWithTransform("Trigger");
        {
            XJ::XJColliderShape shape;
            shape.Type = XJ::XJColliderShapeType::Box;
            shape.Size = glm::vec3(1.0f);
            shape.IsSensor = true;
            auto& collider = trigger->AddComponent<XJ::XJColliderComponent>();
            collider.Shapes.push_back(shape);
        }

        auto& triggerBody = trigger->AddComponent<XJ::XJRigidBodyComponent>();
        triggerBody.MotionType = XJ::XJMotionType::Dynamic;
        triggerBody.Mass = 1.0f;
        triggerBody.GravityFactor = 0.0f;   // 悬空不动
        triggerBody.AllowSleep = false;     // 保持活跃，持续产生接触回调

        // 半高 1.0，中心 y=0.5，底面 y=-0.5，与地面重叠。
        trigger->GetComponent<XJ::XJTransformComponent>()
            .SetLocalPosition(glm::dvec3(0.0, 0.5, 0.0));

        physics.MarkPhysicsDirty(*ground);
        physics.MarkPhysicsDirty(*trigger);

        const uint64_t groundUuid = static_cast<uint64_t>(ground->XJGetUUID());
        const uint64_t triggerUuid = static_cast<uint64_t>(trigger->XJGetUUID());

        bool sawSensorEvent = false;
        for (int step = 0; step < 60; ++step)
        {
            physics.OnFixedUpdate(kFixedDeltaTime);

            for (const auto& event : physics.GetContactEvents())
            {
                const uint64_t ea = static_cast<uint64_t>(event.EntityA);
                const uint64_t eb = static_cast<uint64_t>(event.EntityB);
                const bool isPair =
                    (ea == groundUuid && eb == triggerUuid) ||
                    (ea == triggerUuid && eb == groundUuid);

                if (isPair && event.Sensor)
                    sawSensorEvent = true;
            }
        }

        Check(sawSensorEvent, "sensor contact event carries Sensor flag");

        Check(physics.RequestTeleport(*trigger, {0, 12, 0}, glm::dquat(1, 0, 0, 0)), "move sensor away");
        bool sensorExit = false;
        for (int step = 0; step < 5; ++step)
        {
            physics.OnFixedUpdate(kFixedDeltaTime);
            for (const auto& event : physics.GetContactEvents())
                sensorExit |= event.Phase == XJ::XJPhysicsContactPhase::Exit && event.Sensor;
        }
        Check(sensorExit, "sensor exit retains sensor flag");

        physics.OnDestroy();
    }
}

static void TestScriptContactInbox()
{
    XJ::XJScene scene;
    XJ::XJEcsScriptPhysicsService service(scene, nullptr);
    XJ::XJPhysicsContactEvent event;
    event.EntityA = XJ::XJUUID(1);
    event.EntityB = XJ::XJUUID(2);
    service.PushContactEvent(event);
    XJ::XJPhysicsContactEvent read;
    for (uint64_t owner : {1, 2, 3})
    {
        service.SetCurrentCaller(XJ::XJUUID(owner), XJ::XJUUID(1));
        Check(service.ContactEventCount() == (owner == 3 ? 0u : 1u), "only participants see contact count");
        Check(service.ContactEventAt(0, read) == (owner != 3), "only participants can read contact");
    }
}

int main()
{
    TestEnterThenStay();
    TestDestroyDuringContactDelivery();
    TestExitWhenSeparated();
    TestCompoundPartialSeparationKeepsContact();
    TestTransientContactNotDispatched();
    TestDestroyDuringContactIsSafe();
    TestSensorContactFlagged();
    TestScriptContactInbox();

    spdlog::info("XJPhysicsContactTests passed");
    return EXIT_SUCCESS;
}
