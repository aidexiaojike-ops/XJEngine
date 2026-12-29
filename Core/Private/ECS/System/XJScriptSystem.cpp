#include "ECS/System/XJScriptSystem.h"

#include <utility>

namespace XJ
{
    XJScriptSystem::XJScriptSystem(
        XJScene& scene,
        XJAssetRegistry& registry,
        std::unordered_map<XJAssetHandle, XJScriptAssetCacheEntry> preparedCache,
        XJScriptExecutionLimits limits,
        XJScriptNativeInvoker* nativeInvoker,
        std::shared_ptr<IXJScriptPhysicsService> physicsService)
        : mManager(scene, registry, std::move(preparedCache), limits, nativeInvoker, std::move(physicsService))
    {
    }

    XJScriptSystem::XJScriptSystem(
        XJScene& scene,
        XJAssetManager& assets,
        XJScriptExecutionLimits limits,
        XJScriptNativeInvoker* nativeInvoker,
        std::shared_ptr<IXJScriptPhysicsService> physicsService)
        : mManager(scene, assets, limits, nativeInvoker, std::move(physicsService))
    {
    }

    void XJScriptSystem::OnCreate()
    {
        mManager.Start();
    }

    void XJScriptSystem::OnUpdate(float deltaTime)
    {
        mManager.Update(deltaTime);
    }

    void XJScriptSystem::OnFixedUpdate(float fixedDeltaTime)
    {
        mManager.FixedUpdate(fixedDeltaTime);
    }

    void XJScriptSystem::OnDestroy()
    {
        mManager.Stop();
    }

    // 调度器在安全点调用，暂停时也能同步槽位。
    void XJScriptSystem::SynchronizeSlots()
    {
        mManager.SynchronizeSlots();
    }

    void XJScriptSystem::PublishInput(const XJInputState& input, bool enabled)
    {
        mManager.PublishInput(input, enabled);
    }

    void XJScriptSystem::BeginStatisticsFrame(uint64_t frameId)
    {
        mManager.BeginStatisticsFrame(frameId);
    }

    XJScriptStatistics XJScriptSystem::GetStatistics() const
    {
        return mManager.GetStatistics();
    }
}
