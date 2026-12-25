#include "Runtime/XJEditorPlayController.h"

#include "Asset/Instantiation/XJSceneInstantiator.h"
#include "Asset/Serialization/XJSceneAssetSerializer.h"
#include "Asset/XJAssetRegistry.h"
#include "Asset/XJSceneRuntimeUtil.h"
#include "ECS/Component/XJCameraComponent.h"
#include "ECS/Component/XJTransformComponent.h"
#include "ECS/System/XJSystemScheduler.h"
#include "ECS/System/XJScriptSystem.h"
#include "ECS/XJEntity.h"
#include "ECS/XJScene.h"
#include "Physics/XJPhysicsSystem.h"
#include "Render/Resource/XJRenderResourceManager.h"
#include "Script/Host/XJEcsScriptPhysicsService.h"

#include <spdlog/spdlog.h>

#include <utility>
#include <vector>

namespace XJ
{
    class XJEditorPlayController::Impl
    {
        public:
            uint64_t StatisticsFrameId = 0;
            XJScriptStatistics CachedScriptStatistics;

            XJSceneInstantiateContext RuntimeInstantiateContext;
            std::unique_ptr<XJScene> RuntimeScene;
            XJSystemScheduler Scheduler;
            std::vector<SystemFactory> SystemFactories;
            XJUUID RuntimeCameraId{0};
            XJEditorPlayState State = XJEditorPlayState::Edit;
            std::shared_ptr<XJScriptSystem> Scripts;
            std::shared_ptr<XJPhysicsSystem> Physics;
            std::shared_ptr<XJEcsScriptPhysicsService> PhysicsService;
    };

    XJEditorPlayController::XJEditorPlayController()
        : mImpl(std::make_unique<Impl>())
    {
    }

    XJEditorPlayController::~XJEditorPlayController()
    {
        Stop();
    }

    bool XJEditorPlayController::Start(
        const XJScene& editorScene,
        XJAssetRegistry& registry,
        XJRenderResourceManager& resources,
        const XJPhysicsSettings& physicsSettings)
    {
        if (mImpl->State != XJEditorPlayState::Edit || !resources.IsInitialized() ||
            resources.GetRegistry() != &registry)
            return false;

        // 同一份设置驱动脚本和物理固定步，物理世界只负责推进单步。
        XJSystemSchedulerConfig schedulerConfig;
        schedulerConfig.FixedDeltaTime = physicsSettings.FixedDeltaTime;
        schedulerConfig.MaxFixedStepsPerFrame = physicsSettings.MaxFixedStepsPerFrame;
        if (!physicsSettings.IsValid() || !mImpl->Scheduler.SetConfig(schedulerConfig))
        {
            spdlog::error("Play failed: invalid physics or scheduler settings.");
            return false;
        }

        std::shared_ptr<XJSceneAsset> snapshot = XJSceneAssetSerializer::BuildFromScene(editorScene, true);
        if (!snapshot)
        {
            spdlog::error("Play failed: editor scene snapshot could not be created.");
            return false;
        }

        auto candidateScene = std::make_unique<XJScene>();
        XJSceneInstantiateContext context;
        context.Registry = &registry;
        // 复用编辑器 GPU 缓存。新上下文的材质作用域仅属于本次 Play。
        context.Resources = &resources;
        context.RequireCompiledScripts = true;

        if (!XJSceneInstantiator::Instantiate(*snapshot, *candidateScene, &context))
        {
            spdlog::error("Play failed: runtime scene clone could not be instantiated.");
            return false;
        }

        XJEntity* runtimeCamera = XJSceneRuntimeUtil::FindPrimaryCameraEntity(*candidateScene);
        if (!runtimeCamera)
        {
            runtimeCamera = candidateScene->CreateEntityWithTransform("GameCamera");
            if (!runtimeCamera)
                return false;

            auto& transform = runtimeCamera->GetComponent<XJTransformComponent>();
            transform.SetLocalTRSEuler({0.0, 1.5, 3.0}, {0.0, 0.0, 0.0}, {1.0, 1.0, 1.0});

            auto& camera = runtimeCamera->AddComponent<XJCameraComponent>();
            camera.XJSetFov(60.0f);
            camera.XJSetNear(0.1f);
            camera.XJSetFar(100.0f);
        }

        // 创建顺序：物理 -> 脚本 -> 工厂系统。
        // 销毁顺序是逆序，所以脚本 OnDestroy 时物理世界仍然有效。
        auto physicsSystem = std::make_shared<XJPhysicsSystem>(*candidateScene, physicsSettings.World);
        auto physicsService =
            std::make_shared<XJEcsScriptPhysicsService>(*candidateScene, physicsSystem.get());

        // 接触事件 -> 脚本收件箱。放在物理系统这一侧，避免脚本系统知道接触细节。
        physicsSystem->SetContactEventSink(
            [weak = std::weak_ptr<XJEcsScriptPhysicsService>(physicsService)](
                const std::vector<XJPhysicsContactEvent>& events)
            {
                auto service = weak.lock();
                if (!service)
                    return;

                service->ClearContactEvents();
                for (const auto& event : events)
                    service->PushContactEvent(event);
            });

        auto scriptSystem = std::make_shared<XJScriptSystem>(
            *candidateScene,
            registry,
            std::move(context.ScriptCache),
            XJScriptExecutionLimits{},
            nullptr,
            physicsService);
        scriptSystem->BeginStatisticsFrame(mImpl->StatisticsFrameId);

        // 更新顺序由 phase 决定，与创建/注册顺序无关：
        //   PrePhysics  脚本提交命令
        //   Physics     物理 Step + 写回 + 收集接触
        //   Default     相机/渲染等其他系统
        std::vector<std::pair<std::shared_ptr<XJSystem>, XJSystemPhase>> systems;
        systems.reserve(mImpl->SystemFactories.size() + 2);
        systems.emplace_back(physicsSystem, XJSystemPhase::Physics);
        systems.emplace_back(scriptSystem, XJSystemPhase::PrePhysics);

        for (const SystemFactory& factory : mImpl->SystemFactories)
        {
            if (!factory)
                continue;

            std::shared_ptr<XJSystem> system = factory(*candidateScene);
            if (!system)
            {
                spdlog::error("Play failed: a runtime system factory returned null.");
                return false;
            }
            systems.emplace_back(std::move(system), XJSystemPhase::Default);
        }

        // 到这里所有可失败准备都已成功，再提交 RuntimeScene 和 Scheduler。
        mImpl->RuntimeCameraId = runtimeCamera->XJGetUUID();
        mImpl->RuntimeScene = std::move(candidateScene);
        mImpl->Scheduler.Clear();
        for (auto& entry : systems)
        {
            if (!mImpl->Scheduler.AddSystem(std::move(entry.first), entry.second))
            {
                spdlog::error(
                    "Play failed: runtime system "
                    "could not be registered.");

                mImpl->Scheduler.Clear();
                mImpl->RuntimeScene.reset();
                mImpl->RuntimeCameraId = XJUUID{0};
                return false;
            }
        }
        XJScene* runtimeScene = mImpl->RuntimeScene.get();
        std::weak_ptr<XJScriptSystem> weakScripts = scriptSystem;

        if (!mImpl->Scheduler.SetSafePointCallback(
                [runtimeScene, weakScripts]()
                {
                    runtimeScene->FlushDestroyQueue();

                    if (auto scripts = weakScripts.lock())
                        scripts->SynchronizeSlots();
                }))
        {
            spdlog::error("Play failed: scheduler safe point could not be configured.");
            mImpl->Scheduler.Clear();
            mImpl->RuntimeScene.reset();
            mImpl->RuntimeCameraId = XJUUID{0};
            return false;
        }

        if (!mImpl->Scheduler.Start())
        {
            spdlog::error("Play failed: scheduler could not start.");

            mImpl->Scheduler.Clear();
            mImpl->CachedScriptStatistics = scriptSystem->GetStatistics();
            mImpl->RuntimeScene.reset();
            mImpl->RuntimeCameraId = XJUUID{0};
            return false;
        }
        mImpl->Scripts = std::move(scriptSystem);
        mImpl->Physics = physicsSystem;
        mImpl->PhysicsService = physicsService;
        mImpl->RuntimeInstantiateContext = std::move(context);
        mImpl->State = XJEditorPlayState::Playing;
        return true;
    }

    bool XJEditorPlayController::Pause()
    {
        if (mImpl->State != XJEditorPlayState::Playing)
            return false;
        mImpl->State = XJEditorPlayState::Paused;
        return true;
    }

    bool XJEditorPlayController::Resume()
    {
        if (mImpl->State != XJEditorPlayState::Paused)
            return false;
        mImpl->State = XJEditorPlayState::Playing;
        return true;
    }

    void XJEditorPlayController::SynchronizeScripts()
    {
        if (mImpl->Scripts)
            mImpl->Scripts->SynchronizeSlots();
    }


    void XJEditorPlayController::Update(float deltaTime)
    {
        if (mImpl->State == XJEditorPlayState::Playing)
        {
            mImpl->Scheduler.Update(deltaTime);
        }
        else if (mImpl->State == XJEditorPlayState::Paused)
        {
            SynchronizeScripts();
            if (mImpl->RuntimeScene)
                mImpl->RuntimeScene->FlushDestroyQueue();
        }
    }

    void XJEditorPlayController::Stop()
    {
        mImpl->Scheduler.Clear();

        if (mImpl->Scripts)
            mImpl->CachedScriptStatistics = mImpl->Scripts->GetStatistics();

        mImpl->Scripts.reset();
        // 先释放脚本门面，再释放物理系统，最后释放场景：
        // PhysicsService 持有 XJPhysicsSystem* 裸指针。
        mImpl->PhysicsService.reset();
        mImpl->Physics.reset();
        mImpl->RuntimeScene.reset();
        mImpl->RuntimeInstantiateContext = {};
        mImpl->RuntimeCameraId = XJUUID{0};
        mImpl->State = XJEditorPlayState::Edit;
    }

    bool XJEditorPlayController::RegisterSystemFactory(SystemFactory factory)
    {
        if (!factory || mImpl->State != XJEditorPlayState::Edit)
            return false;
        mImpl->SystemFactories.push_back(std::move(factory));
        return true;
    }

    void XJEditorPlayController::ClearSystemFactories()
    {
        if (mImpl->State == XJEditorPlayState::Edit)
            mImpl->SystemFactories.clear();
    }

    XJEditorPlayState XJEditorPlayController::GetState() const { return mImpl->State; }
    XJScene* XJEditorPlayController::GetRuntimeScene() const { return mImpl->RuntimeScene.get(); }
    XJPhysicsStatistics XJEditorPlayController::GetPhysicsStatistics() const {
        return mImpl->Physics ? mImpl->Physics->GetStatistics() : XJPhysicsStatistics{};
    }

    void XJEditorPlayController::GetPhysicsWire(XJPhysicsDebugFrame& frame) const {
        frame.Lines.clear(); frame.Dropped = 0;
        auto* entity = GetRuntimeCamera();
        if (!mImpl->Physics || !entity || !entity->HasComponent<XJCameraComponent>()) return;
        auto& camera = entity->GetComponent<XJCameraComponent>();
        mImpl->Physics->CollectDebugLines(camera.XJGetPosition(), frame);
    }

    XJEntity* XJEditorPlayController::GetRuntimeCamera() const
    {
        return mImpl->RuntimeScene ? mImpl->RuntimeScene->FindEntityByUUID(mImpl->RuntimeCameraId) : nullptr;
    }

    void XJEditorPlayController::BeginStatisticsFrame(uint64_t frameId)
    {
        mImpl->StatisticsFrameId = frameId;
        mImpl->CachedScriptStatistics = {};
        mImpl->CachedScriptStatistics.FrameId = frameId;

        if (mImpl->Scripts)
            mImpl->Scripts->BeginStatisticsFrame(frameId);
    }

    XJScriptStatistics XJEditorPlayController::GetScriptStatistics() const
    {
        return mImpl->Scripts
            ? mImpl->Scripts->GetStatistics()
            : mImpl->CachedScriptStatistics;
    }

    void XJEditorPlayController::PublishScriptInput(const XJInputState& input, bool enabled)
    {
        if (!mImpl->Scripts)
            return;

        mImpl->Scripts->PublishInput(
            input,
            enabled &&
            mImpl->State == XJEditorPlayState::Playing);
    }
}
