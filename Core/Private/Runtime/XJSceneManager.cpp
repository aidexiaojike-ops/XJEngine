#include "Runtime/XJSceneManager.h"

#include "Asset/Instantiation/XJSceneInstantiator.h"
#include "Asset/Serialization/XJSceneAssetSerializer.h"
#include "Asset/XJAssetManager.h"
#include "Asset/XJSceneRuntimeUtil.h"
#include "Camera/XJCameraFactory.h"
#include "ECS/Component/XJCameraComponent.h"
#include "ECS/System/XJScriptSystem.h"
#include "ECS/System/XJSystemScheduler.h"
#include "ECS/XJEntity.h"
#include "ECS/XJScene.h"
#include "Physics/XJPhysicsSystem.h"
#include "Render/Resource/XJRenderResourceManager.h"
#include "Script/Host/XJEcsScriptPhysicsService.h"

#include <spdlog/spdlog.h>
#include <utility>

namespace XJ
{
    namespace
    {
        // 系统回调执行期间不能卸载场景，否则调度器仍在访问已释放的系统。
        struct SceneOperation
        {
            explicit SceneOperation(bool& busy) : Busy(busy) { Busy = true; }
            ~SceneOperation() { Busy = false; }
            bool& Busy;
        };
    }

    struct XJSceneManager::Runtime
    {
        // 逆序析构：调度器先停止，脚本清理时物理服务和场景仍然有效。
        XJSceneInstantiateContext Context;
        XJScene Scene;
        XJUUID CameraId{0};
        std::shared_ptr<XJPhysicsSystem> Physics;
        std::shared_ptr<XJEcsScriptPhysicsService> PhysicsService;
        std::shared_ptr<XJScriptSystem> Scripts;
        XJSystemScheduler Scheduler;
    };

    XJSceneManager::XJSceneManager() = default;

    XJSceneManager::~XJSceneManager()
    {
        UnloadScene();
    }

    bool XJSceneManager::InstantiateInto(
        const XJSceneAsset& asset, XJAssetHandle handle,
        XJScene& scene, XJSceneInstantiateContext& context)
    {
        context.TargetSceneModified = false;
        if (!context.Registry || (context.Resources &&
            context.Resources->GetRegistry() != context.Registry))
            return false;

        // 同一项目复用 GPU 缓存，每个场景单独建立材质作用域和实体映射。
        XJSceneInstantiateContext next;
        next.Registry = context.Registry;
        next.Resources = context.Resources;
        next.RequireCompiledScripts = context.RequireCompiledScripts;
        if (handle)
            next.SourceScene = {handle, XJAssetType::Scene};

        context.EntityMap.clear();
        if (!XJSceneInstantiator::Instantiate(asset, scene, &next))
        {
            context.TargetSceneModified = next.TargetSceneModified;
            return false;
        }

        context = std::move(next);
        return true;
    }

    bool XJSceneManager::LoadScene(
        XJAssetHandle handle, XJRenderResourceManager& resources, const XJPhysicsSettings& settings)
    {
        if (mBusy || !handle || !resources.IsInitialized() || !resources.GetAssets())
            return false;

        SceneOperation operation(mBusy);
        const auto asset = resources.GetAssets()->LoadScene(handle);
        return asset && StartScene(*asset, handle, resources, settings);
    }

    bool XJSceneManager::CloneScene(
        const XJScene& source, XJRenderResourceManager& resources, const XJPhysicsSettings& settings)
    {
        if (mBusy || !resources.IsInitialized() || !resources.GetAssets())
            return false;

        SceneOperation operation(mBusy);
        // Play 使用当前内存快照，包含未保存的编辑结果，排除停用实体。
        const auto snapshot = XJSceneAssetSerializer::BuildFromScene(source, true);
        return snapshot && StartScene(*snapshot, 0, resources, settings);
    }

    bool XJSceneManager::StartScene(
        const XJSceneAsset& asset, XJAssetHandle handle,
        XJRenderResourceManager& resources, const XJPhysicsSettings& settings)
    {
        auto next = std::make_unique<Runtime>();
        XJSystemSchedulerConfig config;
        config.FixedDeltaTime = settings.FixedDeltaTime;
        config.MaxFixedStepsPerFrame = settings.MaxFixedStepsPerFrame;
        if (!settings.IsValid() || !next->Scheduler.SetConfig(config))
        {
            spdlog::error("Invalid physics or scheduler settings.");
            return false;
        }

        auto& scene = next->Scene;
        next->Context.Registry = resources.GetRegistry();
        next->Context.Resources = &resources;
        next->Context.RequireCompiledScripts = true;
        if (!InstantiateInto(asset, handle, scene, next->Context))
            return false;

        auto* camera = XJSceneRuntimeUtil::FindPrimaryCameraEntity(scene);
        if (!camera)
            camera = XJCameraFactory::Create(scene, "GameCamera");
        if (!camera)
            return false;
        next->CameraId = camera->XJGetUUID();

        next->Physics = std::make_shared<XJPhysicsSystem>(scene, settings.World);
        next->PhysicsService = std::make_shared<XJEcsScriptPhysicsService>(scene, next->Physics.get());
        next->Physics->SetContactEventSink(
            [weak = std::weak_ptr<XJEcsScriptPhysicsService>(next->PhysicsService)](
                const std::vector<XJPhysicsContactEvent>& events)
            {
                if (auto service = weak.lock())
                {
                    service->ClearContactEvents();
                    for (const auto& event : events)
                        service->PushContactEvent(event);
                }
            });

        next->Scripts = std::make_shared<XJScriptSystem>(
            scene, *resources.GetAssets(), XJScriptExecutionLimits{}, nullptr, next->PhysicsService);
        next->Scripts->BeginStatisticsFrame(mStatisticsFrameId);

        // 注册顺序决定创建和逆序销毁；固定步按阶段先执行脚本，再推进物理。
        auto& scheduler = next->Scheduler;
        if (!scheduler.AddSystem(next->Physics, XJSystemPhase::Physics) ||
            !scheduler.AddSystem(next->Scripts, XJSystemPhase::PrePhysics))
            return false;

        for (const auto& factory : mSystemFactories)
        {
            if (!scheduler.AddSystem(factory(scene)))
            {
                spdlog::error("Runtime system registration failed.");
                return false;
            }
        }

        // Runtime 地址稳定。Scheduler 先于 Scene 和 Scripts 销毁。
        if (!scheduler.SetSafePointCallback([runtime = next.get()]()
            {
                runtime->Scene.FlushDestroyQueue();
                runtime->Scripts->SynchronizeSlots();
            }))
            return false;

        if (!scheduler.Start())
        {
            if (!mActive)
                mCachedScriptStatistics = next->Scripts->GetStatistics();
            return false;
        }

        // 新场景启动成功后才替换旧场景，失败时由局部对象逆序清理。
        mActive.swap(next);
        return true;
    }

    XJEntity* XJSceneManager::InstantiatePrefab(XJAssetHandle handle, const glm::dvec3& position)
    {
        // 只在帧间追加，避免在脚本或物理系统遍历组件时修改场景。
        if (mBusy || !mActive)
            return nullptr;

        SceneOperation operation(mBusy);
        return XJSceneInstantiator::AppendPrefab(mActive->Scene, handle, position, mActive->Context);
    }

    void XJSceneManager::UnloadScene()
    {
        if (mBusy || !mActive)
            return;

        SceneOperation operation(mBusy);
        mActive->Scheduler.Clear();
        mCachedScriptStatistics = mActive->Scripts->GetStatistics();
        mActive.reset();
    }

    XJScene* XJSceneManager::GetScene() const
    {
        return mActive ? &mActive->Scene : nullptr;
    }

    XJEntity* XJSceneManager::GetCamera() const
    {
        return mActive ? mActive->Scene.FindEntityByUUID(mActive->CameraId) : nullptr;
    }

    bool XJSceneManager::RegisterSystemFactory(SystemFactory factory)
    {
        if (mBusy || mActive || !factory)
            return false;
        mSystemFactories.push_back(std::move(factory));
        return true;
    }

    void XJSceneManager::ClearSystemFactories()
    {
        if (!mBusy && !mActive)
            mSystemFactories.clear();
    }

    void XJSceneManager::Update(float deltaTime)
    {
        if (mBusy || !mActive)
            return;
        SceneOperation operation(mBusy);
        mActive->Scheduler.Update(deltaTime);
    }

    void XJSceneManager::SynchronizeScripts()
    {
        if (mBusy || !mActive)
            return;
        SceneOperation operation(mBusy);
        mActive->Scripts->SynchronizeSlots();
    }

    void XJSceneManager::PublishScriptInput(const XJInputState& input, bool enabled)
    {
        if (mActive)
            mActive->Scripts->PublishInput(input, enabled);
    }

    void XJSceneManager::BeginStatisticsFrame(uint64_t frameId)
    {
        mStatisticsFrameId = frameId;
        mCachedScriptStatistics = {};
        mCachedScriptStatistics.FrameId = frameId;
        if (mActive)
            mActive->Scripts->BeginStatisticsFrame(frameId);
    }

    XJScriptStatistics XJSceneManager::GetScriptStatistics() const
    {
        return mActive ? mActive->Scripts->GetStatistics() : mCachedScriptStatistics;
    }

    XJPhysicsStatistics XJSceneManager::GetPhysicsStatistics() const
    {
        return mActive ? mActive->Physics->GetStatistics() : XJPhysicsStatistics{};
    }

    void XJSceneManager::GetPhysicsWire(XJPhysicsDebugFrame& frame) const
    {
        frame.Lines.clear();
        frame.Dropped = 0;
        auto* camera = GetCamera();
        if (camera && camera->HasComponent<XJCameraComponent>())
            mActive->Physics->CollectDebugLines(camera->GetComponent<XJCameraComponent>().XJGetPosition(), frame);
    }
}
