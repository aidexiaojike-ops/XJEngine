#ifndef XJ_SYSTEM_SCHEDULER_H
#define XJ_SYSTEM_SCHEDULER_H

#include "ECS/XJSystem.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace XJ
{
    struct XJSystemSchedulerConfig
    {
        float FixedDeltaTime = 1.0f / 60.0f;
        float MaxDeltaTime = 0.25f;

        // 防止卡顿帧产生无限 FixedUpdate。
        uint32_t MaxFixedStepsPerFrame = 8;
    };

    // 固定步进内的执行阶段。
    // 顺序固定为 PrePhysics -> Physics -> PostPhysics -> Default，
    // 与系统注册顺序无关，避免"谁先注册谁先跑"的脆弱依赖。
    enum class XJSystemPhase : uint8_t
    {
        PrePhysics = 0,// 脚本提交力/冲量/传送命令
        Physics,   //物理世界 Step
        PostPhysics,   // 触发事件派发
        Default   // 渲染、相机等与物理无关的系统
    };

    // 系统调度器：Start/Stop 管理生命周期，Update 驱动 OnUpdate + 固定步进 OnFixedUpdate。
    class XJSystemScheduler
    {
        public:
            using SafePointCallback = std::function<void()>;
            explicit XJSystemScheduler(XJSystemSchedulerConfig coffig = {});
            ~XJSystemScheduler();
            
            XJSystemScheduler(const XJSystemScheduler&) = delete;
            XJSystemScheduler& operator=(const XJSystemScheduler&) = delete;

            //重载加默认参数
            bool AddSystem(std::shared_ptr<XJSystem> system, XJSystemPhase phase = XJSystemPhase::Default);
            bool AddSystem(std::unique_ptr<XJSystem> system, XJSystemPhase phase = XJSystemPhase::Default);


             // 全部 OnCreate 成功后才进入 Running。
            bool Start();
            // 保证所有已经创建的 System 都收到 OnDestroy。
            void Stop() noexcept;
            void Update(float deltaTime);
            // Stop、删除 Systems、解除 SafePoint。
            void Clear() noexcept;
            // 仅在停止状态切换项目固定步设置，避免混用上次运行的累积时间。
            bool SetConfig(const XJSystemSchedulerConfig& config);
            bool SetSafePointCallback(SafePointCallback callback);


            bool IsRunning() const {return mRunning;}
            float GetFixedDeltaTime() const{ return mConfig.FixedDeltaTime; }
            uint32_t GetMaxFixedStepsPerFrame() const {return mConfig.MaxFixedStepsPerFrame;}

        private:
            bool ExecuteSafePoint() noexcept;
            void DestroyCreatedSystems() noexcept;

            XJSystemSchedulerConfig mConfig;
            std::vector<std::shared_ptr<XJSystem>> mSystems;
            SafePointCallback mSafePointCallback;
             // 已经开始执行 OnCreate 的系统数量。
            size_t mCreatedSystemCount = 0;

            // 更新顺序表：只记录下标和阶段，不额外持有系统所有权。
            // 生命周期仍由 mSystems 的顺序决定（Create 正序、Destroy 逆序）。
            struct UpdateEntry
            {
                XJSystemPhase Phase = XJSystemPhase::Default;
                size_t Index = 0;
            };

            std::vector<UpdateEntry> mUpdateOrder;

            float mFixedUpdateAccumulator = 0.0f;

            bool mRunning = false;
            bool mTransitioning = false;
            bool mUpdating = false;

    };
}
#endif
