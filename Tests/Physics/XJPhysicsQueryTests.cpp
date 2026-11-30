// 验证 XJPhysicsQueryService 的输入校验、命中语义与层过滤。
//
// 关键约定：
//   Success + 空 optional  = 参数合法但没打中
//   InvalidArgument        = 参数非法，不会进 Jolt
//
// 这里直接用真实的 XJPhysicsWorld（单线程、确定性），
// 因为"是否进 Jolt"可以通过"非法参数有没有可能命中"间接验证：
// 如果非法参数真的进了 Jolt，很可能崩溃或返回意料之外的结果。

#include "Physics/XJPhysicsQueryService.h"
#include "Physics/XJPhysicsWorld.h"

#include "ECS/XJUUID.h"

#include <spdlog/spdlog.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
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

    // 测试用的实体 -> Body 映射。
    // QueryService 只关心 "BodyID 能不能解析成 UUID"，
    // 这里用一个简单的表把创建时的 BodyID 记下来。
    struct FakeEntityTable
    {
        std::vector<std::pair<uint32_t, XJ::XJUUID>> Entries;

        void Add(XJ::XJPhysicsBodyId bodyId, uint64_t uuid)
        {
            Entries.emplace_back(bodyId.Value, XJ::XJUUID(uuid));
        }

        bool Resolve(uint32_t bodyIdValue, XJ::XJUUID& out) const
        {
            for (const auto& entry : Entries)
            {
                if (entry.first == bodyIdValue)
                {
                    out = entry.second;
                    return true;
                }
            }
            return false;
        }
    };

    // 场景：地面在 y=0（静态），箱子在 x=5（动态，但关掉重力让它停住）。
    struct TestScene
    {
        XJ::XJPhysicsWorld World;
        FakeEntityTable Table;
        XJ::XJPhysicsBodyId Ground;
        XJ::XJPhysicsBodyId Box;

        static constexpr uint64_t GroundUuid = 1001;
        static constexpr uint64_t BoxUuid = 1002;

        bool Build()
        {
            if (World.Initialize({}) != XJ::XJPhysicsResult::Success)
                return false;

            // 用 Box 做地面更好断言射线距离：平面是无限大的，
            // 而 Box 尺寸明确。这里造一个厚板。
            if (World.CreateStaticBox(glm::dvec3(10.0, 0.5, 10.0),
                    glm::dvec3(0.0, -0.5, 0.0), glm::dquat(1.0, 0.0, 0.0, 0.0),
                    Ground) != XJ::XJPhysicsResult::Success)
                return false;

            // 箱子：动态、无重力、锁死在原地，用于验证层过滤与重叠。
            XJ::XJPhysicsBodyDesc desc;
            desc.MotionType = XJ::XJMotionType::Dynamic;
            desc.Position = glm::dvec3(5.0, 1.0, 0.0);
            desc.Rotation = glm::dquat(1.0, 0.0, 0.0, 0.0);
            desc.Scale = glm::dvec3(1.0);
            desc.Mass = 1.0;
            desc.GravityFactor = 0.0f;
            desc.AllowSleep = false;

            XJ::XJPhysicsShapeDesc shape;
            shape.Type = XJ::XJColliderShapeType::Box;
            shape.HalfExtent = glm::dvec3(0.5);
            desc.Shapes.push_back(shape);

            if (World.CreateBody(desc, Box) != XJ::XJPhysicsResult::Success)
                return false;

            Table.Add(Ground, GroundUuid);
            Table.Add(Box, BoxUuid);

            // Jolt 的 broadphase 需要一次 Update 才把新 body 提交进查询树，
            // 否则刚创建的 body 查不到。这也是实际运行时的自然顺序
            // （查询总发生在物理步进之后）。
            World.Step(1.0 / 60.0);
            return true;
        }
    };

    XJ::XJPhysicsQueryService MakeQuery(const TestScene& scene)
    {
        return XJ::XJPhysicsQueryService(scene.World,
            [&scene](uint32_t bodyIdValue, XJ::XJUUID& out)
            {
                return scene.Table.Resolve(bodyIdValue, out);
            });
    }

    // ---- 1. 非法输入全部返回 InvalidArgument ----
    void TestInvalidInputRejected()
    {
        TestScene scene;
        Check(scene.Build(), "scene builds");
        const XJ::XJPhysicsQueryService query = MakeQuery(scene);

        std::optional<XJ::XJPhysicsHit> hit;

        // 零方向
        Check(query.Raycast(glm::dvec3(0.0, 5.0, 0.0), glm::dvec3(0.0), 100.0,
                  XJ::XJPhysicsLayer::All, hit) == XJ::XJPhysicsResult::InvalidArgument,
            "zero direction rejected");

        // NaN 方向
        const double nan = std::numeric_limits<double>::quiet_NaN();
        Check(query.Raycast(glm::dvec3(0.0, 5.0, 0.0), glm::dvec3(nan, 0.0, 0.0), 100.0,
                  XJ::XJPhysicsLayer::All, hit) == XJ::XJPhysicsResult::InvalidArgument,
            "NaN direction rejected");

        // NaN 起点
        Check(query.Raycast(glm::dvec3(nan, 5.0, 0.0), glm::dvec3(0.0, -1.0, 0.0), 100.0,
                  XJ::XJPhysicsLayer::All, hit) == XJ::XJPhysicsResult::InvalidArgument,
            "NaN origin rejected");

        // 零距离
        Check(query.Raycast(glm::dvec3(0.0, 5.0, 0.0), glm::dvec3(0.0, -1.0, 0.0), 0.0,
                  XJ::XJPhysicsLayer::All, hit) == XJ::XJPhysicsResult::InvalidArgument,
            "zero distance rejected");

        // 负距离
        Check(query.Raycast(glm::dvec3(0.0, 5.0, 0.0), glm::dvec3(0.0, -1.0, 0.0), -1.0,
                  XJ::XJPhysicsLayer::All, hit) == XJ::XJPhysicsResult::InvalidArgument,
            "negative distance rejected");

        // 零掩码
        Check(query.Raycast(glm::dvec3(0.0, 5.0, 0.0), glm::dvec3(0.0, -1.0, 0.0), 100.0,
                  0, hit) == XJ::XJPhysicsResult::InvalidArgument,
            "zero mask rejected");

        // ShapeCast / OverlapSphere 同样校验
        Check(query.ShapeCast(glm::dvec3(0.0, 5.0, 0.0), 0.0, glm::dvec3(0.0, -1.0, 0.0),
                  100.0, XJ::XJPhysicsLayer::All, hit) == XJ::XJPhysicsResult::InvalidArgument,
            "zero shape cast radius rejected");

        std::vector<XJ::XJUUID> entities;
        Check(query.OverlapSphere(glm::dvec3(0.0), -1.0, XJ::XJPhysicsLayer::All, entities) ==
                  XJ::XJPhysicsResult::InvalidArgument,
            "negative overlap radius rejected");
        Check(entities.empty(), "overlap result cleared on invalid input");

        scene.World.Shutdown();
    }

    // ---- 2. 射线打中地面：Distance 是真实距离，不是 fraction ----
    void TestSphereSweep()
    {
        TestScene scene;
        Check(scene.Build(), "sweep scene builds");
        auto query = MakeQuery(scene);
        std::optional<XJ::XJPhysicsHit> hit;
        auto sweep = [&](double y, double radius, double distance) {
            return query.ShapeCast({2, y, 0}, radius, {0, -1, 0}, distance,
                XJ::XJPhysicsLayer::NonMovingBit, hit);
        };
        Check(sweep(3.5, 0.5, 10) == XJ::XJPhysicsResult::Success && hit &&
            std::abs(hit->Distance - 3.0) < 0.02 &&
            glm::length(hit->Point - glm::dvec3(2, 0, 0)) < 0.02 && hit->Normal.y > 0.99,
            "long sweep returns target surface in world coordinates");
        Check(sweep(1, 0.5, 0.2) == XJ::XJPhysicsResult::Success && !hit,
            "short sweep stops before ground");
        Check(sweep(1, 1e-100, 1) == XJ::XJPhysicsResult::InvalidArgument && !hit,
            "reject radius that narrows to zero");
    }

    void TestRaycastHitsGround()
    {
        TestScene scene;
        Check(scene.Build(), "scene builds");
        const XJ::XJPhysicsQueryService query = MakeQuery(scene);

        std::optional<XJ::XJPhysicsHit> hit;

        // 从 y=5 垂直向下打。地面顶面在 y=0，所以距离应为 5。
        const XJ::XJPhysicsResult result = query.Raycast(
            glm::dvec3(0.0, 5.0, 0.0), glm::dvec3(0.0, -1.0, 0.0), 100.0,
            XJ::XJPhysicsLayer::All, hit);

        Check(result == XJ::XJPhysicsResult::Success, "raycast returns Success");
        Check(hit.has_value(), "raycast hit ground");
        Check(hit->HasEntity(), "hit maps to an entity");
        Check(hit->Entity == XJ::XJUUID(TestScene::GroundUuid), "hit ground entity");

        Check(std::abs(hit->Distance - 5.0) < 0.05,
            "distance is world distance not fraction, actual=" +
                std::to_string(hit->Distance));

        Check(std::abs(hit->Point.y) < 0.05, "hit point lies on ground surface");
        Check(hit->Normal.y > 0.9, "ground normal points up");

        scene.World.Shutdown();
    }

    // ---- 3. 射线打空：Success + 无 hit，且清掉调用方传入的旧值 ----
    void TestRaycastMissClearsPreviousHit()
    {
        TestScene scene;
        Check(scene.Build(), "scene builds");
        const XJ::XJPhysicsQueryService query = MakeQuery(scene);

        std::optional<XJ::XJPhysicsHit> hit;
        hit = XJ::XJPhysicsHit{};   // 预置一个旧值

        // 向上打，场景里没有任何东西。
        const XJ::XJPhysicsResult result = query.Raycast(
            glm::dvec3(0.0, 5.0, 0.0), glm::dvec3(0.0, 1.0, 0.0), 100.0,
            XJ::XJPhysicsLayer::All, hit);

        Check(result == XJ::XJPhysicsResult::Success, "miss still returns Success");
        Check(!hit.has_value(), "miss clears previous hit");

        scene.World.Shutdown();
    }

    // ---- 4. 层掩码过滤 ----
    void TestLayerMaskFilters()
    {
        TestScene scene;
        Check(scene.Build(), "scene builds");
        const XJ::XJPhysicsQueryService query = MakeQuery(scene);

        std::optional<XJ::XJPhysicsHit> hit;

        // 只开 Moving：垂直向下会打不到地面（地面是 NonMoving）。
        Check(query.Raycast(glm::dvec3(0.0, 5.0, 0.0), glm::dvec3(0.0, -1.0, 0.0), 100.0,
                  XJ::XJPhysicsLayer::MovingBit, hit) == XJ::XJPhysicsResult::Success,
            "moving-only raycast succeeds");
        Check(!hit.has_value(), "moving-only mask cannot hit static ground");

        // 只开 NonMoving：能打中地面。
        Check(query.Raycast(glm::dvec3(0.0, 5.0, 0.0), glm::dvec3(0.0, -1.0, 0.0), 100.0,
                  XJ::XJPhysicsLayer::NonMovingBit, hit) == XJ::XJPhysicsResult::Success,
            "non-moving-only raycast succeeds");
        Check(hit.has_value(), "non-moving mask hits ground");

        // 朝箱子打横射线，只开 NonMoving 时应打不中箱子。
        Check(query.Raycast(glm::dvec3(0.0, 1.0, 0.0), glm::dvec3(1.0, 0.0, 0.0), 100.0,
                  XJ::XJPhysicsLayer::NonMovingBit, hit) == XJ::XJPhysicsResult::Success,
            "horizontal static-only raycast succeeds");
        Check(!hit.has_value(), "static-only mask cannot hit dynamic box");

        // 全开：打中箱子。
        Check(query.Raycast(glm::dvec3(0.0, 1.0, 0.0), glm::dvec3(1.0, 0.0, 0.0), 100.0,
                  XJ::XJPhysicsLayer::All, hit) == XJ::XJPhysicsResult::Success,
            "full mask raycast succeeds");
        Check(hit.has_value(), "full mask hits dynamic box");
        Check(hit->Entity == XJ::XJUUID(TestScene::BoxUuid), "hit dynamic box entity");

        scene.World.Shutdown();
    }

    // ---- 5. OverlapSphere 去重排序 ----
    void TestOverlapSphereUniqueSorted()
    {
        TestScene scene;
        Check(scene.Build(), "scene builds");
        const XJ::XJPhysicsQueryService query = MakeQuery(scene);

        std::vector<XJ::XJUUID> entities;

        // 球形覆盖地面和箱子。
        Check(query.OverlapSphere(glm::dvec3(2.5, 0.5, 0.0), 10.0,
                  XJ::XJPhysicsLayer::All, entities) == XJ::XJPhysicsResult::Success,
            "overlap query succeeds");

        Check(entities.size() == 2, "overlap found two entities, actual=" +
            std::to_string(entities.size()));

        Check(std::is_sorted(entities.begin(), entities.end(),
                  [](XJ::XJUUID a, XJ::XJUUID b)
                  {
                      return static_cast<uint64_t>(a) < static_cast<uint64_t>(b);
                  }),
            "overlap result is sorted by UUID");

        const auto duplicate = std::adjacent_find(entities.begin(), entities.end());
        Check(duplicate == entities.end(), "overlap result has no duplicates");

        scene.World.Shutdown();
    }

    // ---- 6. 复合碰撞体：多个子形状命中同一实体，只返回一个 UUID ----
    void TestCompoundColliderDeduplicates()
    {
        XJ::XJPhysicsWorld world;
        Check(world.Initialize({}) == XJ::XJPhysicsResult::Success, "world initializes");

        // 一个实体，两个分开的子形状。重叠球同时覆盖两者。
        XJ::XJPhysicsBodyDesc desc;
        desc.MotionType = XJ::XJMotionType::Dynamic;
        desc.Position = glm::dvec3(0.0, 10.0, 0.0);
        desc.Scale = glm::dvec3(1.0);
        desc.Mass = 1.0;
        desc.GravityFactor = 0.0f;
        desc.AllowSleep = false;

        XJ::XJPhysicsShapeDesc left;
        left.Type = XJ::XJColliderShapeType::Box;
        left.HalfExtent = glm::dvec3(0.5);
        left.LocalPosition = glm::dvec3(-3.0, 0.0, 0.0);
        desc.Shapes.push_back(left);

        XJ::XJPhysicsShapeDesc right = left;
        right.LocalPosition = glm::dvec3(3.0, 0.0, 0.0);
        desc.Shapes.push_back(right);

        XJ::XJPhysicsBodyId compound;
        Check(world.CreateBody(desc, compound) == XJ::XJPhysicsResult::Success,
            "compound body created");

        // 同样需要一次 Update 让 broadphase 提交新 body。
        world.Step(1.0 / 60.0);

        FakeEntityTable table;
        table.Add(compound, 2001);

        const XJ::XJPhysicsQueryService query(world,
            [&table](uint32_t bodyIdValue, XJ::XJUUID& out)
            {
                return table.Resolve(bodyIdValue, out);
            });

        std::vector<XJ::XJUUID> entities;
        Check(query.OverlapSphere(glm::dvec3(0.0, 10.0, 0.0), 6.0,
                  XJ::XJPhysicsLayer::All, entities) == XJ::XJPhysicsResult::Success,
            "compound overlap query succeeds");

        Check(entities.size() == 1,
            "compound sub-shapes deduplicated to one entity, actual=" +
                std::to_string(entities.size()));
        Check(entities.front() == XJ::XJUUID(2001), "compound entity uuid");

        world.Shutdown();
    }
}

int main()
{
    TestInvalidInputRejected();
    TestSphereSweep();
    TestRaycastHitsGround();
    TestRaycastMissClearsPreviousHit();
    TestLayerMaskFilters();
    TestOverlapSphereUniqueSorted();
    TestCompoundColliderDeduplicates();

    spdlog::info("XJPhysicsQueryTests passed");
    return EXIT_SUCCESS;
}
