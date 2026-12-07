#include "UI/Panels/XJInspectorPanel.h"
#include "Asset/XJAssetRegistry.h"
#include "UI/XJEditorUIState.h"
//#include "UI/XJEditorDragPayload.h"
#include "UI/XJEditorAssetDragPayload.h"
#include "Services/XJEditorAssetService.h"

#include <imgui.h>
#include <cstring>
#include <algorithm>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <limits>
#include <utility>



namespace XJ
{
    static const char* AssetTypeToString(XJAssetType type)
    {
        switch (type)
        {
            case XJAssetType::None: return "None";
            case XJAssetType::Mesh: return "Mesh";
            case XJAssetType::Model: return "Model";
            case XJAssetType::Texture: return "Texture";
            case XJAssetType::Material: return "Material";
            case XJAssetType::Scene: return "Scene";
            case XJAssetType::Shader: return "Shader";
            case XJAssetType::Script:return "Script";
            default: return "Unknown";
        }
    }


    static void DrawShaderValidationView(const XJEditorShaderValidationView& validation)//绘制shader信息窗口
    {
        if (!validation.Valid)
        {
            for (const auto& message : validation.Messages)
            {
                ImGui::TextColored(
                    ImVec4(1.0f, 0.35f, 0.25f, 1.0f),
                    "%s",
                    message.Message.c_str());
            }

            if (validation.Messages.empty())
                ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.25f, 1.0f), "Shader validation unavailable");

            return;
        }

        if (validation.Empty())
        {
            ImGui::TextColored(ImVec4(0.35f, 1.0f, 0.35f, 1.0f), "No validation issues");
            return;
        }

        for (const auto& message : validation.Messages)
        {
            ImVec4 color(0.75f, 0.75f, 0.75f, 1.0f);
            const char* severity = "Info";

            switch (message.Severity)
            {
                case XJEditorAssetValidationSeverity::Warning:
                    color = ImVec4(1.0f, 0.8f, 0.25f, 1.0f);
                    severity = "Warning";
                    break;

                case XJEditorAssetValidationSeverity::Error:
                    color = ImVec4(1.0f, 0.35f, 0.25f, 1.0f);
                    severity = "Error";
                    break;

                case XJEditorAssetValidationSeverity::Info:
                default:
                    break;
            }

            if (message.ParameterName.empty())
            {
                ImGui::TextColored(
                    color,
                    "[%s] %s",
                    severity,
                    message.Message.c_str());
            }
            else
            {
                ImGui::TextColored(
                    color,
                    "[%s] %s: %s",
                    severity,
                    message.ParameterName.c_str(),
                    message.Message.c_str());
            }
        }
    }
    XJInspectorPanel::XJInspectorPanel(XJEditorUIState& state, XJEditorPanelConfig_Inspector* config)
        : mState(state), mConfig(config)
    {
    }

    XJInspectorPanel::~XJInspectorPanel()
    {
    }

    void XJInspectorPanel::DrawUI()
    {
        if(!mState.ShowInspector)
            return;

        const char* title = mConfig ? mConfig->title.c_str() : "Details";
        ImGui::Begin(title);

        if(mState.RuntimeInspection)
        {
            if(mState.SelectedEntityDetails.Valid)
            {
                const auto& details = mState.SelectedEntityDetails;
                ImGui::PushID(std::to_string(details.Id).c_str());
                DrawRuntimeDetails(details);
                ImGui::PopID();
            }
            else
                ImGui::TextUnformatted("No runtime entity selected");

            ImGui::End();
            return;
        }

        if (mState.SelectedEntityDetails.Valid)
        {
            DrawEntityDetails(mState.SelectedEntityDetails);
            ImGui::End();
            return;
        }

        if (mState.Selection.SelectedAsset != 0)
        {
            DrawAssetDetails(mState.Selection.SelectedAsset);
            ImGui::End();
            return;
        }

        ImGui::Text("No entity selected"); 
        ImGui::End();
    }

    void XJInspectorPanel::DrawRuntimeDetails(const XJEditorEntityDetailsView& details)
    {
        ImGui::TextUnformatted(details.Name.c_str());
        ImGui::LabelText(
            "UUID", "0x%016llX",
            static_cast<unsigned long long>(details.Id));

        XJRuntimeInspectorEdit edit;
        edit.EntityId = details.Id;
        if (details.Transform.Valid)
        {
            auto position = details.Transform.Position;
            auto rotation = details.Transform.Rotation;
            auto scale = details.Transform.Scale;
            ImGui::BeginDisabled(details.RigidBody.Valid || details.HasCharacterController || details.Collider.Valid);
            if (ImGui::DragFloat3("Position (Local)", &position.x, 0.05f)) edit.LocalPosition = position;
            if (ImGui::DragFloat3("Rotation (Local, deg)", &rotation.x, 0.5f)) edit.LocalRotationDegrees = rotation;
            if (ImGui::DragFloat3("Scale (Local)", &scale.x, 0.01f)) edit.LocalScale = scale;
            ImGui::EndDisabled();
            const char* owner = details.HasCharacterController ? "Character Controller" : details.RigidBody.Valid ? "Rigid Body" : details.Collider.Valid ? "Collider" : nullptr;
            if (owner) ImGui::TextDisabled("Transform read-only: %s", owner);
        }
        float intensity = details.Light.Intensity;
        if (details.Light.Valid && ImGui::DragFloat("Intensity", &intensity, 0.05f, 0.0f, 1000.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
            edit.LightIntensity = intensity;
        if (edit.LocalPosition || edit.LocalRotationDegrees || edit.LocalScale || edit.LightIntensity)
            mState.RuntimeInspectorEdits.push_back(edit);

        const auto request = [&](XJRuntimeScriptOperation operation,
                                 uint64_t slotId = 0,
                                 XJAssetHandle asset = 0,
                                 bool enabled = true)
        {
            mState.RuntimeScriptRequests.push_back({
                operation, details.Id, slotId, asset, enabled
            });
        };

        if (!details.Script.Valid)
        {
            if (ImGui::Button("Add Script Component"))
                request(XJRuntimeScriptOperation::AddComponent);
            return;
        }

        if (ImGui::Button("Remove Script Component"))
            request(XJRuntimeScriptOperation::RemoveComponent);

        const auto assetPicker = [&](const char* label,
                                     XJRuntimeScriptOperation operation,
                                     uint64_t slotId,
                                     const char* preview)
        {
            if (!ImGui::BeginCombo(label, preview))
                return;

            std::vector<XJAssetMeta> assets;

            if (mState.AssetRegistry)
            {
                for (const auto& [handle, meta] :
                     mState.AssetRegistry->XJGetAllMetas())
                {
                    (void)handle;
                    if (meta.Type == XJAssetType::Script)
                        assets.push_back(meta);
                }
            }

            std::sort(
                assets.begin(), assets.end(),
                [](const XJAssetMeta& left, const XJAssetMeta& right)
                {
                    if (left.Name == right.Name)
                        return left.Handle < right.Handle;
                    return left.Name < right.Name;
                });

            for (const auto& asset : assets)
            {
                const std::string id = std::to_string(asset.Handle);
                ImGui::PushID(id.c_str());

                if (ImGui::Selectable(asset.Name.c_str()))
                {
                    request(operation, slotId, asset.Handle);
                    ImGui::CloseCurrentPopup();
                }

                ImGui::PopID();
            }

            ImGui::EndCombo();
        };

        for (const auto& slot : details.Script.Slots)
        {
            const std::string id = std::to_string(slot.SlotId);
            ImGui::PushID(id.c_str());

            ImGui::Separator();
            assetPicker(
                "Script",
                XJRuntimeScriptOperation::ReplaceScript,
                slot.SlotId,
                slot.DisplayName.c_str());

            bool enabled = slot.Enabled;
            if (ImGui::Checkbox("Enabled", &enabled))
            {
                request(
                    XJRuntimeScriptOperation::SetEnabled,
                    slot.SlotId, 0, enabled);
            }

            ImGui::SameLine();
            if (ImGui::SmallButton("Remove"))
                request(XJRuntimeScriptOperation::RemoveSlot, slot.SlotId);

            ImGui::LabelText(
                "Slot UUID", "0x%016llX",
                static_cast<unsigned long long>(slot.SlotId));

            ImGui::PopID();
        }

        ImGui::Separator();
        assetPicker(
            "Add Script",
            XJRuntimeScriptOperation::AddSlot,
            0,
            "Select Script");
    }

    void XJInspectorPanel::DrawEntityDetails(const XJEditorEntityDetailsView& details)
    {
        if(ImGui::CollapsingHeader("Entity", ImGuiTreeNodeFlags_DefaultOpen))
        {
            char nameBuffer[255] = {};
            std::strncpy(nameBuffer, details.Name.empty()?"XJUnnamed" : details.Name.c_str(), sizeof(nameBuffer) -1);

            if(ImGui::InputText("Name", nameBuffer,sizeof(nameBuffer)))
            {
                mState.SceneRequests.RequestRenameEntity = true;
                mState.SceneRequests.RenameEntity.EntityId = details.Id;
                mState.SceneRequests.RenameEntity.Name = nameBuffer;
            }
            ImGui::LabelText("UUID", "0x%016llX", static_cast<uint64_t>(details.Id));
        }

        bool showTransform = !mConfig || mConfig->showTransform;
        bool showMeshRenderer = !mConfig || mConfig->showMeshRenderer;
        bool showCamera = !mConfig || mConfig->showCamera;
        bool showLight = !mConfig || mConfig->showLight;
        bool showAssetRefs = !mConfig || mConfig->showAssetRefs;

        if (showTransform && details.Transform.Valid)
            DrawTransformComponent(details);

        if (showCamera && details.Camera.Valid)
            DrawCameraComponent(details);

        if (showMeshRenderer && details.Mesh.Valid)
            DrawMeshRendererComponent(details);

        if (showAssetRefs && details.SceneRef.Valid)
            DrawAssetRefComponent(details);

        if (showLight && details.Light.Valid)
            DrawLightComponent(details);

        if (details.Script.Valid)
            DrawScriptComponent(details);

        if ((details.RigidBody.Valid || details.Collider.Valid || details.HasCharacterController || details.Joint.has_value()) &&
            ImGui::CollapsingHeader("Physics", ImGuiTreeNodeFlags_DefaultOpen))
        {
            if (details.RigidBody.Valid) DrawRigidBodyComponent(details);
            if (details.Collider.Valid) DrawColliderComponent(details);
            if (details.HasCharacterController) DrawCharacterController(details);
            if (details.Joint) DrawJointComponent(details);
        }
        
        DrawAddComponentButton(details);
    }
    void XJInspectorPanel::DrawTransformComponent(const XJEditorEntityDetailsView& details)
    {
        if (!DrawComponentFrame("Transform", XJEditorComponentType::Transform, details))
            return;

        const auto space = mState.TransformTools.Space;
        const bool world = space == XJEditorTransformSpace::World;

        const bool readable = details.Transform.Valid && (!world || details.Transform.World.Valid);

        ImGui::TextUnformatted(world ? "World coordinates" : "Local coordinates");

        if (world)
        {
            ImGui::TextWrapped(
                "Scale is lossy world scale. "
                "Values must be non-negative; "
                "local reflection signs are preserved.");
        }

        if (!readable)
        {
            const auto& error = details.Transform.World.Error;

            ImGui::TextWrapped(
                "%s",
                error.empty()
                    ? "Transform data is unavailable."
                    : error.c_str());

            ImGui::TreePop();
            return;
        }

        glm::dvec3 position = world ? details.Transform.World.Position : glm::dvec3{details.Transform.Position};
        glm::dvec3 rotation = world ? details.Transform.World.Rotation : glm::dvec3{details.Transform.Rotation};
        glm::dvec3 scale = world ? details.Transform.World.Scale : glm::dvec3{details.Transform.Scale};

        auto fields = XJEditorTransformFields::None;

        const bool editable =
            !mState.WorkspaceReadOnly &&
            !mState.RuntimeInspection;

        // 实体或空间改变时，不能复用之前输入框的交互 ID。
        const std::string entityId = std::to_string(details.Id);

        ImGui::PushID(entityId.c_str());
        ImGui::PushID(static_cast<int>(space));

        ImGui::BeginDisabled(!editable);

        const auto drawVector = [](const char* name, const char* id, glm::dvec3& value, float speed)
        {
            double values[3] = {value.x, value.y, value.z};

            ImGui::TextUnformatted(name);
            ImGui::SetNextItemWidth(-1.0f);

            // 双精度输入避免 World 快照先被截断到 float。
            const bool changed = ImGui::DragScalarN(
                id,
                ImGuiDataType_Double,
                values,
                3,
                speed,
                nullptr,
                nullptr,
                "%.6g");

            if (changed)
            {
                value = {values[0], values[1], values[2]};
            }

            return changed;
        };

        if (drawVector("Position", "##Position", position, 0.1f))
        {
            fields = fields | XJEditorTransformFields::Position;
        }

        if (drawVector("Rotation", "##Rotation", rotation, 1.0f))
        {
            fields = fields | XJEditorTransformFields::Rotation;
        }

        if (drawVector("Scale", "##Scale", scale, 0.01f))
        {
            fields = fields | XJEditorTransformFields::Scale;
        }

        ImGui::EndDisabled();

        ImGui::PopID();
        ImGui::PopID();

        if (editable && fields != XJEditorTransformFields::None)
        {
            XJEditorUpdateTransformRequest request;

            request.EntityId = details.Id;
            request.Space = space;
            request.Fields = fields;
            request.Position = position;
            request.Rotation = rotation;
            request.Scale = scale;

            mState.SceneRequests.UpdateTransform = request;
            mState.SceneRequests.RequestUpdateTransform = true;
        }

        const auto& feedback = mState.TransformEditFeedback;

        if (feedback.EntityId == details.Id &&
            feedback.Space == space &&
            !feedback.Error.empty())
        {
            ImGui::TextColored(
                ImVec4(1.0f, 0.45f, 0.35f, 1.0f),
                "Transform edit rejected");

            ImGui::TextWrapped(
                "%s",
                feedback.Error.c_str());
        }

        ImGui::TreePop();

    }

    void XJInspectorPanel::DrawCameraComponent(const XJEditorEntityDetailsView& details)
    {
        if (!DrawComponentFrame("Camera", XJEditorComponentType::Camera, details))
            return;

        float fov = details.Camera.Fov;
        float nearPlane = details.Camera.NearPlane;
        float farPlane = details.Camera.FarPlane;

        //show FOV, near/far planes, mode 显示摄像机的 FOV、近远裁剪面和当前模式，允许用户修改这些属性
        bool changed = false;

        changed |= ImGui::DragFloat("FOV", &fov, 1.0f, 1.0f, 179.0f);
        changed |= ImGui::DragFloat("Near", &nearPlane, 0.01f, 0.001f, 1000.0f, "%.3f");
        changed |= ImGui::DragFloat("Far", &farPlane, 1.0f, 0.1f, 10000.0f, "%.1f");

        ImGui::LabelText("Mode", "%s", details.Camera.ModeName.c_str());

        if (changed)
        {
            mState.SceneRequests.RequestUpdateCamera = true;
            mState.SceneRequests.UpdateCamera.EntityId = details.Id;
            mState.SceneRequests.UpdateCamera.Fov = fov;
            mState.SceneRequests.UpdateCamera.NearPlane = nearPlane;
            mState.SceneRequests.UpdateCamera.FarPlane = farPlane;
        }

        ImGui::TreePop();
    }

    void XJInspectorPanel::DrawAssetRefComponent(const XJEditorEntityDetailsView& details)
    {
        if (!DrawComponentFrame("Scene Asset Ref", XJEditorComponentType::SceneAssetRef, details))
            return;

        ImGui::LabelText("Source Scene URI", "%s", details.SceneRef.SourceSceneUri.c_str());
        ImGui::LabelText("Source Entity UUID", "0x%016llX", details.SceneRef.SourceEntity);

        ImGui::TreePop();
    }

    void XJInspectorPanel::DrawAssetDetails(XJAssetHandle handle)
    {
        if(!mState.AssetRegistry)
        {
            ImGui::Text("No Asset Registry");
            return;
        }

        // 选中资产与资产版本号都未变时复用快照，避免每帧解析 JSON / glTF。
        const uint64_t epoch = mState.AssetDetailEpoch;
        if (handle != mCachedAssetHandle || epoch != mCachedAssetEpoch)
        {
            mCachedAssetHandle = handle;
            mCachedAssetEpoch = epoch;
            mCachedAssetDetails = XJEditorAssetService::BuildAssetDetailsView(*mState.AssetRegistry, handle);
        }

        const XJEditorAssetDetailsView& details = mCachedAssetDetails;

        if (!details.Valid)
        {
            ImGui::Text("Asset not found: 0x%016llX", static_cast<uint64_t>(handle));
            return;
        }

        if (ImGui::CollapsingHeader("Asset", ImGuiTreeNodeFlags_DefaultOpen))
        {
            ImGui::LabelText("Name", "%s", details.Name.c_str());
            ImGui::LabelText("Handle", "0x%016llX", static_cast<uint64_t>(details.Handle));
            ImGui::LabelText("Type", "%s", AssetTypeToString(details.Type));
            ImGui::LabelText("Source", "%s", details.SourcePath.string().c_str());
            ImGui::LabelText("Imported", "%s", details.ImportedPath.string().c_str());
        }

        if (details.HasShaderValidation)
        {
            if (ImGui::CollapsingHeader("Shader Validation", ImGuiTreeNodeFlags_DefaultOpen))
            {
                ImGui::LabelText("Shader", "%s", details.ShaderPath.string().c_str());
                DrawShaderValidationView(details.ShaderValidation);
            }
        }

        if (details.HasMeshBounds)
            DrawMeshBoundsView(details.MeshBounds);
    }


    void XJInspectorPanel::DrawAddComponentButton(const XJEditorEntityDetailsView& details)
    {
        ImGui::Separator();

        if (ImGui::Button("Add Component", ImVec2(-1.0f, 0.0f)))
            ImGui::OpenPopup("AddComponentPopup");
        
        if(ImGui::BeginPopup("AddComponentPopup"))
        {
            bool hasAnyAvailable = false;

            if(!details.Transform.Valid)
            {
                hasAnyAvailable = true;
                if(ImGui::MenuItem("Transform"))
                    RequestAddComponent(details, XJEditorComponentType::Transform);
            }

            if (!details.Camera.Valid)
            {
                hasAnyAvailable = true;
                if (ImGui::MenuItem("Camera"))
                    RequestAddComponent(details, XJEditorComponentType::Camera);
            }

            if (!details.Mesh.Valid)
            {
                hasAnyAvailable = true;
                if (ImGui::MenuItem("Mesh Renderer"))
                    RequestAddComponent(details, XJEditorComponentType::MeshRenderer);
            }

            if (!details.SceneRef.Valid)
            {
                hasAnyAvailable = true;
                if (ImGui::MenuItem("Scene Asset Ref"))
                    RequestAddComponent(details, XJEditorComponentType::SceneAssetRef);
            }

            if (!details.Light.Valid)
            {
                hasAnyAvailable = true;
                if (ImGui::MenuItem("Light"))
                    RequestAddComponent(details, XJEditorComponentType::Light);
            }

            if (!details.Script.Valid)
            {
                hasAnyAvailable = true;
                if (ImGui::MenuItem("Script"))
                    RequestAddComponent(details, XJEditorComponentType::Script);
            }

            if (!details.HasCharacterController)
            {
                if (ImGui::MenuItem("Character Controller", nullptr, false, !details.RigidBody.Valid))
                    RequestAddComponent(details, XJEditorComponentType::CharacterController);
                if (details.RigidBody.Valid && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                    ImGui::SetTooltip("Remove Rigid Body first");
                hasAnyAvailable |= !details.RigidBody.Valid;
            }

            if (!details.RigidBody.Valid && !details.HasCharacterController)
            {
                hasAnyAvailable = true;
                if (ImGui::MenuItem("Rigid Body"))
                    RequestAddComponent(details, XJEditorComponentType::RigidBody);
            }

            if (!details.Collider.Valid)
            {
                hasAnyAvailable = true;
                if (ImGui::MenuItem("Collider"))
                    RequestAddComponent(details, XJEditorComponentType::Collider);
            }

            if (!details.Joint && !mState.WorkspaceReadOnly && !mState.RuntimeInspection) 
            {
                hasAnyAvailable = true;
                if (ImGui::MenuItem("Physics Joint")) RequestAddComponent(details, XJEditorComponentType::PhysicsJoint);
            }

            if (!hasAnyAvailable)
                ImGui::TextDisabled("No components available");

            

            ImGui::EndPopup();
        }
    }

    void XJInspectorPanel::RequestAddComponent(const XJEditorEntityDetailsView& details, XJEditorComponentType componentType)
    {
        if (details.Id == XJ_INVALID_EDITOR_ENTITY_ID)
            return;

        mState.SceneRequests.RequestAddComponent = true;
        mState.SceneRequests.AddComponent.EntityId = details.Id;
        mState.SceneRequests.AddComponent.ComponentType = componentType;
    }

    //组件 统一外框函数
    bool XJInspectorPanel::DrawComponentFrame(const char* label, XJEditorComponentType componentType, const XJEditorEntityDetailsView& details)
    {
        ImGui::PushID(label);

        ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_Framed | 
                                   ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_AllowOverlap;

        bool open = ImGui::TreeNodeEx("##ComponentFrame", flags, "%s", label);
        

        float buttonSize = ImGui::GetFrameHeight();
        float buttonX = ImGui::GetWindowContentRegionMax().x - buttonSize - ImGui::GetStyle().FramePadding.x;
        ImGui::SameLine(buttonX);

        if (ImGui::SmallButton("...##ComponentOptionsButton"))
            ImGui::OpenPopup("ComponentOptions");
        
        DrawComponentOptionsMenu(label, componentType, details);

        ImGui::PopID();

        return open;
    }

    void XJInspectorPanel::DrawComponentOptionsMenu(const char* label, XJEditorComponentType componentType, const XJEditorEntityDetailsView& details)
    {
        if (!ImGui::BeginPopup("ComponentOptions"))
            return;

        const bool isTransform = componentType == XJEditorComponentType::Transform;
        const char* copyLabel = isTransform ? "Copy Local TRS" : "Copy Component";
        const char* pasteLabel = isTransform ? "Paste Local TRS" : "Paste Component";

        if (ImGui::MenuItem(copyLabel))
            CopyComponent(details, componentType);

        ImGui::Separator();

        bool canPaste = CanPasteComponent(componentType);
        if (ImGui::MenuItem(pasteLabel, nullptr, false, canPaste))
            PasteComponent(details, componentType);

        ImGui::Separator();

        if (ImGui::MenuItem("Delete Component"))
            RequestDeleteComponent(details, componentType);

        ImGui::EndPopup();
    }

    void XJInspectorPanel::RequestDeleteComponent(const XJEditorEntityDetailsView& details, XJEditorComponentType componentType)
    {
        if(details.Id == XJ_INVALID_EDITOR_ENTITY_ID)
            return;

        mState.SceneRequests.RequestDeleteComponent = true;
        mState.SceneRequests.DeleteComponent.EntityId = details.Id;
        mState.SceneRequests.DeleteComponent.ComponentType = componentType;
    }

    std::string XJInspectorPanel::BuildComponentClipboardText(const XJEditorEntityDetailsView& details, XJEditorComponentType componentType) const
    {
        char buffer[1024] = {};

        switch (componentType)
        {
            case XJEditorComponentType::Transform:
            {
                std::snprintf(
                    buffer,
                    sizeof(buffer),
                    "Transform (Local)\nPosition: %.3f %.3f %.3f\nRotation: %.3f %.3f %.3f\nScale: %.3f %.3f %.3f",
                    details.Transform.Position.x,
                    details.Transform.Position.y,
                    details.Transform.Position.z,
                    details.Transform.Rotation.x,
                    details.Transform.Rotation.y,
                    details.Transform.Rotation.z,
                    details.Transform.Scale.x,
                    details.Transform.Scale.y,
                    details.Transform.Scale.z);
                return buffer;
            }

            case XJEditorComponentType::Camera:
            {
                std::snprintf(
                    buffer,
                    sizeof(buffer),
                    "Camera\nFOV: %.3f\nNear: %.3f\nFar: %.3f\nMode: %s",
                    details.Camera.Fov,
                    details.Camera.NearPlane,
                    details.Camera.FarPlane,
                    details.Camera.ModeName.c_str());
                return buffer;
            }

            case XJEditorComponentType::MeshRenderer:
            {
                std::snprintf(
                    buffer,
                    sizeof(buffer),
                    "Mesh Renderer\nMesh Asset: 0x%016llX\nMesh URI: %s",
                    static_cast<unsigned long long>(details.Mesh.MeshAsset),
                    details.Mesh.MeshUri.c_str());
                return buffer;
            }

            case XJEditorComponentType::SceneAssetRef:
            {
                std::snprintf(
                    buffer,
                    sizeof(buffer),
                    "Scene Asset Ref\nSource Scene URI: %s\nSource Entity UUID: 0x%016llX",
                    details.SceneRef.SourceSceneUri.c_str(),
                    static_cast<unsigned long long>(details.SceneRef.SourceEntity));
                return buffer;
            }

            case XJEditorComponentType::Light:
            {
                std::snprintf(
                    buffer,
                    sizeof(buffer),
                    "Light\nType: %d\nEnabled: %d\nColor: %.3f %.3f %.3f\nIntensity: %.3f\nRange: %.3f\nInner Angle: %.3f\nOuter Angle: %.3f",
                    details.Light.Type,
                    details.Light.Enabled ? 1 : 0,
                    details.Light.Color.x,
                    details.Light.Color.y,
                    details.Light.Color.z,
                    details.Light.Intensity,
                    details.Light.Range,
                    details.Light.InnerAngleDegrees,
                    details.Light.OuterAngleDegrees);
                return buffer;
            }

            case XJEditorComponentType::Script:
            {
                std::snprintf(
                    buffer,
                    sizeof(buffer),
                    "Script\nSlots: %zu",
                    details.Script.Slots.size());
                return buffer;
            }

            default:
                return "Unknown Component";
        }
    }
    void XJInspectorPanel::CopyComponent(const XJEditorEntityDetailsView& details, XJEditorComponentType componentType)
    {
        std::string text = BuildComponentClipboardText(details, componentType);
        ImGui::SetClipboardText(text.c_str());

        mState.ComponentClipboard = {};
        mState.ComponentClipboard.Valid = true;
        mState.ComponentClipboard.ComponentType = componentType;

        switch (componentType)
        {
            case XJEditorComponentType::Transform:
            {
                mState.ComponentClipboard.Position = details.Transform.Position;
                mState.ComponentClipboard.Rotation = details.Transform.Rotation;
                mState.ComponentClipboard.Scale = details.Transform.Scale;
                break;
            }

            case XJEditorComponentType::Camera:
            {
                mState.ComponentClipboard.Fov = details.Camera.Fov;
                mState.ComponentClipboard.NearPlane = details.Camera.NearPlane;
                mState.ComponentClipboard.FarPlane = details.Camera.FarPlane;
                break;
            }

            case XJEditorComponentType::Light:
            {
                mState.ComponentClipboard.LightType = details.Light.Type;
                mState.ComponentClipboard.LightEnabled = details.Light.Enabled;
                mState.ComponentClipboard.LightColor = details.Light.Color;
                mState.ComponentClipboard.LightIntensity = details.Light.Intensity;
                mState.ComponentClipboard.LightRange = details.Light.Range;
                mState.ComponentClipboard.LightInnerAngleDegrees = details.Light.InnerAngleDegrees;
                mState.ComponentClipboard.LightOuterAngleDegrees = details.Light.OuterAngleDegrees;
                break;
            }

            default:
                break;
        }
    }

    bool XJInspectorPanel::CanPasteComponent(XJEditorComponentType componentType) const
    {
        if (!mState.ComponentClipboard.Valid)
            return false;

        if (mState.ComponentClipboard.ComponentType != componentType)
            return false;

        return componentType == XJEditorComponentType::Transform ||
               componentType == XJEditorComponentType::Camera ||
               componentType == XJEditorComponentType::Light;
    }

    void XJInspectorPanel::PasteComponent(const XJEditorEntityDetailsView& details, XJEditorComponentType componentType)
    {
        if (details.Id == XJ_INVALID_EDITOR_ENTITY_ID)
            return;

        if (!CanPasteComponent(componentType))
            return;

        switch (componentType)
        {
            case XJEditorComponentType::Transform:
            {
                if (!details.Transform.Valid || mState.WorkspaceReadOnly || mState.RuntimeInspection)
                {
                    return;
                }

                XJEditorUpdateTransformRequest request;

                request.EntityId = details.Id;
                request.Space = XJEditorTransformSpace::Local;
                request.Fields = XJEditorTransformFields::All;
                request.Position = glm::dvec3{mState.ComponentClipboard.Position};
                request.Rotation = glm::dvec3{mState.ComponentClipboard.Rotation};
                request.Scale = glm::dvec3{mState.ComponentClipboard.Scale};

                mState.SceneRequests.UpdateTransform = request;
                mState.SceneRequests.RequestUpdateTransform = true;

                break;
            }

            case XJEditorComponentType::Camera:
            {
                if (!details.Camera.Valid)
                    return;

                mState.SceneRequests.RequestUpdateCamera = true;
                mState.SceneRequests.UpdateCamera.EntityId = details.Id;
                mState.SceneRequests.UpdateCamera.Fov = mState.ComponentClipboard.Fov;
                mState.SceneRequests.UpdateCamera.NearPlane = mState.ComponentClipboard.NearPlane;
                mState.SceneRequests.UpdateCamera.FarPlane = mState.ComponentClipboard.FarPlane;
                break;
            }

            case XJEditorComponentType::Light:
            {
                if (!details.Light.Valid)
                    return;

                mState.SceneRequests.RequestUpdateLight = true;
                mState.SceneRequests.UpdateLight.EntityId = details.Id;
                mState.SceneRequests.UpdateLight.Type = mState.ComponentClipboard.LightType;
                mState.SceneRequests.UpdateLight.Enabled = mState.ComponentClipboard.LightEnabled;
                mState.SceneRequests.UpdateLight.Color = mState.ComponentClipboard.LightColor;
                mState.SceneRequests.UpdateLight.Intensity = mState.ComponentClipboard.LightIntensity;
                mState.SceneRequests.UpdateLight.Range = mState.ComponentClipboard.LightRange;
                mState.SceneRequests.UpdateLight.InnerAngleDegrees = mState.ComponentClipboard.LightInnerAngleDegrees;
                mState.SceneRequests.UpdateLight.OuterAngleDegrees = mState.ComponentClipboard.LightOuterAngleDegrees;
                break;
            }

            default:
                break;
        }
    }

    void XJInspectorPanel::DrawMeshRendererComponent(const XJEditorEntityDetailsView& details)
    {
        if (!DrawComponentFrame("Mesh Renderer", XJEditorComponentType::MeshRenderer, details))
            return;

        ImGui::SeparatorText("Static Mesh##MeshSection");// "##" 后缀用于区分与下方 LabelText("Static Mesh") 的 ImGuiID，显示文本仍为 "Static Mesh"

        ImGui::LabelText("Static Mesh", "0x%016llX", static_cast<uint64_t>(details.Mesh.MeshAsset));//显示实体引用的网格资源的句柄，格式化为 16 位十六进制数
        ImGui::LabelText("Mesh URI", "%s", details.Mesh.MeshUri.c_str());//显示实体引用的网格资源的句柄，格式化为 16 位十六进制数

/*
        std::string uri = meshRef.Mesh.ToUri();//显示网格资源的 URI，提供更友好的资源标识
        ImGui::LabelText("Mesh URI", "%s", uri.c_str());

         // TODO: Materials array display (from XJMaterialAssetRefComponent) 显示实体引用的材质资源，可能需要从另一个组件（如 XJMaterialAssetRefComponent）获取材质信息，并以列表形式显示
        if(entity->HasComponent<XJMaterialAssetRefComponent>())
        {
            auto& materialRef = entity->GetComponent<XJMaterialAssetRefComponent>();
            ImGui::Separator();//分割线
            ImGui::TextUnformatted("Materials:");//材质列表标题
            if(materialRef.Materials.empty())
            {
                ImGui::TextDisabled("No materials assigned.");//如果没有材质，显示提示信息
            }
            else
            {
                for(size_t i = 0; i < materialRef.Materials.size(); ++i)
                {
                    const auto& mat = materialRef.Materials[i];
                    std::string matUri = mat.ToUri();
                    ImGui::BulletText("Material %zu: %s", i, matUri.c_str());//显示每个材质的 URI，使用项目符号列表格式
                }
            }
        }
*/
        DrawMeshSelector(details);
        DrawMeshAssetDropTarget(details);

        DrawMaterialSlots(details);

        ImGui::TreePop();
    }

    void XJInspectorPanel::DrawMaterialSlots(const XJEditorEntityDetailsView& details)
    {
        ImGui::Spacing();
        ImGui::SeparatorText("Materials");

        if(details.Mesh.MaterialSlots.empty())
        {
            ImGui::TextDisabled("No Material Slots");
            return;
        }

        for(const auto& slot : details.Mesh.MaterialSlots)
        {
            ImGui::PushID(static_cast<int>(slot.SlotIndex));
            ImGui::Text("Element %u", slot.SlotIndex);

            if(slot.HasMaterialAsset)
            {//多个材质
                ImGui::LabelText("Material", "0x%016llX", static_cast<uint64_t>(slot.MaterialAsset));
                ImGui::LabelText("URI", "%s", slot.MaterialUri.c_str());
            }
            else
            {
                ImGui::LabelText("Material", "%s", slot.DisplayName.empty() ? "Default Unlit Material" : slot.DisplayName.c_str());
            }

            DrawMaterialSelector(details, slot);
            DrawMaterialParameters(details, slot);
            ImGui::Separator();

            ImGui::PopID();
        }
    }
    void XJInspectorPanel::DrawMaterialParameters(const XJEditorEntityDetailsView& details, const XJEditorMaterialSlotView& slot)
    {
        if(!slot.HasMaterialAsset)
            return;

        if(slot.Parameters.empty())
        {
           //ImGui::LabelText("Material Path", "%s", slot.MaterialPath.string().c_str());
           //ImGui::LabelText("Shader Path", "%s", slot.ShaderPath.string().c_str());
           //ImGui::LabelText("Parameter Count", "%zu", slot.Parameters.size());
            ImGui::TextDisabled("No editable parameters");
            return;
        }
        if (!ImGui::TreeNodeEx("Parameters", ImGuiTreeNodeFlags_DefaultOpen))
            return;
        
        ImGui::TextDisabled("Material: %s", slot.MaterialPath.string().c_str());
        ImGui::TextDisabled("Shader: %s", slot.ShaderPath.string().c_str());
        ImGui::TextDisabled("Parameter Count: %zu", slot.Parameters.size());

        std::string currentCategory;

        for (const auto& parameter : slot.Parameters)
        {
            if (!parameter.Category.empty() && parameter.Category != currentCategory)
            {
                currentCategory = parameter.Category;
                ImGui::SeparatorText(currentCategory.c_str());
            }

            DrawMaterialParameterControl(details, slot, parameter);
        }

        ImGui::TreePop();  
    }


    void XJInspectorPanel::DrawMaterialParameterControl(const XJEditorEntityDetailsView& details, const XJEditorMaterialSlotView& slot, const XJEditorMaterialParameterView& parameter)
    {
        if (!parameter.Editable)
        {
            ImGui::TextDisabled("%s", parameter.DisplayName.c_str());
            return;
        }

        const char* label = parameter.DisplayName.empty() ? parameter.Name.c_str() : parameter.DisplayName.c_str();


        ImGui::PushID(parameter.Name.c_str());
        auto DrawParameterPrefix = [&]()
        {
            ImGui::TextUnformatted(label);

            if (parameter.IsOverride)
            {
                ImGui::SameLine();
                if (ImGui::SmallButton("R"))
                    RequestResetMaterialParameter(details, slot, parameter);

                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Reset To Default");
            }

            ImGui::SameLine();
            ImGui::SetNextItemWidth(-1.0f);
        };

        switch (parameter.Type)
        {
            case XJEditorMaterialParameterType::Float:
            {
                float value = 0.0f;
                if (std::holds_alternative<float>(parameter.Value))
                    value = std::get<float>(parameter.Value);

                DrawParameterPrefix();

                bool changed = parameter.HasRange
                    ? ImGui::SliderFloat("##Value", &value, parameter.Min, parameter.Max)
                    : ImGui::DragFloat("##Value", &value, 0.01f);

                if (changed)
                    RequestSetMaterialParameter(details, slot, parameter, value);

                break;
            }

            case XJEditorMaterialParameterType::Int:
            {
                int value = 0;
                if (std::holds_alternative<int>(parameter.Value))
                    value = std::get<int>(parameter.Value);

                DrawParameterPrefix();

                bool changed = parameter.HasRange
                    ? ImGui::SliderInt("##Value", &value, static_cast<int>(parameter.Min), static_cast<int>(parameter.Max))
                    : ImGui::DragInt("##Value", &value, 1.0f);

                if (changed)
                    RequestSetMaterialParameter(details, slot, parameter, value);

                break;
            }

            case XJEditorMaterialParameterType::Bool:
            {
                bool value = false;
                if (std::holds_alternative<bool>(parameter.Value))
                    value = std::get<bool>(parameter.Value);

                DrawParameterPrefix();

                if (ImGui::Checkbox("##Value", &value))
                    RequestSetMaterialParameter(details, slot, parameter, value);
                    
                break;
            }

            case XJEditorMaterialParameterType::Vec2:
            {
                glm::vec2 value(0.0f);
                if (std::holds_alternative<glm::vec2>(parameter.Value))
                    value = std::get<glm::vec2>(parameter.Value);

                float raw[2] = { value.x, value.y };

                DrawParameterPrefix();

                bool changed = ImGui::DragFloat2("##Value", raw, 0.01f);
                if (changed)
                    RequestSetMaterialParameter(details, slot, parameter, glm::vec2(raw[0], raw[1]));

                break;
            }

            case XJEditorMaterialParameterType::Vec3:
            {
                glm::vec3 value(0.0f);
                if (std::holds_alternative<glm::vec3>(parameter.Value))
                    value = std::get<glm::vec3>(parameter.Value);

                float raw[3] = { value.x, value.y, value.z };

                DrawParameterPrefix();

                bool changed = ImGui::DragFloat3("##Value", raw, 0.01f);
                if (changed)
                    RequestSetMaterialParameter(details, slot, parameter, glm::vec3(raw[0], raw[1], raw[2]));

                break;
            }

            case XJEditorMaterialParameterType::Vec4:
            {
                glm::vec4 value(0.0f);
                if (std::holds_alternative<glm::vec4>(parameter.Value))
                    value = std::get<glm::vec4>(parameter.Value);
                
                float raw[4] = { value.x, value.y, value.z, value.w };

                DrawParameterPrefix();

                bool changed = ImGui::DragFloat4("##Value", raw, 0.01f);
                if (changed)
                    RequestSetMaterialParameter(details, slot, parameter, glm::vec4(raw[0], raw[1], raw[2], raw[3]));

                break;
            }

            case XJEditorMaterialParameterType::Color3:
            {
                glm::vec3 value(1.0f);
                if (std::holds_alternative<glm::vec3>(parameter.Value))
                    value = std::get<glm::vec3>(parameter.Value);
                
                float raw[3] = { value.x, value.y, value.z };

                DrawParameterPrefix();

                bool changed = ImGui::ColorEdit3("##Value", raw);

                if (changed)
                    RequestSetMaterialParameter(details, slot, parameter, glm::vec3(raw[0], raw[1], raw[2]));

                break;
            }

            case XJEditorMaterialParameterType::Color4:
            {
                glm::vec4 value(1.0f);
                if (std::holds_alternative<glm::vec4>(parameter.Value))
                    value = std::get<glm::vec4>(parameter.Value);

                float raw[4] = { value.x, value.y, value.z, value.w };
                DrawParameterPrefix();

                bool changed = ImGui::ColorEdit4("##Value", raw);
                if (changed)
                    RequestSetMaterialParameter(details, slot, parameter, glm::vec4(raw[0], raw[1], raw[2], raw[3]));

                break;
            }

            case XJEditorMaterialParameterType::Texture2D:
            case XJEditorMaterialParameterType::TextureCube:
            {
                XJAssetHandle value = 0;
                if (std::holds_alternative<XJAssetHandle>(parameter.Value))
                    value = std::get<XJAssetHandle>(parameter.Value);

                DrawParameterPrefix();

                ImGui::Text("0x%016llX", static_cast<uint64_t>(value));

                std::string popupId = "SelectTexturePopup##" + std::to_string(slot.SlotIndex) + parameter.Name;

                ImGui::SameLine();
                if (ImGui::Button(("Select Texture##" + parameter.Name).c_str()))
                    ImGui::OpenPopup(popupId.c_str());

                if (ImGui::BeginPopup(popupId.c_str()))
                {
                    bool found = false;

                    if (ImGui::Selectable("None", value == 0))
                    {
                        RequestSetMaterialParameter(details, slot, parameter, static_cast<XJAssetHandle>(0));
                        ImGui::CloseCurrentPopup();
                    }

                    if (mState.AssetRegistry)
                    {
                        const auto metas = mState.AssetRegistry->XJGetAllMetas();
                        for (const auto& [handle, meta] : metas)
                        {
                            if (meta.Type != XJAssetType::Texture)
                                continue;

                            found = true;

                            if (ImGui::Selectable(meta.Name.c_str(), value == handle))
                            {
                                RequestSetMaterialParameter(details, slot, parameter, handle);
                                ImGui::CloseCurrentPopup();
                            }

                            if (ImGui::IsItemHovered())
                                ImGui::SetTooltip("%s", meta.SourcePath.string().c_str());
                        }
                    }

                    if (!found)
                        ImGui::TextDisabled("No texture assets found");

                    ImGui::EndPopup();
                }

                break;
            }

            default:
                ImGui::TextDisabled("%s: Unsupported parameter", label);
                break;
        }



        ImGui::PopID();
    }

    void XJInspectorPanel::RequestSetMaterialParameter(const XJEditorEntityDetailsView& details, const XJEditorMaterialSlotView& slot, const XJEditorMaterialParameterView& parameter, const XJEditorMaterialParameterValue& value)
    {
        if (details.Id == XJ_INVALID_EDITOR_ENTITY_ID || !slot.HasMaterialAsset || slot.MaterialAsset == 0)
            return;

        mState.SceneRequests.RequestSetMaterialParameter = true;
        mState.SceneRequests.SetMaterialParameter.EntityId = details.Id;
        mState.SceneRequests.SetMaterialParameter.SlotIndex = slot.SlotIndex;
        mState.SceneRequests.SetMaterialParameter.MaterialAsset = slot.MaterialAsset;
        mState.SceneRequests.SetMaterialParameter.ParameterName = parameter.Name;
        mState.SceneRequests.SetMaterialParameter.Value = value;
    }
   
    void XJInspectorPanel::RequestSetMeshRendererMesh(const XJEditorEntityDetailsView& details, XJAssetHandle meshAsset)
    {
        if (details.Id == XJ_INVALID_EDITOR_ENTITY_ID || meshAsset == 0)
            return;

        mState.SceneRequests.RequestSetMeshRendererMesh = true;
        mState.SceneRequests.SetMeshRendererMesh.EntityId = details.Id;
        mState.SceneRequests.SetMeshRendererMesh.MeshAsset = meshAsset;
    }

    void XJInspectorPanel::DrawMeshSelector(const XJEditorEntityDetailsView& details)
    {
        if (!mState.AssetRegistry)
        {
            ImGui::TextDisabled("No Asset Registry");
            return;
        }

        ImGui::Spacing();

        if (ImGui::Button("Select Mesh or Model", ImVec2(-1.0f, 0.0f)))
        {
            // 每次打开选择器都从空搜索开始，避免跨实体或跨场景残留。
            std::memset(mMeshSearchBuffer, 0, sizeof(mMeshSearchBuffer));
            ImGui::OpenPopup("SelectMeshPopup");
        }

        if (ImGui::BeginPopup("SelectMeshPopup"))
        {
            ImGui::SetNextItemWidth(260.0f);
            ImGui::InputText("Search", mMeshSearchBuffer, sizeof(mMeshSearchBuffer));

            ImGui::Separator();

            const std::string search = mMeshSearchBuffer;

            bool found = false;

            const auto metas = mState.AssetRegistry->XJGetAllMetas();
            for (const auto& [handle, meta] : metas)
            {
                if (meta.Type != XJAssetType::Mesh && meta.Type != XJAssetType::Model)
                    continue;

                if (!search.empty() && meta.Name.find(search) == std::string::npos)
                    continue;

                found = true;

                bool selected = details.Mesh.MeshAsset == handle;
                if (ImGui::Selectable(meta.Name.c_str(), selected))
                {
                    RequestSetMeshRendererMesh(details, handle);
                    ImGui::CloseCurrentPopup();
                }

                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", meta.SourcePath.string().c_str());
            }

            if (!found)
                ImGui::TextDisabled("No mesh assets found");

            ImGui::EndPopup();
        }
    }

    void XJInspectorPanel::DrawMeshAssetDropTarget(const XJEditorEntityDetailsView& details)
    {
        ImGui::Spacing();
    
        ImGui::Button("Drop Mesh or Model Here", ImVec2(-1.0f, 0.0f));
    
        if (!ImGui::BeginDragDropTarget())
            return;
    
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(XJ_ASSET_PAYLOAD_NAME))
        {
            if (payload->DataSize == sizeof(XJEditorAssetDragPayload))
            {
                const auto* assetPayload = static_cast<const XJEditorAssetDragPayload*>(payload->Data);
            
                if (assetPayload &&
                    (assetPayload->Type == XJAssetType::Mesh || assetPayload->Type == XJAssetType::Model) &&
                    assetPayload->Handle != 0)
                {
                    RequestSetMeshRendererMesh(details, assetPayload->Handle);
                }
            }
        }
    
        ImGui::EndDragDropTarget();
    }
    void XJInspectorPanel::DrawMaterialSelector(const XJEditorEntityDetailsView& details, const XJEditorMaterialSlotView& slot)
    {
        if(!mState.AssetRegistry)
        {
            ImGui::TextDisabled("No Asset Registry");
            return;

        }

        std::string popupId = "SelectMaterialPopup##" + std::to_string(slot.SlotIndex);

        if (ImGui::Button("Select Material", ImVec2(-1.0f, 0.0f)))
        {
            // 不按 slot 建静态 map，避免多场景/多 Inspector 共享和无限增长。
            std::memset(mMaterialSearchBuffer, 0, sizeof(mMaterialSearchBuffer));
            ImGui::OpenPopup(popupId.c_str());
        }
        
        if(ImGui::BeginPopup(popupId.c_str()))
        {
            ImGui::SetNextItemWidth(260.0f);
            ImGui::InputText("Search", mMaterialSearchBuffer, sizeof(mMaterialSearchBuffer));

            ImGui::Separator();

            const std::string search = mMaterialSearchBuffer;

            bool found = false;
            const auto metas = mState.AssetRegistry->XJGetAllMetas();
            for (const auto& [handle, meta] : metas)
            {
                if (meta.Type != XJAssetType::Material)
                    continue;

                if (!search.empty() && meta.Name.find(search) == std::string::npos)
                    continue;

                found = true;

                bool selected = slot.MaterialAsset == handle;
                if (ImGui::Selectable(meta.Name.c_str(), selected))
                {
                    RequestSetMeshRendererMaterial(details, slot.SlotIndex, handle);
                    ImGui::CloseCurrentPopup();
                }

                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", meta.SourcePath.string().c_str());
            }

            if (!found)
                ImGui::TextDisabled("No material assets found");

            ImGui::EndPopup();
        }
        
        if (ImGui::Button("Reset To Default", ImVec2(-1.0f, 0.0f)))
            RequestResetMeshRendererMaterial(details, slot.SlotIndex);

    }
    void XJInspectorPanel::RequestSetMeshRendererMaterial(const XJEditorEntityDetailsView& details, uint32_t slotIndex, XJAssetHandle materialAsset)
    {
        if (details.Id == XJ_INVALID_EDITOR_ENTITY_ID || materialAsset == 0)
            return;

        mState.SceneRequests.RequestSetMeshRendererMaterial = true;
        mState.SceneRequests.SetMeshRendererMaterial.EntityId = details.Id;
        mState.SceneRequests.SetMeshRendererMaterial.SlotIndex = slotIndex;
        mState.SceneRequests.SetMeshRendererMaterial.MaterialAsset = materialAsset;
    }

    void XJInspectorPanel::RequestResetMeshRendererMaterial(const XJEditorEntityDetailsView& details, uint32_t slotIndex)
    {
        if (details.Id == XJ_INVALID_EDITOR_ENTITY_ID)
            return;

        mState.SceneRequests.RequestResetMeshRendererMaterial = true;
        mState.SceneRequests.ResetMeshRendererMaterial.EntityId = details.Id;
        mState.SceneRequests.ResetMeshRendererMaterial.SlotIndex = slotIndex;
    }

    void XJInspectorPanel::RequestResetMaterialParameter(const XJEditorEntityDetailsView& details, const XJEditorMaterialSlotView& slot, const XJEditorMaterialParameterView& parameter)
    {
        if (details.Id == XJ_INVALID_EDITOR_ENTITY_ID || !slot.HasMaterialAsset || slot.MaterialAsset == 0)
            return;

        mState.SceneRequests.RequestResetMaterialParameter = true;
        mState.SceneRequests.ResetMaterialParameter.EntityId = details.Id;
        mState.SceneRequests.ResetMaterialParameter.SlotIndex = slot.SlotIndex;
        mState.SceneRequests.ResetMaterialParameter.MaterialAsset = slot.MaterialAsset;
        mState.SceneRequests.ResetMaterialParameter.ParameterName = parameter.Name;
    }
    
    void XJInspectorPanel::DrawMeshBoundsView(const XJEditorMeshBoundsView& bounds)
    {
        if (!bounds.Valid)
            return;

        if (!ImGui::CollapsingHeader("Mesh Bounds", ImGuiTreeNodeFlags_DefaultOpen))
            return;

        ImGui::LabelText("Min", "%.4f, %.4f, %.4f", bounds.Min.x, bounds.Min.y, bounds.Min.z);
        ImGui::LabelText("Max", "%.4f, %.4f, %.4f", bounds.Max.x, bounds.Max.y, bounds.Max.z);
        ImGui::LabelText("Center", "%.4f, %.4f, %.4f", bounds.Center.x, bounds.Center.y, bounds.Center.z);
        ImGui::LabelText("Extents", "%.4f, %.4f, %.4f", bounds.Extents.x, bounds.Extents.y, bounds.Extents.z);

        if (bounds.Submeshes.empty())
            return;

        ImGui::Spacing();
        ImGui::SeparatorText("Submeshes");

        for (const auto& submesh : bounds.Submeshes)
        {
            ImGui::PushID(static_cast<int>(submesh.SubmeshIndex));
            ImGui::Text("Submesh %u (Slot %u)", submesh.SubmeshIndex, submesh.MaterialSlot);
            ImGui::Indent();
            ImGui::LabelText("Min", "%.4f, %.4f, %.4f", submesh.Min.x, submesh.Min.y, submesh.Min.z);
            ImGui::LabelText("Max", "%.4f, %.4f, %.4f", submesh.Max.x, submesh.Max.y, submesh.Max.z);
            ImGui::Unindent();
            ImGui::PopID();
        }
    }

    void XJInspectorPanel::DrawLightComponent(const XJEditorEntityDetailsView& details)
    {
        if (!DrawComponentFrame("Light", XJEditorComponentType::Light, details))
            return;

        int type = details.Light.Type;
        bool enabled = details.Light.Enabled;
        glm::vec3 color = details.Light.Color;
        float intensity = details.Light.Intensity;
        float range = details.Light.Range;
        float innerAngleDegrees = details.Light.InnerAngleDegrees;
        float outerAngleDegrees = details.Light.OuterAngleDegrees;

        static const char* kLightTypeNames[] = { "Directional", "Point", "Spot" };

        bool changed = false;

        if (ImGui::BeginCombo("Type", kLightTypeNames[type >= 0 && type < 3 ? type : 0]))
        {
            for (int i = 0; i < 3; ++i)
            {
                const bool selected = (type == i);
                if (ImGui::Selectable(kLightTypeNames[i], selected))
                {
                    type = i;
                    changed = true;
                }
            }
            ImGui::EndCombo();
        }

        changed |= ImGui::Checkbox("Enabled", &enabled);
        changed |= ImGui::ColorEdit3("Color", &color[0]);
        changed |= ImGui::DragFloat("Intensity", &intensity, 0.05f, 0.0f, 1000.0f, "%.2f");

        if (type == 1 || type == 2)
            changed |= ImGui::DragFloat("Range", &range, 0.1f, 0.001f, 100000.0f, "%.2f");

        if (type == 2)
        {
            const bool innerChanged = ImGui::DragFloat("Inner Angle", &innerAngleDegrees, 0.1f, 0.0f, 89.98f, "%.2f deg");
            if (innerChanged)
                innerAngleDegrees = std::clamp(innerAngleDegrees, 0.0f, outerAngleDegrees - 0.01f);

            const bool outerChanged = ImGui::DragFloat("Outer Angle", &outerAngleDegrees, 0.1f, 0.01f, 89.99f, "%.2f deg");
            if (outerChanged)
                outerAngleDegrees = std::clamp(outerAngleDegrees, innerAngleDegrees + 0.01f, 89.99f);

            changed |= innerChanged || outerChanged;
        }

        if (changed)
        {
            mState.SceneRequests.RequestUpdateLight = true;
            mState.SceneRequests.UpdateLight.EntityId = details.Id;
            mState.SceneRequests.UpdateLight.Type = type;
            mState.SceneRequests.UpdateLight.Enabled = enabled;
            mState.SceneRequests.UpdateLight.Color = color;
            mState.SceneRequests.UpdateLight.Intensity = intensity;
            mState.SceneRequests.UpdateLight.Range = range;
            mState.SceneRequests.UpdateLight.InnerAngleDegrees = innerAngleDegrees;
            mState.SceneRequests.UpdateLight.OuterAngleDegrees = outerAngleDegrees;
        }

        ImGui::TreePop();
    }

    void XJInspectorPanel::DrawScriptComponent(const XJEditorEntityDetailsView& details)
    {
        if (!DrawComponentFrame("Script", XJEditorComponentType::Script, details))
            return;

        auto requestAddScript = [&](XJAssetHandle handle)
        {
            if (handle == 0)
                return;
            mState.SceneRequests.RequestAddScriptSlot = true;
            mState.SceneRequests.AddScriptSlot.EntityId = details.Id;
            mState.SceneRequests.AddScriptSlot.ScriptAsset = handle;
        };

        if (details.Script.Slots.empty())
        {
            ImGui::TextDisabled("No scripts attached");
        }
        else
        {
            for (size_t index = 0; index < details.Script.Slots.size(); ++index)
            {
                const auto& slot = details.Script.Slots[index];
                ImGui::PushID(static_cast<int>(index));
                const std::string label = "Slot " + std::to_string(index);
                ImGui::SeparatorText(label.c_str());
                ImGui::LabelText("Script", "%s", slot.DisplayName.c_str());
                ImGui::LabelText("Asset", "0x%016llX",
                                 static_cast<unsigned long long>(slot.ScriptAsset));
                ImGui::LabelText("Slot UUID", "0x%016llX",
                                 static_cast<unsigned long long>(slot.SlotId));
                bool enabled = slot.Enabled;
                if (ImGui::Checkbox("Enabled", &enabled))
                {
                    mState.SceneRequests.RequestSetScriptSlotEnabled = true;
                    mState.SceneRequests.SetScriptSlotEnabled.EntityId = details.Id;
                    mState.SceneRequests.SetScriptSlotEnabled.SlotId = slot.SlotId;
                    mState.SceneRequests.SetScriptSlotEnabled.Enabled = enabled;
                }
                ImGui::LabelText("Overrides", "%u", slot.OverrideCount);
                if (ImGui::SmallButton("Remove"))
                {
                    mState.SceneRequests.RequestRemoveScriptSlot = true;
                    mState.SceneRequests.RemoveScriptSlot.EntityId = details.Id;
                    mState.SceneRequests.RemoveScriptSlot.SlotId = slot.SlotId;
                }
                ImGui::PopID();
            }
        }

        ImGui::Spacing();
        if (ImGui::Button("Add Script", ImVec2(-1.0f, 0.0f)))
            ImGui::OpenPopup("AddScriptSlotPopup");

        if (ImGui::BeginPopup("AddScriptSlotPopup"))
        {
            std::vector<XJAssetMeta> scripts;
            if (mState.AssetRegistry)
            {
                for (const auto& [handle, meta] : mState.AssetRegistry->XJGetAllMetas())
                {
                    (void)handle;
                    if (meta.Type == XJAssetType::Script)
                        scripts.push_back(meta);
                }
            }
            std::sort(scripts.begin(), scripts.end(),
                [](const XJAssetMeta& left, const XJAssetMeta& right)
                {
                    return left.Name < right.Name;
                });

            if (scripts.empty())
                ImGui::TextDisabled("No Script assets found");
            for (const auto& script : scripts)
            {
                if (ImGui::Selectable(script.Name.c_str()))
                {
                    requestAddScript(script.Handle);
                    ImGui::CloseCurrentPopup();
                }
            }
            ImGui::EndPopup();
        }

        if (ImGui::BeginDragDropTarget())
        {
            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(XJ_ASSET_PAYLOAD_NAME))
            {
                if (payload->DataSize == sizeof(XJEditorAssetDragPayload))
                {
                    const auto* asset = static_cast<const XJEditorAssetDragPayload*>(payload->Data);
                    if (asset && asset->Type == XJAssetType::Script)
                        requestAddScript(asset->Handle);
                }
            }
            ImGui::EndDragDropTarget();
        }

        ImGui::TreePop();
    }

    void XJInspectorPanel::DrawCharacterController(const XJEditorEntityDetailsView& details)
    {
        if (!DrawComponentFrame("Character Controller", XJEditorComponentType::CharacterController, details))
            return;
        auto settings = details.CharacterController;
        bool changed = ImGui::Checkbox("Enabled", &settings.Enabled);
        changed |= ImGui::DragFloat("Radius (m)", &settings.Radius, 0.01f);
        changed |= ImGui::DragFloat("Capsule Cylinder Half Height (m)", &settings.HalfHeight, 0.01f);
        changed |= ImGui::DragFloat("Max Slope (degrees)", &settings.MaxSlopeAngleDegrees, 0.1f);
        changed |= ImGui::DragFloat("Step Height (m)", &settings.StepHeight, 0.01f);
        changed |= ImGui::DragFloat("Snap To Ground (m)", &settings.SnapToGroundDistance, 0.01f);
        changed |= ImGui::DragFloat("Gravity Factor", &settings.GravityFactor, 0.01f);
        if (changed && settings.IsValid())
        {
            mState.SceneRequests.UpdateCharacter = {details.Id, settings};
            mState.SceneRequests.RequestUpdateCharacter = true;
        }
        ImGui::TreePop();
    }

    void XJInspectorPanel::DrawRigidBodyComponent(const XJEditorEntityDetailsView& details)
    {
        if (!DrawComponentFrame("Rigid Body", XJEditorComponentType::RigidBody, details))
            return;

        int motionType = details.RigidBody.MotionType;
        float mass = details.RigidBody.Mass;
        float linearDamping = details.RigidBody.LinearDamping;
        float angularDamping = details.RigidBody.AngularDamping;
        float gravityFactor = details.RigidBody.GravityFactor;
        bool allowSleep = details.RigidBody.AllowSleep;
        bool continuous = details.RigidBody.ContinuousCollision;
        float friction = details.RigidBody.Friction;
        float restitution = details.RigidBody.Restitution;
        bool lockLX = details.RigidBody.LockLinearX;
        bool lockLY = details.RigidBody.LockLinearY;
        bool lockLZ = details.RigidBody.LockLinearZ;
        bool lockAX = details.RigidBody.LockAngularX;
        bool lockAY = details.RigidBody.LockAngularY;
        bool lockAZ = details.RigidBody.LockAngularZ;
        bool enabled = details.RigidBody.Enabled;

        bool changed = false;

        const char* motionTypeNames[] = { "Static", "Kinematic", "Dynamic" };
        if (ImGui::Combo("Motion Type", &motionType, motionTypeNames, 3))
            changed = true;

        changed |= ImGui::Checkbox("Enabled", &enabled);

        // 只有 Dynamic 才需要质量；Static/Kinematic 下质量无意义。
        ImGui::BeginDisabled(motionType != 2);
        changed |= ImGui::DragFloat("Mass (kg)", &mass, 0.01f, 0.001f, 10000.0f, "%.3f");
        ImGui::EndDisabled();

        changed |= ImGui::DragFloat("Linear Damping", &linearDamping, 0.001f, 0.0f, 10.0f, "%.3f");
        changed |= ImGui::DragFloat("Angular Damping", &angularDamping, 0.001f, 0.0f, 10.0f, "%.3f");
        changed |= ImGui::DragFloat("Gravity Factor", &gravityFactor, 0.01f, -10.0f, 10.0f, "%.3f");

        changed |= ImGui::Checkbox("Allow Sleep", &allowSleep);
        changed |= ImGui::Checkbox("Continuous Collision", &continuous);

        changed |= ImGui::DragFloat("Friction", &friction, 0.01f, 0.0f, 2.0f, "%.3f");
        changed |= ImGui::DragFloat("Restitution", &restitution, 0.01f, 0.0f, 1.0f, "%.3f");

        if (ImGui::TreeNode("Axis Locks"))
        {
            changed |= ImGui::Checkbox("Lock Linear X", &lockLX);
            changed |= ImGui::Checkbox("Lock Linear Y", &lockLY);
            changed |= ImGui::Checkbox("Lock Linear Z", &lockLZ);
            changed |= ImGui::Checkbox("Lock Angular X", &lockAX);
            changed |= ImGui::Checkbox("Lock Angular Y", &lockAY);
            changed |= ImGui::Checkbox("Lock Angular Z", &lockAZ);

            // 六轴全锁会让 Jolt 崩溃（EAllowedDOFs::None 是非法值），
            // 这里提前警告，Play 时物理系统会拒绝创建。
            if (lockLX && lockLY && lockLZ && lockAX && lockAY && lockAZ &&
                motionType != 0)
            {
                ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.2f, 1.0f),
                    "All six axes locked: physics will reject this body. "
                    "Use Static motion type instead.");
            }

            ImGui::TreePop();
        }

        if (changed)
        {
            mState.SceneRequests.RequestUpdateRigidBody = true;
            mState.SceneRequests.UpdateRigidBody.EntityId = details.Id;
            mState.SceneRequests.UpdateRigidBody.MotionType = motionType;
            mState.SceneRequests.UpdateRigidBody.Mass = mass;
            mState.SceneRequests.UpdateRigidBody.LinearDamping = linearDamping;
            mState.SceneRequests.UpdateRigidBody.AngularDamping = angularDamping;
            mState.SceneRequests.UpdateRigidBody.GravityFactor = gravityFactor;
            mState.SceneRequests.UpdateRigidBody.AllowSleep = allowSleep;
            mState.SceneRequests.UpdateRigidBody.ContinuousCollision = continuous;
            mState.SceneRequests.UpdateRigidBody.Friction = friction;
            mState.SceneRequests.UpdateRigidBody.Restitution = restitution;
            mState.SceneRequests.UpdateRigidBody.LockLinearX = lockLX;
            mState.SceneRequests.UpdateRigidBody.LockLinearY = lockLY;
            mState.SceneRequests.UpdateRigidBody.LockLinearZ = lockLZ;
            mState.SceneRequests.UpdateRigidBody.LockAngularX = lockAX;
            mState.SceneRequests.UpdateRigidBody.LockAngularY = lockAY;
            mState.SceneRequests.UpdateRigidBody.LockAngularZ = lockAZ;
            mState.SceneRequests.UpdateRigidBody.Enabled = enabled;
        }

        ImGui::TreePop();
    }

    void XJInspectorPanel::DrawColliderComponent(const XJEditorEntityDetailsView& details)
    {

        if (!DrawComponentFrame("Collider", XJEditorComponentType::Collider, details)) return;
        if (details.HasCharacterController) {
            ImGui::TextDisabled("Inactive: Character Controller owns this entity's collision shape.");
            ImGui::TreePop();
            return;
        }

        XJEditorUpdateColliderRequest request;

        request.EntityId = details.Id;
        for (const auto& v : details.Collider.Shapes)
            request.Shapes.push_back({v.ShapeId, v.Type, v.LocalPosition, v.LocalEuler,
                                      v.Size, v.Radius, v.HalfHeight, v.IsSensor, v.UsesRenderMesh});

        auto& shapes = request.Shapes;
        bool changed = false;
        request.LayerId = details.Collider.LayerId;
        const auto& names = mState.PhysicsLayers.Names;
        if (ImGui::BeginCombo("Collision Layer", request.LayerId < 32 ? names[request.LayerId].c_str() : "Automatic")) {
            for (unsigned i=0; i<=32; ++i) {
                if (ImGui::Selectable(i<32 ? names[i].c_str() : "Automatic", request.LayerId==i)) {
                    request.LayerId=i; changed=true;
                }
            }
            ImGui::EndCombo();
        }
        bool sensor = !shapes.empty() && shapes.front().IsSensor;
        if (!shapes.empty() && ImGui::Checkbox("Sensor (all shapes)", &sensor)) 
        {
            for (auto& s : shapes) s.IsSensor = sensor;
            changed = true;
        }
        if (details.Collider.MixedSensorFlags) ImGui::TextDisabled("Mixed sensor flags");

        size_t remove = shapes.size();
        for (size_t i = 0; i < shapes.size(); ++i) 
        {
            auto& s = shapes[i];
            ImGui::PushID(static_cast<int>(s.ShapeId));
            ImGui::Text("Shape %u", s.ShapeId);
            ImGui::SameLine();
            if (ImGui::SmallButton("Remove")) remove = i;
            if (s.UsesRenderMesh || (s.Type >= 0 && s.Type <= 2))
            {
                const char* types[] = {"Box", "Sphere", "Capsule", "Render Mesh"};
                int choice = s.UsesRenderMesh ? 3 : s.Type;
                if (ImGui::BeginCombo("Type", types[choice])) {
                    for (int n=0;n<4;++n) {
                        ImGui::BeginDisabled(n==3 && !details.Mesh.Valid);
                        if (ImGui::Selectable(types[n],choice==n)) {
                            s.UsesRenderMesh = n==3;
                            s.Type = s.UsesRenderMesh ? 4 : n;
                            changed = true;
                        }
                        ImGui::EndDisabled();
                    }
                    ImGui::EndCombo();
                }
                changed |= ImGui::DragFloat3("Local Position", &s.LocalPosition.x, 0.01f);
                changed |= ImGui::DragFloat3("Local Euler", &s.LocalEuler.x, 0.5f);
                if (s.UsesRenderMesh) ImGui::TextDisabled("%s", details.RigidBody.Valid && details.RigidBody.MotionType==2 ? "Convex hull" : "Triangle mesh");
                else if (s.Type == 0) changed |= ImGui::DragFloat3("Half Extents", &s.Size.x, 0.01f);
                else changed |= ImGui::DragFloat("Radius", &s.Radius, 0.01f);
                if (s.Type == 2) changed |= ImGui::DragFloat("Cylinder Half Height", &s.HalfHeight, 0.01f);
            } 
            else ImGui::TextDisabled("Geometry-backed shape (type %d)", s.Type);
            ImGui::PopID();
        }

        if (remove < shapes.size())
        { 
            shapes.erase(shapes.begin() + remove); changed = true; 
        }

        if (ImGui::Button("Add Shape")) 
        {
            uint32_t maxId = 0;
            for (const auto& s : shapes) maxId = std::max(maxId, s.ShapeId);
            if (maxId < (std::numeric_limits<uint32_t>::max)()) 
            {
                XJEditorColliderShapeRequest s;
                s.ShapeId = maxId + 1;
                s.IsSensor = sensor;
                shapes.push_back(s);
                changed = true;
            }
        }
        if (changed) 
        {
            mState.SceneRequests.UpdateCollider = std::move(request);
            mState.SceneRequests.RequestUpdateCollider = true;
        }
        ImGui::TreePop();
    }

    void XJInspectorPanel::DrawJointComponent(const XJEditorEntityDetailsView& details) 
    {
        const bool readOnly = mState.WorkspaceReadOnly || mState.RuntimeInspection;
        ImGui::BeginDisabled(readOnly); // 连组件菜单的 Delete 都禁用

        if (!DrawComponentFrame("Physics Joint", XJEditorComponentType::PhysicsJoint, details)) 
        {
            ImGui::EndDisabled(); return;
        }

        auto request = *details.Joint;
        auto& s = request.Settings;
        // 64 位 UUID 不要截成 int 做 ID。切换实体或删掉重加都应换 ID。
        std::string componentKey = std::to_string(request.EntityId) + ":" +
                                   std::to_string(static_cast<uint64_t>(request.ComponentId));
        ImGui::PushID(componentKey.c_str());
        bool commit = ImGui::Checkbox("Enabled", &s.Enabled);
        int kind = static_cast<int>(s.Type);
        const char* kinds[] = {"Fixed", "Hinge", "Point", "Distance"};

        if (ImGui::Combo("Type", &kind, kinds, 4)) 
        {
            s.Type = static_cast<XJPhysicsJointType>(kind); commit = true;
        }

        std::string preview = s.OtherEntity == 0 ? "Not connected" :
            "Missing: " + std::to_string(static_cast<uint64_t>(s.OtherEntity));
        const auto visit = [&](auto&& self, const XJEditorEntityView& e, bool draw) -> void 
        {
            if (e.Id != request.EntityId) {
                std::string name = e.Name + " [" + std::to_string(e.Id) + "]";
                if (!draw && e.Id == s.OtherEntity) preview = name;
                if (draw && ImGui::Selectable(name.c_str(), e.Id == s.OtherEntity) && e.Id != s.OtherEntity) 
                {
                    s.OtherEntity = XJUUID{e.Id}; commit = true;
                }
            }
            for (const auto& child : e.Children) self(self, child, draw);
        };

        for (const auto& root : mState.SceneView.RootEntities) 
        {
            visit(visit, root, false);
        }   

        if (ImGui::BeginCombo("Other entity (B)", preview.c_str())) 
        {
            if (ImGui::Selectable("Not connected", s.OtherEntity == 0) && s.OtherEntity != 0) 
            {
                s.OtherEntity = XJUUID{0}; commit = true;
            }

            for (const auto& root : mState.SceneView.RootEntities) 
            {
                visit(visit, root, true);
            }
            ImGui::EndCombo();
        }

        const auto scalar = [&](const char* label, float& value, float speed) 
        {
            const auto id = ImGui::GetID(label);
            const int frame = ImGui::GetFrameCount();
            float draft = mJointDragId == id && mJointDragFrame == frame - 1 ? mJointDragValue : value;
            ImGui::DragFloat(label, &draft, speed, 0.f, 0.f, "%.3f");

            if (ImGui::IsItemActive()) 
            {
                mJointDragId = id; mJointDragFrame = frame; mJointDragValue = draft;
            }
            if (ImGui::IsItemDeactivatedAfterEdit() && draft != value) 
            {
                value = draft; return true;
            }
            return false;
        };
        
        const auto vec3 = [&](const char* label, glm::vec3& v) 
        {
            ImGui::PushID(label);
            ImGui::TextUnformatted(label);
            commit |= scalar("X", v.x, .01f);
            commit |= scalar("Y", v.y, .01f);
            commit |= scalar("Z", v.z, .01f);
            ImGui::PopID();
        };

        vec3("Local anchor A", s.LocalAnchorA);
        vec3("Local anchor B", s.LocalAnchorB);
        if (s.Type == XJPhysicsJointType::Hinge) 
        {
            vec3("Hinge axis (A)", s.LocalAxisA);
            vec3("Reference direction (A)", s.LocalNormalA);
            float minDeg = glm::degrees(s.LimitMinRadians), maxDeg = glm::degrees(s.LimitMaxRadians);
            if (scalar("Min angle (deg)", minDeg, .25f)) { s.LimitMinRadians = glm::radians(minDeg); commit = true; }
            if (scalar("Max angle (deg)", maxDeg, .25f)) { s.LimitMaxRadians = glm::radians(maxDeg); commit = true; }
        }
        else if (s.Type == XJPhysicsJointType::Distance) 
        {
            commit |= scalar("Min distance (-1 = auto)", s.MinDistance, .01f);
            commit |= scalar("Max distance (-1 = auto)", s.MaxDistance, .01f);
        }
        if (commit && !readOnly) 
            mState.SceneRequests.UpdateJoint = request;
            
        ImGui::PopID();
        ImGui::TreePop(); // 对应 DrawComponentFrame 中打开的 TreeNodeEx
        ImGui::EndDisabled();
    }

}
