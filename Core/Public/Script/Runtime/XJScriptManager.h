#ifndef XJ_SCRIPT_MANAGER_H
#define XJ_SCRIPT_MANAGER_H

#include "Asset/Loader/XJScriptAssetLoader.h"
#include "Diagnostics/XJPerformanceData.h"
#include "Script/Runtime/XJScriptRuntime.h"

#include <memory>
#include <unordered_map>

namespace XJ
{
    class XJAssetManager;
    class XJAssetRegistry;
    class XJScene;
    struct XJInputState;
    class IXJScriptPhysicsService;

    // 每个运行场景拥有独立的脚本实例，管理器借用场景与项目资产。
    class XJScriptManager final
    {
        public:
            XJScriptManager(
                XJScene& scene,
                XJAssetManager& assets,
                XJScriptExecutionLimits limits = {},
                XJScriptNativeInvoker* nativeInvoker = nullptr,
                std::shared_ptr<IXJScriptPhysicsService> physicsService = nullptr);

            XJScriptManager(
                XJScene& scene,
                XJAssetRegistry& registry,
                std::unordered_map<XJAssetHandle, XJScriptAssetCacheEntry> preparedCache = {},
                XJScriptExecutionLimits limits = {},
                XJScriptNativeInvoker* nativeInvoker = nullptr,
                std::shared_ptr<IXJScriptPhysicsService> physicsService = nullptr);

            ~XJScriptManager();

            XJScriptManager(const XJScriptManager&) = delete;
            XJScriptManager& operator=(const XJScriptManager&) = delete;

            void Start();
            void Stop();
            void Update(float deltaTime);
            void FixedUpdate(float fixedDeltaTime);

            // 只在主线程、VM 未执行时同步新增、禁用、替换和移除的脚本。
            void SynchronizeSlots();
            void PublishInput(const XJInputState& input, bool enabled);

            void BeginStatisticsFrame(uint64_t frameId);
            XJScriptStatistics GetStatistics() const;

        private:
            class Impl;
            std::unique_ptr<Impl> mImpl;
    };
}

#endif
