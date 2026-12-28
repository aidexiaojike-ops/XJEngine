#include "Runtime/XJEditorRuntime.h"
#include "Runtime/XJEditorPlayController.h"
#include "Physics/XJPhysicsSystem.h"
#include "Services/XJPhysicsSettingsService.h"

#include "Asset/XJAssetRegistry.h"
#include "Asset/Metadata/XJAssetMetadataPath.h"
#include "Asset/Metadata/XJAssetMetadataSerializer.h"
#include "Asset/Metadata/XJPersistentAssetHandleGenerator.h"

#include "Render/XJEditorFrameRenderer.h"
#include "Workspace/XJEditorWorkspace.h"
#include "Render/XJEditorRenderResources.h"
#include "Runtime/XJProjectContext.h"

#include "Edit/XJGlfwWindow.h"
#include "Graphic/XJVulkanDevice.h"
#include "Render/XJRenderContext.h"
#include "ECS/XJEntity.h"
#include "ECS/Component/XJScriptComponent.h"
#include "ECS/XJScene.h"
#include "Graphic/VulkanCommon.h"
#include "UI/XJEditorUIHost.h"
#include "UI/Viewports/XJEditorViewportSystem.h"
#include "UI/Viewports/XJGamePreview.h"
#include "Input/XJEditorInputBindings.h"
#include "Input/XJInput.h"

#include <imgui.h>
#include <GLFW/glfw3.h>

#include "Runtime/XJEditorPlayState.h"
#include "UI/XJEditorUIState.h"
#include "Services/XJEditorViewportDisplayService.h"
#include "Controllers/XJEditorViewportDisplayController.h"


#include <spdlog/spdlog.h>
#include <utility>
#include <unordered_set>
#include <vector>

namespace XJ
{
    namespace
    {
#ifndef NDEBUG
        bool RunAssetMetadataSelfTest(
            const std::filesystem::path& projectResourceRoot)
        {
            // 使用独立虚拟源路径，绝不覆盖 Monkey.glb 等真实资产的永久身份。
            const std::filesystem::path testAssetPath =
                projectResourceRoot / "Config/XJAssetMetadata.selftest";
            const std::filesystem::path testMetadataPath =
                BuildAssetMetadataPath(testAssetPath);

            auto cleanup = [&]()
            {
                std::error_code ec;
                std::filesystem::remove(testMetadataPath, ec);
                if (ec)
                {
                    spdlog::warn(
                        "Asset metadata self-test cleanup failed '{}': {}",
                        testMetadataPath.string(),
                        ec.message());
                }
            };

            cleanup();

            const XJAssetMetadataLoadResult missingResult =
                XJAssetMetadataSerializer::Load(testAssetPath);
            if (missingResult.Status != XJAssetMetadataLoadStatus::NotFound)
            {
                spdlog::error("Asset metadata self-test failed: missing file did not return NotFound.");
                cleanup();
                return false;
            }

            XJAssetMetadata expected;
            expected.Handle = 0x123456789ull;
            expected.Type = XJAssetType::Mesh;
            expected.Importer = "SelfTestImporter";
            expected.ImporterVersion = 7;

            std::string saveError;
            if (!XJAssetMetadataSerializer::Save(testAssetPath, expected, &saveError))
            {
                spdlog::error("Asset metadata self-test save failed: {}", saveError);
                cleanup();
                return false;
            }

            const XJAssetMetadataLoadResult loadedResult =
                XJAssetMetadataSerializer::Load(testAssetPath);
            if (!loadedResult.Succeeded())
            {
                spdlog::error("Asset metadata self-test load failed: {}", loadedResult.Error);
                cleanup();
                return false;
            }

            const XJAssetMetadata& actual = *loadedResult.Metadata;
            const bool fieldsMatch =
                actual.Version == expected.Version &&
                actual.Handle == expected.Handle &&
                actual.Type == expected.Type &&
                actual.Importer == expected.Importer &&
                actual.ImporterVersion == expected.ImporterVersion;

            XJAssetMetadata invalidRuntimeMetadata = expected;
            invalidRuntimeMetadata.Handle = XJAsset::RuntimeHandleBit | 99ull;
            const bool rejectedRuntimeHandle =
                !XJAssetMetadataSerializer::Save(testAssetPath, invalidRuntimeMetadata);

            cleanup();

            if (!fieldsMatch || !rejectedRuntimeHandle)
            {
                spdlog::error(
                    "Asset metadata self-test failed: fieldsMatch={}, rejectedRuntimeHandle={}.",
                    fieldsMatch,
                    rejectedRuntimeHandle);
                return false;
            }

            spdlog::debug("Asset metadata serializer self-test passed.");
            return true;
        }

        bool RunPersistentAssetHandleSelfTest()
        {
            constexpr uint32_t sampleCount = 4096;
            std::unordered_set<XJAssetHandle> generatedHandles;
            generatedHandles.reserve(sampleCount);

            for (uint32_t index = 0; index < sampleCount; ++index)
            {
                const XJAssetHandle handle =
                    XJPersistentAssetHandleGenerator::GenerateCandidate();

                if (handle == XJAsset::InvalidHandle || XJAsset::IsRuntimeHandle(handle))
                {
                    spdlog::error("Persistent handle self-test generated an invalid handle.");
                    return false;
                }

                if (!generatedHandles.insert(handle).second)
                {
                    spdlog::error("Persistent handle self-test detected a duplicate.");
                    return false;
                }
            }

            uint32_t callbackCount = 0;
            const auto uniqueHandle = XJPersistentAssetHandleGenerator::GenerateUnique(
                [&callbackCount](XJAssetHandle)
                {
                    ++callbackCount;
                    return callbackCount > 3;
                },
                8);

            if (!uniqueHandle || callbackCount != 4)
            {
                spdlog::error("Persistent handle unique-generation self-test failed.");
                return false;
            }

            spdlog::debug(
                "Persistent asset handle self-test passed: {} unique samples.",
                generatedHandles.size());
            return true;
        }

#endif
    }

    class XJEditorRuntime::Impl
    {
        public:
            XJGlfwWindow* Window = nullptr;
            XJRenderContext* RenderContext = nullptr;
            XJScene* Scene = nullptr;
            std::optional<uint64_t> CachedPhysicsPreview;
            std::optional<uint64_t> CachedSceneWire;
            XJEditorProjectConfig Config;
            XJPhysicsSettings PhysicsSettings;
            // Runtime 按初始化依赖顺序拥有顶层子系统。
            std::unique_ptr<XJProjectContext> Project;
            std::unique_ptr<XJEditorRenderResources> Resources;
            uint32_t ResourceCollectFrame = 0;
            std::unique_ptr<XJEditorFrameRenderer> FrameRenderer;
            std::unique_ptr<XJEditorWorkspace> Workspace;
            std::unique_ptr<XJEditorUIHost> UI;
            std::unique_ptr<XJEditorViewportSystem> Viewports;
            std::unique_ptr<XJEditorInputBindings> Input;
            std::unique_ptr<XJEditorPlayController> PlayController;
            bool HasPendingPlayRequest = false;
            XJEditorPlayState PendingPlayState = XJEditorPlayState::Edit;

            std::unique_ptr<XJEditorViewportDisplayService> DisplayService;
            std::unique_ptr<XJEditorViewportDisplayController> DisplayController;

            std::function<uint64_t()> ReadCurrentFrameId;

            std::function<XJCompletedFrameStatistics()>
                ReadCompletedFrameStatistics;

            uint64_t StatisticsFrameId = 0;
            XJEditorPerformanceSample PendingPerformance;
            bool HasPendingPerformance = false;

            bool BeginPlay()
            {
                if (!PlayController || !Scene || !Workspace || !Viewports || !Resources)
                    return false;

                if (PlayController->GetState() == XJEditorPlayState::Playing)
                    return true;

                if (PlayController->GetState() == XJEditorPlayState::Paused)
                {
                    if (!PlayController->Resume())
                        return false;
                    Workspace->SetMode(XJEditorWorkspaceMode::PlayReadOnly);
                    Viewports->SetPlayState(XJEditorPlayState::Playing);
                    return true;
                }

                Workspace->CancelTransformInteraction();
                XJAssetRegistry* registry = Workspace->GetUIState().AssetRegistry;
                if (!registry || !PlayController->Start(
                        *Scene,
                        *registry,
                        Resources->GetManager(),
                        PhysicsSettings))
                {
                    // GamePreview 不再乐观改变状态；失败时显式保持权威 Edit 状态。
                    Workspace->SetMode(XJEditorWorkspaceMode::Edit);
                    Viewports->SetPlayState(XJEditorPlayState::Edit);
                    spdlog::error("Play mode failed to start.");
                    return false;
                }

                Viewports->BeginPlay(
                    PlayController->GetRuntimeScene(),
                    PlayController->GetRuntimeCamera());
                Workspace->SetMode(XJEditorWorkspaceMode::PlayReadOnly);
                Workspace->SetRuntimeScene(PlayController->GetRuntimeScene());
                Viewports->SetPlayState(XJEditorPlayState::Playing);
                spdlog::info("Play mode started.");
                return true;
            }

            bool PausePlay()
            {
                if (!PlayController || !PlayController->Pause())
                    return false;
                if (Workspace)
                    Workspace->SetMode(XJEditorWorkspaceMode::PlayReadOnly);
                if (Viewports)
                    Viewports->SetPlayState(XJEditorPlayState::Paused);
                return true;
            }

            void StopPlay()
            {
                if (!PlayController || PlayController->GetState() == XJEditorPlayState::Edit)
                    return;

                if (Workspace)
                    Workspace->SetRuntimeScene(nullptr);

                // 必须先解除 Viewport 的 RuntimeScene/Camera 引用，再销毁克隆。
                if (Viewports)
                {
                    Viewports->EndPlay();
                    Viewports->SetPlayState(XJEditorPlayState::Edit);
                }

                PlayController->Stop();
                if (Resources && Resources->IsInitialized())
                    Resources->GetManager().CollectGarbage();
                if (Workspace)
                    Workspace->SetMode(XJEditorWorkspaceMode::Edit);
                spdlog::info("Play mode stopped.");
            }
            void ApplyRuntimeScriptRequests()
            {
                if(!Workspace || !PlayController)
                    return;

                auto& state = Workspace->GetUIState();
                auto commands = std::move(state.RuntimeScriptRequests);
                state.RuntimeScriptRequests.clear();

                XJScene* scene = PlayController->GetRuntimeScene();
                if(!state.RuntimeInspection || !scene)
                    return;

                for(const auto& command : commands)
                {
                    XJEntity* entity = scene->FindEntityByUUID(XJUUID(command.EntityId));

                    if(!entity)
                        continue;

                    bool changed = false;

                    switch (command.Operation)
                    {
                        case XJRuntimeScriptOperation::AddComponent:
                            if (!entity->HasComponent<XJScriptComponent>())
                            {
                                entity->AddComponent<XJScriptComponent>();
                                changed = true;
                            }
                            break;

                        case XJRuntimeScriptOperation::RemoveComponent:
                            if (entity->HasComponent<XJScriptComponent>())
                            {
                                entity->RemoveComponent<XJScriptComponent>();
                                changed = true;
                            }
                            break;
                        case XJRuntimeScriptOperation::AddSlot:
                        case XJRuntimeScriptOperation::ReplaceScript:
                        {
                            if (!entity->HasComponent<XJScriptComponent>() ||
                                !state.AssetRegistry)
                            {
                                break;
                            }

                            const auto meta =
                                state.AssetRegistry->GetMeta(command.ScriptAsset);

                            if (!meta || meta->Type != XJAssetType::Script)
                                break;

                            auto& scripts = entity->GetComponent<XJScriptComponent>();
                            const XJAssetRef reference{
                                command.ScriptAsset, XJAssetType::Script};

                            if (command.Operation == XJRuntimeScriptOperation::AddSlot)
                                changed = scripts.AddSlot(reference) != nullptr;
                            else
                                changed = scripts.SetSlotScript(
                                    XJUUID{command.SlotId}, reference);

                            break;
                        }
                        case XJRuntimeScriptOperation::RemoveSlot:
                            if (entity->HasComponent<XJScriptComponent>())
                            {
                                changed = entity->GetComponent<XJScriptComponent>()
                                    .RemoveSlot(XJUUID{command.SlotId});
                            }
                            break;
                        case XJRuntimeScriptOperation::SetEnabled:
                            if (entity->HasComponent<XJScriptComponent>())
                            {
                                changed = entity->GetComponent<XJScriptComponent>()
                                    .SetSlotEnabled(
                                        XJUUID{command.SlotId}, command.Enabled);
                            }
                            break;
                    }
                     // 每条命令独立生效，禁用再启用不会被合并成无操作。
                    if (changed)
                        PlayController->SynchronizeScripts();

                }
            }

            bool Initialized = false;
            bool UIInitialized = false;
    };

    XJEditorRuntime::XJEditorRuntime()
        : mImpl(std::make_unique<Impl>())
    {
    }

    XJEditorRuntime::~XJEditorRuntime()
    {
        Shutdown();
    }

    bool XJEditorRuntime::Init(const XJEditorRuntimeInitInfo& info)
    {
        Shutdown();

        if (!info.ReadCurrentFrameId || !info.ReadCompletedFrameStatistics)
        {
            spdlog::error("Editor runtime requires frame statistics sources.");
            return false;
        }

        if (!info.Window || !info.RenderContext)
        {
            spdlog::error(
                "Editor runtime initialization failed: "
                "window or render context is null.");
            return false;
        }

        mImpl->Window = info.Window;
        mImpl->RenderContext = info.RenderContext;
        mImpl->Config = info.Config;
        mImpl->ReadCurrentFrameId = info.ReadCurrentFrameId;
        mImpl->ReadCompletedFrameStatistics = info.ReadCompletedFrameStatistics;

#ifndef NDEBUG
        if (!RunAssetMetadataSelfTest(
                mImpl->Config.Paths.ProjectResourceRoot))
        {
            spdlog::error("Editor runtime initialization failed: asset metadata self-test failed.");
            Shutdown();
            return false;
        }

        if (!RunPersistentAssetHandleSelfTest())
        {
            spdlog::error("Editor runtime initialization failed: persistent handle self-test failed.");
            Shutdown();
            return false;
        }

#endif

        mImpl->FrameRenderer = std::make_unique<XJEditorFrameRenderer>();

        // 当前主 RenderPass 使用 1x MSAA。
        // 后续由 XJEditorProjectConfig 提供这个配置。
        if (!mImpl->FrameRenderer->Init(*mImpl->RenderContext, mImpl->Config.SampleCount))
        {
            spdlog::error(
                "Editor runtime initialization failed: "
                "frame renderer initialization failed.");
            Shutdown();
            return false;
        }
        // 编辑器和 Play 共用一个项目，Workspace 只借用注册表。
        mImpl->Project = std::make_unique<XJProjectContext>(XJAssetSource::FromFiles());
        mImpl->Workspace = std::make_unique<XJEditorWorkspace>();
        XJEditorWorkspaceInitInfo workspaceInfo{
            .Registry = &mImpl->Project->Registry,
            .ResourceRoot = mImpl->Config.Paths.ProjectResourceRoot,
            .RegistryPath = mImpl->Config.Paths.RegistryPath,
            .DefaultScenePath = mImpl->Config.Paths.DefaultScenePath,
            .DefaultSceneHandle = mImpl->Config.DefaultSceneHandle,
            .InitialSceneMeshHandle = mImpl->Config.InitialSceneMeshHandle,
            .DefaultComponentMeshHandle = mImpl->Config.DefaultComponentMeshHandle
        };

        if (!mImpl->Workspace->Init(workspaceInfo))
        {
            spdlog::error("Editor workspace initialization failed.");
            Shutdown();
            return false;
        }

        const auto defaultShader = mImpl->Config.Paths.ProjectResourceRoot / "Shader" / "Unlit.xjshader";
        if (!mImpl->Project->InitRender(mImpl->RenderContext->XJGetDevice(), defaultShader))
        {
            spdlog::error("Editor render resources initialization failed.");
            Shutdown();
            return false;
        }
        mImpl->Resources = std::make_unique<XJEditorRenderResources>(*mImpl->Project);
        mImpl->Workspace->SetRenderResources(mImpl->Project->Render);

        // Migrate the default project's old layout before falling back to templates.
        {
            const auto& paths = mImpl->Config.Paths;
            for (const auto& destination : {paths.UIConfigPath, paths.ImGuiIniPath})
            {
                std::error_code ec;
                if (std::filesystem::exists(destination, ec)) continue;
                auto source = paths.InitialUIConfigPath.parent_path() / destination.filename();
                const auto legacy = paths.RuntimeRoot / "Saved/Config" / destination.filename();
                if (!ec && paths.ProjectRoot == paths.RuntimeRoot && std::filesystem::exists(legacy, ec))
                    source = legacy;
                if (!ec) std::filesystem::create_directories(destination.parent_path(), ec);
                if (!ec && std::filesystem::exists(source, ec))
                {
                    std::filesystem::copy_file(source, destination, std::filesystem::copy_options::none, ec);
                }
                if (ec)
                {
                    spdlog::warn("Failed to initialize editor settings '{}' from '{}': {}",
                                 destination.string(), source.string(), ec.message());
                }
            }
        }

        //UIHost 创建初始化
        mImpl->UI = std::make_unique<XJEditorUIHost>();
        XJEditorUIHostInitInfo uiInfo{
            .Window = mImpl->Window,
            .RenderContext = mImpl->RenderContext,
            .FrameRenderer = mImpl->FrameRenderer.get(),
            .UIState = &mImpl->Workspace->GetUIState(),
            .ConfigPath = mImpl->Config.Paths.UIConfigPath,
            .ProjectResourceRoot = mImpl->Config.Paths.ProjectResourceRoot,
            .ImGuiIniPath = mImpl->Config.Paths.ImGuiIniPath
        };

        if (!mImpl->UI->Init(uiInfo))
        {
            spdlog::error(
                "Editor runtime initialization failed: "
                "UI host initialization failed.");

            Shutdown();
            return false;
        }
        //编辑器UI
        mImpl->Viewports = std::make_unique<XJEditorViewportSystem>();
        XJEditorViewportSystemInitInfo viewportInfo{
            .Window = mImpl->Window,
            .RenderContext = mImpl->RenderContext,
            .MainRenderTarget = mImpl->FrameRenderer->GetRenderTarget(),
            .Resources = mImpl->Resources.get(),
            .UIState = &mImpl->Workspace->GetUIState()
        };

        if (!mImpl->Viewports->Init(viewportInfo))
        {
            spdlog::error(
                "Editor viewport system initialization failed.");
            Shutdown();
            return false;
        }

        // Workspace 不直接依赖 ViewportSystem，通过 hooks 协调相机生命周期。
        mImpl->DisplayService = std::make_unique<XJEditorViewportDisplayService>();
        mImpl->DisplayService->Bind(*mImpl->Viewports);
        mImpl->DisplayController = std::make_unique<XJEditorViewportDisplayController>(
            mImpl->Workspace->GetUIState(), *mImpl->DisplayService);

        XJEditorViewportSystem* viewports = mImpl->Viewports.get();
        XJEditorWorkspaceSceneHooks hooks;

        hooks.BeforeDelete = [viewports](XJScene& scene, const std::vector<XJEditorEntityId>& ids)
        {
            viewports->BeforeDeleteEntities(scene, ids);
        };

        hooks.BeforeOpen = [viewports](bool restoringHistory)
        {
            viewports->BeforeOpenScene(restoringHistory);
        };

        hooks.AfterOpen = [viewports](XJScene& scene)
        {
            viewports->AfterOpenScene(scene);
        };

        hooks.AfterMutation = [viewports]()
        {
            viewports->RefreshSceneCameras();
        };

        hooks.CanDeleteEntity = [viewports](XJEditorEntityId id)
        {
            return !viewports->IsProtectedEditorEntity(id);
        };

        hooks.ShouldExposeEntity = [viewports](XJEditorEntityId id)
        {
            return !viewports->IsProtectedEditorEntity(id);
        };

        mImpl->Workspace->SetSceneHooks(std::move(hooks));

        // InputBindings 依赖已创建的 Workspace 和 ViewportSystem，必须最后初始化。
        mImpl->Input = std::make_unique<XJEditorInputBindings>();
        XJEditorInputBindingsInitInfo inputInfo{
            .Window = mImpl->Window,
            .Workspace = mImpl->Workspace.get(),
            .Viewports = mImpl->Viewports.get()
        };

        if (!mImpl->Input->Init(inputInfo))
        {
            spdlog::error("Editor input bindings initialization failed.");
            Shutdown();
            return false;
        }

        mImpl->PlayController = std::make_unique<XJEditorPlayController>();
        mImpl->PhysicsSettings = XJPhysicsSettingsService::Load(mImpl->Config.Paths.ProjectResourceRoot);
        mImpl->Workspace->GetUIState().PhysicsLayers = mImpl->PhysicsSettings.World.Layers;
        // Game 窗口 Play/Pause/Stop 按钮回调：只记请求，Update 里统一处理。
        if (mImpl->Viewports && mImpl->Viewports->GetGamePreview())
        {
            mImpl->Viewports->GetGamePreview()->SetPlayStateChangeCallback(
                [this](XJEditorPlayState requested)
                {
                    mImpl->PendingPlayState = requested;
                    mImpl->HasPendingPlayRequest = true;
                });
        }

        // 必须等所有当前阶段子系统初始化成功后再置 true。
        mImpl->UIInitialized = true;
        mImpl->Initialized = true;


        spdlog::info("Editor runtime initialized: " "resources, renderer, workspace, UI, " "viewports and input are ready.");

        return true;
    }

    //场景的生命周期
    bool XJEditorRuntime::AttachScene(XJScene& scene)
    {
        if (!mImpl->Initialized || mImpl->Scene)
            return false;

        // Viewports 先绑定 scene；Workspace 加载默认场景时会触发 AfterOpen hook。
        if (!mImpl->Viewports->AttachScene(scene))
            return false;

        if (!mImpl->Workspace->AttachScene(scene))
        {
            mImpl->Viewports->DetachScene(&scene);
            return false;
        }

        mImpl->Scene = &scene;
        return true;
    }

    void XJEditorRuntime::DetachScene(XJScene* scene)
    {
        if (!mImpl->Scene)
            return;

        if (scene && scene != mImpl->Scene)
            return;

        // 场景即将卸载：若仍在 Play，先退出并让 Game 视口切回编辑器场景。
        if (mImpl->PlayController &&
            mImpl->PlayController->GetState() != XJEditorPlayState::Edit)
            mImpl->StopPlay();

        // 先确认销毁的是当前 scene，再解除 viewport 和 workspace 绑定。
        if (mImpl->Viewports)
            mImpl->Viewports->DetachScene(mImpl->Scene);

        if (mImpl->Workspace)
            mImpl->Workspace->DetachScene(mImpl->Scene);

        mImpl->Scene = nullptr;
        mImpl->CachedPhysicsPreview.reset();
        mImpl->CachedSceneWire.reset();
    }

    void XJEditorRuntime::BeginUI()
    {
        if (!mImpl->Initialized)
            return;

        if (mImpl->HasPendingPerformance &&
            mImpl->DisplayController)
        {
            const auto completed =
                mImpl->ReadCompletedFrameStatistics();

            if (completed.FrameId == mImpl->PendingPerformance.Frame.FrameId)
            {
                auto sample = mImpl->PendingPerformance;
                sample.Frame = completed;

                mImpl->DisplayController->PublishCompletedFrame(sample);
            }

            mImpl->HasPendingPerformance = false;
        }

        mImpl->StatisticsFrameId = mImpl->ReadCurrentFrameId();

        if (mImpl->DisplayService)
            mImpl->DisplayService->BeginStatisticsFrame(
                mImpl->StatisticsFrameId);

        if (mImpl->PlayController)
            mImpl->PlayController->BeginStatisticsFrame(
                mImpl->StatisticsFrameId);

        if (mImpl->UIInitialized && mImpl->UI)
            mImpl->UI->BeginFrame();
    }

    void XJEditorRuntime::Update(float deltaTime)
    {
        if (!mImpl->Initialized)
            return;

        // UI 先生成请求。
        if (mImpl->UIInitialized && mImpl->UI)
            mImpl->UI->DrawUI();

        // Preview 窗口不属于普通 Panel，由 ViewportSystem 单独绘制。
        // GamePreview 的 Play/Pause/Stop 按钮也在此阶段写入 pending 请求。
        if (mImpl->Viewports)
            mImpl->Viewports->DrawUI();

        if (mImpl->DisplayController)
            mImpl->DisplayController->ProcessRequests();

        // 处理 Play/Pause/Stop 请求（必须在 DrawUI 之后，此时请求才可用）。
        if (mImpl->HasPendingPlayRequest)
        {
            mImpl->HasPendingPlayRequest = false;
            switch (mImpl->PendingPlayState)
            {
                case XJEditorPlayState::Playing:
                    mImpl->BeginPlay();
                    break;

                case XJEditorPlayState::Paused:
                    if (!mImpl->PausePlay() && mImpl->Viewports && mImpl->PlayController)
                        mImpl->Viewports->SetPlayState(mImpl->PlayController->GetState());
                    break;

                case XJEditorPlayState::Edit:
                    mImpl->StopPlay();
                    break;
            }
        }

        mImpl->ApplyRuntimeScriptRequests();

        auto& ui = mImpl->Workspace->GetUIState();
        if (ui.PhysicsWireRequest) {
            ui.ShowPhysicsWire = *ui.PhysicsWireRequest;
            ui.PhysicsWireRequest.reset();
        }
        if (ui.SceneWireRequest) {
            ui.ShowSceneWire = *ui.SceneWireRequest;
            ui.SceneWireRequest.reset();
        }
        if (ui.PhysicsLayerRequest)
        {
            const auto edit = *ui.PhysicsLayerRequest;
            ui.PhysicsLayerRequest.reset();

            // 先保存完整配置，成功后再更新 UI 和两个预览缓存。
            auto next = mImpl->PhysicsSettings;
            if (mImpl->PlayController->GetState() == XJEditorPlayState::Edit &&
                next.World.Layers.Set(edit.A, edit.B, edit.Enabled))
            {
                if (XJPhysicsSettingsService::Save(mImpl->Config.Paths.ProjectResourceRoot, next))
                {
                    mImpl->PhysicsSettings = std::move(next);
                    ui.PhysicsLayers = mImpl->PhysicsSettings.World.Layers;
                    ++ui.PhysicsPreviewRevision;
                    mImpl->CachedSceneWire.reset();
                    mImpl->CachedPhysicsPreview.reset();
                }
                else
                    spdlog::error("Could not save project physics configuration.");
            }
        }

        if (mImpl->PlayController)
        {
            bool allowGameInput = false;

            if (mImpl->Window &&
                mImpl->Viewports &&
                ImGui::GetCurrentContext())
            {
                XJGamePreview* game =
                    mImpl->Viewports->GetGamePreview();

                GLFWwindow* window =
                    mImpl->Window->XJGetImplWindowPointer();

                const bool windowFocused =
                    window &&
                    glfwGetWindowAttrib(
                        window,
                        GLFW_FOCUSED) == GLFW_TRUE;

                const bool popupOpen =
                    ImGui::IsPopupOpen(
                        nullptr,
                        ImGuiPopupFlags_AnyPopupId |
                        ImGuiPopupFlags_AnyPopupLevel);

                // Game 是 ImGui 窗口，不能直接用 WantCaptureKeyboard
                // 作为唯一否决条件，否则聚焦 Game 时也可能始终禁用输入。
                // 当前采用保守策略：任何活动控件都阻断游戏键盘。
                allowGameInput =
                    game &&
                    game->IsGameInputFocused() &&
                    windowFocused &&
                    !ImGui::GetIO().WantTextInput &&
                    !ImGui::IsAnyItemActive() &&
                    !popupOpen;
            }

            mImpl->PlayController->PublishScriptInput(
                XJInput::XJGetInstance().GetInputState(),
                allowGameInput);

            mImpl->PlayController->Update(deltaTime);
            ui.PhysicsStats = mImpl->PlayController->GetPhysicsStatistics();
            if (!ui.ShowSceneWire || !mImpl->Scene) {
                mImpl->CachedSceneWire.reset(); ui.SceneWire.Lines.clear(); ui.SceneWire.Dropped=0;
            } else if (mImpl->CachedSceneWire != ui.PhysicsPreviewRevision) {
                XJPhysicsSystem::BuildPreviewWire(*mImpl->Scene, ui.SceneWire, mImpl->PhysicsSettings.World);
                mImpl->CachedSceneWire = ui.PhysicsPreviewRevision;
            }
            if (!ui.ShowPhysicsWire || !mImpl->Scene) {
                mImpl->CachedPhysicsPreview.reset(); ui.PhysicsWire.Lines.clear(); ui.PhysicsWire.Dropped=0;
            } else if (mImpl->PlayController->GetState()!=XJEditorPlayState::Edit) {
                mImpl->CachedPhysicsPreview.reset();
                mImpl->PlayController->GetPhysicsWire(ui.PhysicsWire);
            } else if (mImpl->CachedPhysicsPreview != ui.PhysicsPreviewRevision) {
                if (ui.ShowSceneWire) ui.PhysicsWire=ui.SceneWire;
                else XJPhysicsSystem::BuildPreviewWire(*mImpl->Scene, ui.PhysicsWire, mImpl->PhysicsSettings.World);
                mImpl->CachedPhysicsPreview = ui.PhysicsPreviewRevision;
            }
        }

        if (mImpl->Input)
            mImpl->Input->EndUIFrame();

        if (mImpl->Workspace)
            mImpl->Workspace->Update();

        if (mImpl->Viewports)
            mImpl->Viewports->Update(deltaTime);

        if (mImpl->Resources && ++mImpl->ResourceCollectFrame >= 300)
        {
            mImpl->ResourceCollectFrame = 0;
            mImpl->Resources->GetManager().CollectGarbage();
        }
    }

    void XJEditorRuntime::EndUI()
    {
        if (mImpl->Initialized && mImpl->UIInitialized && mImpl->UI)
        {
            mImpl->UI->EndFrame();
        }
    }

    void XJEditorRuntime::Render()
    {
         if (!mImpl->Initialized || !mImpl->FrameRenderer || !mImpl->Window)
        {
            return;
        }

        XJEditorFrameRenderInput input;
        input.Window = mImpl->Window;
        // FrameRenderer 统一提交离屏 Viewport 与主 ImGui RenderPass。
        input.UIRenderer = mImpl->UI
            ? mImpl->UI->GetRenderer()
            : nullptr;

        input.DrawData = mImpl->UI
            ? mImpl->UI->GetDrawData()
            : nullptr;

        input.ScenePreview =
            mImpl->Viewports
                ? mImpl->Viewports->GetScenePreview()
                : nullptr;

        input.GamePreview =
            mImpl->Viewports
                ? mImpl->Viewports->GetGamePreview()
                : nullptr;

        if (!mImpl->FrameRenderer->RenderFrame(input))
        {
            // 最小化、swapchain resize 或暂时无法 acquire 时也可能返回 false，
            // 因此这里只使用 trace，避免正常 resize 刷 warning。
            spdlog::trace("Editor frame was not presented.");
        }

        if (mImpl->DisplayService && mImpl->PlayController)
        {
            XJEditorPerformanceSample sample;
            sample.Frame.FrameId = mImpl->StatisticsFrameId;
            if (const auto* device = mImpl->RenderContext->XJGetDevice())
                sample.GPU = device->XJGetLifetimeManager().GetStatistics();
            sample.Scripts = mImpl->PlayController->GetScriptStatistics();
            for (size_t index = 0; index < sample.Views.size(); ++index)
                sample.Views[index] = mImpl->DisplayService->ReadStatistics(
                    static_cast<XJEditorViewportId>(index));
            mImpl->PendingPerformance = sample;
            mImpl->HasPendingPerformance = true;
        }

    }

    void XJEditorRuntime::ShutdownUI()
    {
        if (!mImpl)
            return;

        if (mImpl->Input)
        {
            mImpl->Input->Shutdown();
            mImpl->Input.reset();
        }

        // Hooks 捕获 ViewportSystem 裸指针，必须在 Viewports 销毁前解除。
        if (mImpl->Workspace)
            mImpl->Workspace->ClearSceneHooks();

        mImpl->DisplayController.reset();

        if (mImpl->DisplayService)
        {
            mImpl->DisplayService->Unbind();
            mImpl->DisplayService.reset();
        }

        // 不只修改标志。UIHost 保存了 RenderContext 非拥有指针，
        // 必须在 XJApplication 销毁 RenderContext 之前真正释放。
        if (mImpl->Viewports)
        {
            mImpl->Viewports->Shutdown();
            mImpl->Viewports.reset();
        }


        if (mImpl->UI)
        {
            mImpl->UI->Shutdown();
            mImpl->UI.reset();
        }

        // 后续按 Panels -> Viewports -> Vulkan UI Backend 顺序关闭。
        mImpl->UIInitialized = false;
    }

    void XJEditorRuntime::Shutdown()
    {
        if (!mImpl)
            return;

        // 先退出 Play Mode，确保 Game 视口切回编辑器场景（此时 Viewports 仍存活）。
        if (mImpl->PlayController &&
            mImpl->PlayController->GetState() != XJEditorPlayState::Edit)
            mImpl->StopPlay();

            // FrameRenderer 持有 Vulkan 资源，必须在 RenderContext
            // 和 Window 被 XJApplication 销毁之前释放。
        ShutdownUI();
        DetachScene(nullptr);

        if (mImpl->PlayController)
        {
            mImpl->PlayController->Stop();
            mImpl->PlayController.reset();
        }

        if (mImpl->Workspace)
        {
            mImpl->Workspace->Shutdown();
        }

        if (mImpl->FrameRenderer)
        {
            mImpl->FrameRenderer->Shutdown();
            mImpl->FrameRenderer.reset();
        }

        // 所有借用者先退出，最后释放项目。此时 Vulkan Device 仍存活。
        mImpl->Workspace.reset();
        mImpl->Resources.reset();
        if (mImpl->Project)
            mImpl->Project->ShutdownRender();
        mImpl->Project.reset();
        mImpl->ResourceCollectFrame = 0;

        mImpl->Window = nullptr;
        mImpl->RenderContext = nullptr;
        mImpl->Initialized = false;

        mImpl->ReadCurrentFrameId = {};
        mImpl->ReadCompletedFrameStatistics = {};
        mImpl->HasPendingPerformance = false;
        mImpl->PendingPerformance = {};
    }


}
