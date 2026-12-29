#include "Input/XJEditorInputBindings.h"

#include "Controllers/XJEditorExternalDropController.h"
#include "Edit/XJGlfwWindow.h"
#include "UI/Viewports/XJGamePreview.h"
#include "UI/Viewports/XJEditorViewportSystem.h"
#include "UI/Viewports/XJScenePreview.h"
#include "Workspace/XJEditorWorkspace.h"

#include <imgui.h>

namespace XJ
{
    class XJEditorInputBindings::Impl
    {
        public:
            XJGlfwWindow* Window = nullptr;
            XJEditorWorkspace* Workspace = nullptr;
            XJEditorViewportSystem* Viewports = nullptr;

            XJEditorExternalDropController ExternalDropController;

            bool Initialized = false;
    };

    XJEditorInputBindings::XJEditorInputBindings()
        : mImpl(std::make_unique<Impl>())
    {
    }

    XJEditorInputBindings::~XJEditorInputBindings()
    {
        Shutdown();
    }

    bool XJEditorInputBindings::Init(const XJEditorInputBindingsInitInfo& info)
    {
        Shutdown();

        if (!info.Window || !info.Workspace || !info.Viewports)
        {
            return false;
        }

        mImpl->Window = info.Window;
        mImpl->Workspace = info.Workspace;
        mImpl->Viewports = info.Viewports;

        mImpl->Window->SetDropCallback(
            [this](int count, const char** paths)
            {
                if (!mImpl->Workspace ||
                    !mImpl->Window)
                {
                    return;
                }

                mImpl->ExternalDropController
                    .OnExternalFilesDropped(
                        mImpl->Workspace->GetUIState(),
                        mImpl->Window
                            ->XJGetImplWindowPointer(),
                        count,
                        paths);
            });

        if (XJScenePreview* preview = mImpl->Viewports->GetScenePreview())
        {
            preview->SetAssetDropCallback(
                [this](const XJAssetDragPayload& payload)
                {
                    if (mImpl->Workspace)
                        mImpl->Workspace
                            ->HandleSceneAssetDrop(payload);
                });

            preview->SetEntityPickCallback(
                [this](
                    const glm::vec3& rayOrigin,
                    const glm::vec3& rayDirection,
                    float maxDistance)
                {
                    if (mImpl->Viewports)
                    {
                        mImpl->Viewports->SetPreviewOrbitPivotFromRay(
                            rayOrigin,
                            rayDirection,
                            maxDistance);
                    }

                    if (mImpl->Workspace)
                    {
                        mImpl->Workspace->SelectEntityFromViewportRay(
                            rayOrigin,
                            rayDirection,
                            maxDistance);
                    }
                });
        }

        mImpl->Initialized = true;
        return true;
    }

    bool XJEditorInputBindings::AllowGameInput() const
    {
        if (!mImpl->Initialized || !ImGui::GetCurrentContext())
            return false;

        // Game 本身也是 ImGui 窗口，不能仅凭 WantCaptureKeyboard 拦截输入。
        const XJGamePreview* game = mImpl->Viewports->GetGamePreview();
        return game && game->IsGameInputFocused() &&
               !ImGui::GetIO().WantTextInput &&
               !ImGui::IsAnyItemActive() &&
               !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    }

    void XJEditorInputBindings::EndUIFrame()
    {
        if (!mImpl->Initialized ||!mImpl->Workspace)
        {
            return;
        }

        mImpl->ExternalDropController.DiscardUnconsumedDrop(mImpl->Workspace->GetUIState());
    }

    void XJEditorInputBindings::Shutdown()
    {
        if (!mImpl)
            return;

        // 先清除所有捕获 this 的回调。
        if (mImpl->Window)
            mImpl->Window->SetDropCallback({});

        if (mImpl->Viewports)
        {
            if (XJScenePreview* preview =
                    mImpl->Viewports->GetScenePreview())
            {
                preview->SetAssetDropCallback({});
                preview->SetEntityPickCallback({});
            }
        }

        mImpl->Window = nullptr;
        mImpl->Workspace = nullptr;
        mImpl->Viewports = nullptr;
        mImpl->Initialized = false;
    }
}
