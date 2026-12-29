#include "Runtime/XJEditorPlayController.h"

#include "Runtime/XJSceneManager.h"
#include "ECS/XJScene.h"
#include "Render/Resource/XJRenderResourceManager.h"

#include <utility>

namespace XJ
{
    class XJEditorPlayController::Impl
    {
        public:
            XJSceneManager Scenes;
            XJEditorPlayState State = XJEditorPlayState::Edit;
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
        if (mImpl->State != XJEditorPlayState::Edit || resources.GetRegistry() != &registry)
            return false;

        // 只在运行时场景及其系统全部启动后切换编辑器状态。
        if (!mImpl->Scenes.CloneScene(editorScene, resources, physicsSettings))
            return false;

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
        mImpl->Scenes.SynchronizeScripts();
    }

    void XJEditorPlayController::Update(float deltaTime)
    {
        if (mImpl->State == XJEditorPlayState::Playing)
            mImpl->Scenes.Update(deltaTime);
        else if (mImpl->State == XJEditorPlayState::Paused)
        {
            // 暂停期间仍同步组件变更，不推进脚本时间和物理世界。
            SynchronizeScripts();
            if (auto* scene = GetRuntimeScene())
                scene->FlushDestroyQueue();
        }
    }

    void XJEditorPlayController::Stop()
    {
        mImpl->Scenes.UnloadScene();
        if (!mImpl->Scenes.GetScene())
            mImpl->State = XJEditorPlayState::Edit;
    }

    bool XJEditorPlayController::RegisterSystemFactory(SystemFactory factory)
    {
        return mImpl->Scenes.RegisterSystemFactory(std::move(factory));
    }

    void XJEditorPlayController::ClearSystemFactories()
    {
        mImpl->Scenes.ClearSystemFactories();
    }

    XJEditorPlayState XJEditorPlayController::GetState() const
    {
        return mImpl->State;
    }

    XJScene* XJEditorPlayController::GetRuntimeScene() const
    {
        return mImpl->Scenes.GetScene();
    }

    XJEntity* XJEditorPlayController::GetRuntimeCamera() const
    {
        return mImpl->Scenes.GetCamera();
    }

    XJPhysicsStatistics XJEditorPlayController::GetPhysicsStatistics() const
    {
        return mImpl->Scenes.GetPhysicsStatistics();
    }

    void XJEditorPlayController::GetPhysicsWire(XJPhysicsDebugFrame& frame) const
    {
        mImpl->Scenes.GetPhysicsWire(frame);
    }

    void XJEditorPlayController::BeginStatisticsFrame(uint64_t frameId)
    {
        mImpl->Scenes.BeginStatisticsFrame(frameId);
    }

    XJScriptStatistics XJEditorPlayController::GetScriptStatistics() const
    {
        return mImpl->Scenes.GetScriptStatistics();
    }

    void XJEditorPlayController::PublishScriptInput(const XJInputState& input, bool enabled)
    {
        mImpl->Scenes.PublishScriptInput(input, enabled && mImpl->State == XJEditorPlayState::Playing);
    }
}
