// 验证 XJSystemScheduler 的阶段化执行顺序。
//
// 关注点：
//   1. 更新顺序由 phase 决定，与注册顺序无关
//   2. 同 phase 内保持注册顺序
//   3. 一帧多个 fixed step，每个 step 都完整跑完四个阶段
//   4. OnCreate 失败时，已创建系统逆序 OnDestroy（生命周期不受 phase 影响）
//   5. Clear() 之后可以重新 AddSystem

#include "ECS/System/XJSystemScheduler.h"

#include <spdlog/spdlog.h>

#include <cstdlib>
#include <stdexcept>
#include <string>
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

    // 把生命周期与更新回调都记录到共享日志里。
    // throwOnCreate 用于模拟 OnCreate 中途失败。
    class RecordingSystem final : public XJ::XJSystem
    {
        public:
            RecordingSystem(std::string name, std::vector<std::string>& log,
                bool throwOnCreate = false)
                : mName(std::move(name)), mLog(log), mThrowOnCreate(throwOnCreate)
            {
            }

            void OnCreate() override
            {
                if (mThrowOnCreate)
                    throw std::runtime_error("simulated create failure");

                mLog.push_back(mName + ":create");
            }

            void OnUpdate(float) override
            {
                mLog.push_back(mName + ":update");
            }

            void OnFixedUpdate(float) override
            {
                mLog.push_back(mName + ":fixed");
            }

            void OnDestroy() override
            {
                mLog.push_back(mName + ":destroy");
            }

        private:
            std::string mName;
            std::vector<std::string>& mLog;
            bool mThrowOnCreate = false;
    };

    // 只取出包含指定后缀的日志项，避免 update 噪声干扰 fixed 顺序断言。
    std::vector<std::string> Filter(const std::vector<std::string>& log,
        std::string_view suffix)
    {
        std::vector<std::string> result;
        for (const std::string& entry : log)
        {
            if (entry.size() >= suffix.size() &&
                entry.compare(entry.size() - suffix.size(), suffix.size(), suffix) == 0)
            {
                result.push_back(entry);
            }
        }
        return result;
    }

    bool Equals(const std::vector<std::string>& actual,
        const std::vector<std::string>& expected)
    {
        return actual == expected;
    }

    std::string Join(const std::vector<std::string>& values)
    {
        std::string result;
        for (const std::string& value : values)
        {
            if (!result.empty())
                result += ", ";
            result += value;
        }
        return result;
    }

    // ---- 1. 反向注册：执行顺序仍按 PrePhysics -> Physics -> PostPhysics -> Default ----
    void TestReverseRegistrationOrder()
    {
        std::vector<std::string> log;

        XJ::XJSystemScheduler scheduler(XJ::XJSystemSchedulerConfig{
            .FixedDeltaTime = 1.0f / 60.0f,
            .MaxDeltaTime = 1.0f,
            .MaxFixedStepsPerFrame = 8
        });

        // 故意从后往前注册。
        Check(scheduler.AddSystem(std::make_shared<RecordingSystem>("A", log),
                  XJ::XJSystemPhase::Default), "add A");
        Check(scheduler.AddSystem(std::make_shared<RecordingSystem>("B", log),
                  XJ::XJSystemPhase::PostPhysics), "add B");
        Check(scheduler.AddSystem(std::make_shared<RecordingSystem>("C", log),
                  XJ::XJSystemPhase::Physics), "add C");
        Check(scheduler.AddSystem(std::make_shared<RecordingSystem>("D", log),
                  XJ::XJSystemPhase::PrePhysics), "add D");

        Check(scheduler.Start(), "scheduler starts");

        log.clear();
        scheduler.Update(1.0f / 60.0f);

        const std::vector<std::string> fixed = Filter(log, ":fixed");
        Check(Equals(fixed, { "D:fixed", "C:fixed", "B:fixed", "A:fixed" }),
            "fixed update follows phase order, actual=" + Join(fixed));

        scheduler.Stop();
    }

    // ---- 2. 同阶段多系统：保持注册顺序 ----
    void TestSamePhaseKeepsRegistrationOrder()
    {
        std::vector<std::string> log;

        XJ::XJSystemScheduler scheduler(XJ::XJSystemSchedulerConfig{
            .FixedDeltaTime = 1.0f / 60.0f,
            .MaxDeltaTime = 1.0f,
            .MaxFixedStepsPerFrame = 8
        });

        Check(scheduler.AddSystem(std::make_shared<RecordingSystem>("First", log),
                  XJ::XJSystemPhase::Default), "add first");
        Check(scheduler.AddSystem(std::make_shared<RecordingSystem>("Second", log),
                  XJ::XJSystemPhase::Default), "add second");
        Check(scheduler.AddSystem(std::make_shared<RecordingSystem>("Third", log),
                  XJ::XJSystemPhase::Default), "add third");

        Check(scheduler.Start(), "scheduler starts");

        log.clear();
        scheduler.Update(1.0f / 60.0f);

        const std::vector<std::string> fixed = Filter(log, ":fixed");
        Check(Equals(fixed, { "First:fixed", "Second:fixed", "Third:fixed" }),
            "same phase keeps registration order, actual=" + Join(fixed));

        scheduler.Stop();
    }

    // ---- 3. 一帧 3 个 fixed step，每个 step 都完整跑四个阶段 ----
    void TestThreeFixedStepsEachRunsAllPhases()
    {
        std::vector<std::string> log;

        XJ::XJSystemScheduler scheduler(XJ::XJSystemSchedulerConfig{
            .FixedDeltaTime = 1.0f / 60.0f,
            .MaxDeltaTime = 1.0f,
            .MaxFixedStepsPerFrame = 8
        });

        Check(scheduler.AddSystem(std::make_shared<RecordingSystem>("pre", log),
                  XJ::XJSystemPhase::PrePhysics), "add pre");
        Check(scheduler.AddSystem(std::make_shared<RecordingSystem>("phys", log),
                  XJ::XJSystemPhase::Physics), "add phys");
        Check(scheduler.AddSystem(std::make_shared<RecordingSystem>("post", log),
                  XJ::XJSystemPhase::PostPhysics), "add post");
        Check(scheduler.AddSystem(std::make_shared<RecordingSystem>("def", log),
                  XJ::XJSystemPhase::Default), "add def");

        Check(scheduler.Start(), "scheduler starts");

        log.clear();
        // 3 个 fixed step 的时长，加一点余量避免浮点误差少跑一步。
        // MaxDeltaTime 设为 1，不会被裁剪。
        scheduler.Update(3.1f / 60.0f);

        const std::vector<std::string> fixed = Filter(log, ":fixed");

        const std::vector<std::string> oneStep{
            "pre:fixed", "phys:fixed", "post:fixed", "def:fixed" };

        Check(fixed.size() == oneStep.size() * 3,
            "three fixed steps produced 12 entries, actual=" +
                std::to_string(fixed.size()));

        for (int step = 0; step < 3; ++step)
        {
            for (size_t index = 0; index < oneStep.size(); ++index)
            {
                Check(fixed[step * oneStep.size() + index] == oneStep[index],
                    "each fixed step runs all four phases in order, actual=" + Join(fixed));
            }
        }

        scheduler.Stop();
    }

    // ---- 4. OnCreate 中途失败：已创建系统逆序 OnDestroy ----
    void TestCreateFailureDestroysInReverse()
    {
        std::vector<std::string> log;

        XJ::XJSystemScheduler scheduler;

        Check(scheduler.AddSystem(std::make_shared<RecordingSystem>("S1", log),
                  XJ::XJSystemPhase::PrePhysics), "add S1");
        // 第二个系统在 OnCreate 抛异常。
        Check(scheduler.AddSystem(std::make_shared<RecordingSystem>("S2", log, true),
                  XJ::XJSystemPhase::Default), "add S2");
        Check(scheduler.AddSystem(std::make_shared<RecordingSystem>("S3", log),
                  XJ::XJSystemPhase::Physics), "add S3");

        Check(!scheduler.Start(), "start fails when OnCreate throws");
        Check(!scheduler.IsRunning(), "scheduler is not running after failure");

        const std::vector<std::string> destroyed = Filter(log, ":destroy");

        // mCreatedSystemCount 在 OnCreate 之前自增，所以抛异常的 S2 也会收到 OnDestroy；
        // 销毁顺序是逆序：S2 -> S1。S3 从未创建。
        Check(Equals(destroyed, { "S2:destroy", "S1:destroy" }),
            "created systems destroyed in reverse, actual=" + Join(destroyed));

        // 失败后再 AddSystem 应该仍然可用。
        Check(scheduler.AddSystem(std::make_shared<RecordingSystem>("S4", log),
                  XJ::XJSystemPhase::Default), "add after failure");
    }

    void TestProjectFixedStepConfig()
    {
        std::vector<std::string> log;
        XJ::XJSystemScheduler scheduler;
        XJ::XJSystemSchedulerConfig config;
        config.FixedDeltaTime = 0.03125f;
        config.MaxFixedStepsPerFrame = 2;
        Check(scheduler.SetConfig(config), "apply project step before start");
        Check(scheduler.AddSystem(std::make_shared<RecordingSystem>("Physics", log),
            XJ::XJSystemPhase::Physics), "register physics");
        Check(scheduler.Start(), "start configured scheduler");
        Check(!scheduler.SetConfig({}), "cannot reconfigure while running");
        scheduler.Update(.125f);
        Check(Filter(log, ":fixed").size() == 2, "project step budget applied");
        scheduler.Stop();
        config.FixedDeltaTime = 0;
        Check(!scheduler.SetConfig(config) && scheduler.GetFixedDeltaTime() == .03125f,
            "reject invalid settings without changing last config");
        Check(scheduler.SetConfig({}), "can reconfigure between play sessions");
    }

    // ---- 5. Clear 之后可以重新添加并启动 ----
    void TestClearThenAddAgain()
    {
        std::vector<std::string> log;

        XJ::XJSystemScheduler scheduler;

        Check(scheduler.AddSystem(std::make_shared<RecordingSystem>("Old", log),
                  XJ::XJSystemPhase::Physics), "add old");
        Check(scheduler.Start(), "start old");
        scheduler.Clear();
        Check(!scheduler.IsRunning(), "not running after clear");

        Check(scheduler.AddSystem(std::make_shared<RecordingSystem>("New", log),
                  XJ::XJSystemPhase::PrePhysics), "add new after clear");
        Check(scheduler.Start(), "start new after clear");

        log.clear();
        scheduler.Update(1.0f / 60.0f);

        const std::vector<std::string> fixed = Filter(log, ":fixed");
        Check(Equals(fixed, { "New:fixed" }),
            "only new system runs after clear, actual=" + Join(fixed));

        scheduler.Stop();
    }
}

int main()
{
    TestReverseRegistrationOrder();
    TestSamePhaseKeepsRegistrationOrder();
    TestThreeFixedStepsEachRunsAllPhases();
    TestCreateFailureDestroysInReverse();
    TestClearThenAddAgain();
    TestProjectFixedStepConfig();

    spdlog::info("XJSystemSchedulerPhaseTests passed");
    return EXIT_SUCCESS;
}
