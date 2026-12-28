#ifndef XJ_SCRIPT_SYSTEM_H
#define XJ_SCRIPT_SYSTEM_H

#include "Asset/Loader/XJScriptAssetLoader.h"
#include "ECS/XJSystem.h"
#include "Script/Runtime/XJScriptRuntime.h"
#include "Diagnostics/XJPerformanceData.h"

#include <memory>
#include <unordered_map>
//负责为 RuntimeScene 创建脚本实例并驱动生命周期
namespace XJ
{
    class XJAssetRegistry;
    class XJAssetManager;
    class XJScene;
    struct XJInputState;
    class IXJScriptPhysicsService;

    
    class XJScriptSystem final
        : public XJSystem
    {
        public:

            ~XJScriptSystem() override;

            void BeginStatisticsFrame(uint64_t frameId);
            XJScriptStatistics GetStatistics() const;

            void OnCreate() override;
            void OnUpdate(float deltaTime) override;
            void OnFixedUpdate(
                float fixedDeltaTime) override;
            void OnDestroy() override;
            // 必须在主线程、VM 未执行时调用。暂停状态也可以调用。
            void SynchronizeSlots();
            void PublishInput(const XJInputState& input, bool enabled);

            // 运行时借用项目资产，VM 实例和字段仍由当前 World 独立持有。
            XJScriptSystem(XJScene& scene, XJAssetManager& assets,
                           XJScriptExecutionLimits limits = {},
                           XJScriptNativeInvoker* nativeInvoker = nullptr,
                           std::shared_ptr<IXJScriptPhysicsService> physicsService = nullptr);

            XJScriptSystem(
                XJScene& scene,
                XJAssetRegistry& registry,
                std::unordered_map<XJAssetHandle, XJScriptAssetCacheEntry> preparedCache = {},
                XJScriptExecutionLimits limits = {},
                XJScriptNativeInvoker* nativeInvoker = nullptr,
                std::shared_ptr<IXJScriptPhysicsService> physicsService = nullptr);
        private:
            class Impl;
            std::unique_ptr<Impl> mImpl;
    };
}

#endif
