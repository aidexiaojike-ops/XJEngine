#include "UI/Viewports/XJScenePreview.h"
#include "UI/XJTransformToolWidgets.h"
#include "UI/XJViewportDisplayWidgets.h"

#include "ECS/XJEntity.h"
#include "ECS/Component/XJCameraComponent.h"
#include "ECS/Component/XJTransformComponent.h"
#include <glm/gtc/matrix_inverse.hpp> 
#include "Tools/XJTransformGizmoInteractionMath.h"
#include "UI/XJEditorUIState.h"

#include "UI/XJEditorAssetDragPayload.h"
#include "UI/XJEditorDragPayload.h"
#include <cmath>


namespace XJ
{

    bool XJScenePreview::IsGizmoCapturingInput() const
    {
        return
            mGizmoMouseCaptured ||
            mBlockSceneSelection ||
            (mUIState &&
             mUIState->GizmoInteraction.Dragging);
    }

    void XJScenePreview::SubmitGizmoPointer(const ImVec2& imageMin, const ImVec2& imageSize)
    {
        if (!mUIState)
            return;

        auto& state = *mUIState;
        auto& input = state.GizmoPointer;

        input = {};
        input.Pending = true;

        const auto& io = ImGui::GetIO();

        const bool popupOpen =
            ImGui::IsPopupOpen(
                nullptr,
                ImGuiPopupFlags_AnyPopupId |
                ImGuiPopupFlags_AnyPopupLevel);

        input.Cancel =
            io.AppFocusLost ||
            ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
            !ImGui::IsMousePosValid() ||
            popupOpen ||
            !state.GizmoRendered.Valid ||
            (state.WorkspaceReadOnly && !state.RuntimeInspection);

        input.Frame = state.GizmoRendered;

        input.Inside = mHovered;

        input.Pressed =
            mHovered &&
            !io.KeyAlt &&
            !ImGui::IsMouseDown(ImGuiMouseButton_Right) &&
            !ImGui::IsMouseDown(ImGuiMouseButton_Middle) &&
            ImGui::IsMouseClicked(ImGuiMouseButton_Left);

        input.Down = ImGui::IsMouseDown(ImGuiMouseButton_Left);
        input.Released = ImGui::IsMouseReleased(ImGuiMouseButton_Left);

        input.ImageMin = {
            double(imageMin.x),
            double(imageMin.y)
        };

        input.ImageSize = {
            double(imageSize.x),
            double(imageSize.y)
        };

        const ImVec2 mouse = ImGui::GetMousePos();

        input.UV = {
            (double(mouse.x) - double(imageMin.x)) /
                double(imageSize.x),

            (double(mouse.y) - double(imageMin.y)) /
                double(imageSize.y)
        };

        if (input.Cancel)
        {
            mBlockSceneSelection =
                mGizmoMouseCaptured ||
                state.GizmoInteraction.Dragging;

            mGizmoMouseCaptured = false;
            return;
        }

        XJTransformGizmoHandle hit =
            XJTransformGizmoHandle::None;

        const bool frameMatches =
            input.Frame.Epoch == state.GizmoEpoch &&
            input.Frame.EntityId ==
                state.Selection.SelectedEntity &&
            input.Frame.Space ==
                state.TransformTools.Space &&
            input.Frame.SettingsRevision ==
                state.TransformTools.SettingsRevision;

        if (input.Pressed && frameMatches)
        {
            hit = PickTransformGizmo(
                input.Frame,
                input.UV,
                input.ImageSize);
        }

        const bool hitOnPress =
            input.Pressed &&
            hit != XJTransformGizmoHandle::None;

        if (hitOnPress &&
            GetGizmoOperation(hit) !=
                XJTransformGizmoOperation::None)
        {
            // 立即占用本帧输入。
            // 不等待稍后 Workspace 处理请求。
            mGizmoMouseCaptured = true;
        }

        mBlockSceneSelection =
            hitOnPress ||
            mGizmoMouseCaptured ||
            state.GizmoInteraction.Dragging;

        if (!input.Down)
            mGizmoMouseCaptured = false;
    }

    bool XJScenePreview::Init(XJRenderContext* renderContext)
    {
        return mSurface.Init(renderContext, mSettings.mWidth, mSettings.mHeight, true);
    }

    void XJScenePreview::Shutdown()//清空绑定
    {
        mGizmoMouseCaptured = false;
        mBlockSceneSelection = false;
        mAssetDropCallback = {};
        mEntityPickCallback = {};
        mSurface.Shutdown();
        mUIState = nullptr;
    }

    void XJScenePreview::PrepareBeforeRender()
    {
        mSurface.PrepareBeforeRender();
    }

    void XJScenePreview::PostRender()
    {
        mSurface.PostRender();
    }

    bool XJScenePreview::Render(VkCommandBuffer cmd)
    {
         // SetCamera(nullptr) 会明确清空 RenderTarget 中保存的旧相机 UUID。
        mSurface.SetCamera(mPreviewCamera);

        if (!mSurface.BeginRender(cmd))
            return false;

        // 没有有效相机时仍然开始并结束 render pass，以清除上一帧图像，
        // 但不执行依赖相机矩阵的材质渲染系统。
        if (mPreviewCamera)
            mSurface.RenderMaterialSystem(cmd);
        mSurface.EndRender(cmd);
        return true;
    }

    ImTextureID XJScenePreview::GetViewportTextureID() const
    {
        return mSurface.GetTextureID();
    }

    bool XJScenePreview::IsViewportTextureReady() const
    {
        return mSurface.IsTextureReady();
    }

    void XJScenePreview::OnViewportResized(uint32_t width, uint32_t height)
    {
        mSurface.Resize(width, height);
    }

    bool XJScenePreview::CalculateDropPositionFromViewportRay(const ImVec2& imageMin, const ImVec2& imageSize, glm::vec3& outOrigin, glm::vec3& outDirection, float& outMaxDistance) const
    {
        if (!mPreviewCamera || !mPreviewCamera->HasComponent<XJCameraComponent>() 
                            || !mPreviewCamera->HasComponent<XJTransformComponent>())
            return false;

        // 获取鼠标在视口中的位置
        ImVec2 mousePos = ImGui::GetMousePos();
        ImVec2 relativeMousePos = ImVec2(mousePos.x - imageMin.x, mousePos.y - imageMin.y);

        // 将鼠标位置转换为NDC坐标
        const float ndcX = (relativeMousePos.x / imageSize.x) * 2.0f - 1.0f;
        //float ndcY = 1.0f - (relativeMousePos.y / imageSize.y) * 2.0f; // Y轴需要翻转
        const float ndcY = (relativeMousePos.y / imageSize.y) * 2.0f - 1.0f; // Y轴需要翻转

        // 获取摄像机的投影矩阵和视图矩阵。
        auto& cameraComp = mPreviewCamera->GetComponent<XJCameraComponent>();
        auto& transformComp = mPreviewCamera->GetComponent<XJTransformComponent>();

        const glm::mat4 projection = cameraComp.XJGetProjectionMatrix();
        const glm::mat4 view = cameraComp.XJGetViewMatrix();
        const glm::mat4 inverseViewProjection = glm::inverse(projection * view);

        // Vulkan NDC 深度范围是 [0, 1]。分别反投影 near/far 两点，
        // 比“逆投影后强制 z=-1”更稳，也不会混淆位置向量和方向向量。
        glm::vec4 nearWorldH = inverseViewProjection * glm::vec4(ndcX, ndcY, 0.0f, 1.0f);
        glm::vec4 farWorldH = inverseViewProjection * glm::vec4(ndcX, ndcY, 1.0f, 1.0f);

        constexpr float epsilon = 0.000001f;
        if (std::abs(nearWorldH.w) <= epsilon || std::abs(farWorldH.w) <= epsilon)
            return false;

        const glm::vec3 nearWorld = glm::vec3(nearWorldH) / nearWorldH.w;
        const glm::vec3 farWorld = glm::vec3(farWorldH) / farWorldH.w;
        const glm::vec3 rayVector = farWorld - nearWorld;

        if (glm::length(rayVector) <= epsilon)
            return false;

        const glm::vec3 rayWorld = glm::normalize(rayVector);

        // 假设我们想将物体放置在距离摄像机一定距离的位置，例如10单位
        //float distanceFromCamera = 10.0f;
//
        //if(std::abs(rayWorld.y) > 0.001f) //避免与水平面平行的情况
        //{
        //    distanceFromCamera = -worldPosition.y / rayWorld.y;//计算射线与水平面的交点距离
        //}
        //glm::vec3 dropPosition = worldPosition + rayWorld * distanceFromCamera;

        if (transformComp.ReadWorldPosition(outOrigin) != XJTransformStatus::Success)
            return false;
        outDirection = rayWorld;
        outMaxDistance = cameraComp.XJGetFar();

        return true;
    }

    void XJScenePreview::DrawUI()
    {
        mHovered = false;
        mFocused = false;

        mBlockSceneSelection = false;

        if (mUIState)
        {
            // 如果本帧没有成功显示图像，就提交取消。
            mUIState->GizmoPointer = {};
            mUIState->GizmoPointer.Pending = true;
            mUIState->GizmoPointer.Cancel = true;
        }

        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) ||
            ImGui::GetIO().AppFocusLost)
        {
            mGizmoMouseCaptured = false;
        }

        // 处理拖放事件
        if (!mOpen)
        {
            mGizmoMouseCaptured = false;
            return;
        }

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));//去掉窗口内边距，让渲染图像填满整个窗口

        if(ImGui::Begin(mSettings.mViewportName, &mOpen))
        {
            mFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);

            bool displayMenuOpen = false;
            if (mUIState)
            {
                XJTransformToolWidgets::DrawSpaceButton(*mUIState);
                displayMenuOpen = XJViewportDisplayWidgets::DrawMenu(*mUIState, XJEditorViewportId::Scene);
                ImGui::Separator();
            }

            if (mUIState && !mUIState->GizmoInteraction.Error.empty())
            {
                ImGui::TextWrapped(
                    "%s",
                    mUIState->GizmoInteraction.Error.c_str());
            }


            ImVec2 avail = ImGui::GetContentRegionAvail();

            if(avail.x > 1.0f && avail.y > 1.0f)
            {
                Resize(static_cast<uint32_t>(avail.x), static_cast<uint32_t>(avail.y));

                if(IsViewportTextureReady())
                {
                    ImVec2 imageMin = ImGui::GetCursorScreenPos();//获取当前 ImGui 光标在屏幕上的位置，这个位置对应于我们即将绘制的图像的左上角

                    ImGui::Image(GetViewportTextureID(), avail);
                    mHovered = ImGui::IsItemHovered();
                    SubmitGizmoPointer(imageMin, avail);

                    if (mHovered &&
                        !mBlockSceneSelection &&
                        !ImGui::GetIO().KeyAlt &&
                        ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
                        mEntityPickCallback)//原场景选择条件
                    {
                        glm::vec3 rayOrigin;
                        glm::vec3 rayDirection;
                        float rayMaxDistance = 0.0f;

                        if (CalculateDropPositionFromViewportRay(
                                imageMin,
                                avail,
                                rayOrigin,
                                rayDirection,
                                rayMaxDistance))
                        {
                            mEntityPickCallback(
                                rayOrigin,
                                rayDirection,
                                rayMaxDistance);
                        }
                    }
                    
                    if (!IsGizmoCapturingInput() &&
                        ImGui::BeginDragDropTarget())//资源拖放
                    {
                        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(XJ_ASSET_PAYLOAD_NAME))
                        {
                            if (payload->DataSize == sizeof(XJEditorAssetDragPayload))
                            {
                                const auto* assetPayload = static_cast<const XJEditorAssetDragPayload*>(payload->Data);
                                if (assetPayload && mAssetDropCallback)
                                {
                                    XJAssetDragPayload droppedPayload{};
                                    droppedPayload.Handle = assetPayload->Handle;
                                    droppedPayload.Type = assetPayload->Type;
                                
                                    glm::vec3 rayOrigin;
                                    glm::vec3 rayDirection;
                                    float rayMaxDistance = 0.0f;
                                    if (CalculateDropPositionFromViewportRay(imageMin, avail, rayOrigin, rayDirection, rayMaxDistance))
                                    {
                                        droppedPayload.HasViewportRay = true;
                                        droppedPayload.RayOrigin = rayOrigin;
                                        droppedPayload.RayDirection = rayDirection;
                                        droppedPayload.RayMaxDistance = rayMaxDistance;
                                    }
                                
                                    mAssetDropCallback(droppedPayload);
                                }
                            }
                        }
                        ImGui::EndDragDropTarget();
                    }
                    if (mUIState && !displayMenuOpen)
                        XJViewportDisplayWidgets::DrawPerformance(*mUIState, XJEditorViewportId::Scene, imageMin, avail);
                }
                else
                {
                    ImGui::TextUnformatted("Scene Preview Texture Invalid.");
                }
            }
            else
            {
                ImGui::TextUnformatted("Preview window too small.");
            }
        }

        ImGui::End();
        ImGui::PopStyleVar();
        if (mUIState && mUIState->GizmoPointer.Cancel)
            mGizmoMouseCaptured = false;
      
    }

     
}
