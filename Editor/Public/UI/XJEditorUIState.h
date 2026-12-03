#ifndef XJ_EDITOR_UI_STATE_H
#define XJ_EDITOR_UI_STATE_H
#include "Physics/XJPhysicsDiagnostics.h"
#include "Physics/XJPhysicsLayers.h"
#include <optional>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include "UI/XJEditorAssetRequests.h"
#include "UI/XJEditorSceneViewModel.h"
#include "UI/XJEditorSelection.h"
#include "UI/XJEditorComponentTypes.h"
#include "UI/XJEditorViewportDisplayViewModel.h"
#include "UI/XJEditorViewportRequests.h"
#include "UI/XJEditorTransformToolsViewModel.h"
#include "UI/XJEditorTransformToolRequests.h"
#include "UI/XJEditorTransformGizmoViewModel.h"

#include "Tools/XJTransformGizmoInteractionTypes.h"

#include <filesystem>
#include <vector>
#include <string>


namespace XJ
{
    class XJAssetRegistry;

    struct XJEditorComponentClipboard//用作copy后粘贴数据  复制板
    {
        bool Valid = false;
        XJEditorComponentType ComponentType = XJEditorComponentType::None;  

        glm::vec3 Position{0.0f};
        glm::vec3 Rotation{0.0f};
        glm::vec3 Scale{1.0f};  

        float Fov = 60.0f;
        float NearPlane = 0.1f;
        float FarPlane = 100.0f;

        int LightType = 0;
        bool LightEnabled = true;
        glm::vec3 LightColor{1.0f};
        float LightIntensity = 1.0f;
        float LightRange = 10.0f;
        float LightInnerAngleDegrees = 20.0f;
        float LightOuterAngleDegrees = 30.0f;
    };

    enum class XJRuntimeScriptOperation
    {
        AddComponent,
        RemoveComponent,
        AddSlot,
        RemoveSlot,
        SetEnabled,
        ReplaceScript
    };

    struct XJRuntimeScriptCommand//运行脚本命令
    {
        XJRuntimeScriptOperation Operation = XJRuntimeScriptOperation::AddComponent;
        XJEditorEntityId EntityId = XJ_INVALID_EDITOR_ENTITY_ID;
        uint64_t SlotId = 0;
        XJAssetHandle ScriptAsset = 0;
        bool Enabled = true;
    };

    struct XJEditorTransformEditFeedback//变换编辑反馈
    {
        XJEditorEntityId EntityId = XJ_INVALID_EDITOR_ENTITY_ID;
        XJEditorTransformSpace Space = XJEditorTransformSpace::Local;

        std::string Error;
    };

    struct XJEditorUIState//编辑器 UI 全局状态
    {
        XJAssetRegistry* AssetRegistry = nullptr;// // 指向资产注册表的指针

        XJEditorSelectionState Selection;// 当前选择状态
        XJPhysicsLayers PhysicsLayers;
        struct LayerEdit { unsigned A, B; bool Enabled; };
        std::optional<LayerEdit> PhysicsLayerRequest;
        bool ShowPhysicsWire = false;
        bool ShowSceneWire = false;
        std::optional<bool> SceneWireRequest;
        XJPhysicsDebugFrame SceneWire;
        std::optional<bool> PhysicsWireRequest;
        XJPhysicsStatistics PhysicsStats;
        XJPhysicsDebugFrame PhysicsWire;
        uint64_t PhysicsPreviewRevision = 0;
        XJEditorSceneRequestState SceneRequests;// 待处理的场景操作请求
        XJEditorAssetRequestState AssetRequests;// 待处理的资产操作请求

        bool RequestSelectAssetInContentBrowser = false;
        XJAssetHandle RequestedContentBrowserAsset = 0;
        bool RequestOpenScriptEditor = false;
        XJAssetHandle RequestedScriptEditorAsset = 0;
        uint64_t AssetDetailEpoch = 0;    // 资产详情快照的失效版本号，资产变更时自增

        XJEditorSceneViewModel SceneView;
        XJEditorEntityDetailsView SelectedEntityDetails;
        //移动编辑器
        XJEditorTransformToolsViewModel TransformTools;
        std::vector<XJEditorTransformToolRequest> TransformToolRequests;
        XJEditorTransformEditFeedback TransformEditFeedback;// 变换编辑反馈
        XJEditorTransformGizmoViewModel TransformGizmo;// 变换控件视图模型
        //移动UI控制器
        uint64_t GizmoEpoch = 1;
        XJGizmoRenderedFrame GizmoRendered;
        XJGizmoPointerInput GizmoPointer;
        XJGizmoInteractionViewModel GizmoInteraction;

        // ---------- 面板可见性控制 ----------
        bool ShowContentBrowser = true;
        bool ShowHierarchy = true;
        bool ShowInspector = true;
        bool ShowDebugConsole = true;
        bool WorkspaceReadOnly = false;//Play/Pause 第一版只允许查看 EditorScene
        // ---------- 外部文件拖放支持 ----------
        std::vector<std::filesystem::path> PendingExternalDroppedFiles; // 待处理的外部拖入文件路径列表
        glm::vec2 PendingExternalDropMousePos{0.0f};// 拖放发生时鼠标在编辑器窗口内的坐标
        bool HasPendingExternalDrop = false; // 是否存在待处理的外部拖放事件

        XJEditorComponentClipboard ComponentClipboard;

        bool RuntimeInspection = false; // 是否处于运行时检查模式
        std::vector<XJRuntimeInspectorEdit> RuntimeInspectorEdits;
        std::vector<XJRuntimeScriptCommand> RuntimeScriptRequests; // 待处理的运行时脚本命令列表

        std::array<XJEditorViewportDisplayViewModel, XJ_EDITOR_VIEWPORT_COUNT> ViewportDisplays;
        std::vector<XJEditorViewportRequest> ViewportRequests; // 待处理的视口请求列表
    };


}

#endif
