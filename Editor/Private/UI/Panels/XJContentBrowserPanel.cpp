#include "UI/Panels/XJContentBrowserPanel.h"
#include "UI/XJEditorAssetDragPayload.h"

#include "UI/XJEditorUILayer.h"
#include "Asset/XJAssetRegistry.h"
#include "Asset/XJAsset.h"
#include "Asset/Importer/XJScriptAssetCompiler.h"
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>
#include <string>
#include <spdlog/spdlog.h>


#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

namespace XJ
{

    static void OpenFolderInExplorer(const std::filesystem::path& folderPath)
    {
        #ifdef _WIN32
            std::error_code ec;
            const std::filesystem::path absPath = std::filesystem::absolute(folderPath, ec);
            if (ec)
            {
                spdlog::error("Failed to resolve folder path '{}': {}", folderPath.string(), ec.message());
                return;
            }

            const HINSTANCE result = ShellExecuteW(
                nullptr,
                L"open",
                absPath.wstring().c_str(),
                nullptr,
                nullptr,
                SW_SHOWNORMAL
            );

            if (reinterpret_cast<intptr_t>(result) <= 32)
                spdlog::error("Failed to open folder in Explorer: {}", absPath.string());
        #endif
    }

    XJContentBrowserPanel::XJContentBrowserPanel(XJEditorUIState& state, XJEditorPanelConfig_ContentBrowser* config)
        : mState(state),mConfig(config)
    {
    }

    XJContentBrowserPanel::~XJContentBrowserPanel()
    {
    }

    void XJContentBrowserPanel::DrawUI()
    {
        if (mState.RequestOpenScriptEditor)
        {
            const XJAssetHandle handle = mState.RequestedScriptEditorAsset;
            mState.RequestOpenScriptEditor = false;
            mState.RequestedScriptEditorAsset = 0;
            if (mState.AssetRegistry)
            {
                const auto meta = mState.AssetRegistry->GetMeta(handle);
                if (meta && meta->Type == XJAssetType::Script)
                    OpenScriptEditor(*meta);
            }
        }

        DrawScriptEditor();

        if (!mState.ShowContentBrowser)
        {
            return;
            /* code */
        }
        const char* title = mConfig ? mConfig->title.c_str() : "Content Browser";

        if(mState.AssetDetailEpoch != mLastSeenAssetEpoch)
        {
            mLastSeenAssetEpoch = mState.AssetDetailEpoch;
            mCachedMetasEpoch = UINT64_MAX; // 强制重建资产快照
            InvalidateFolderCache();
        }

        ImGui::Begin(title);

        ImVec2 windowMin = ImGui::GetWindowPos();
        ImVec2 windowSize = ImGui::GetWindowSize();
        ImVec2 windowMax = ImVec2(windowMin.x + windowSize.x, windowMin.y + windowSize.y);

        if(ImGui::BeginTable("ContentBrowserLayout", 2,  ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV))
        {
            ImGui::TableSetupColumn("FolderTree", ImGuiTableColumnFlags_WidthFixed, 250.0f);
            ImGui::TableSetupColumn("ContentArea", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableNextRow();//下一行

            // Left Column: Folder Tree
            ImGui::TableSetColumnIndex(0);
            DrawFolderTree();

            // Right Column: Asset Table
            ImGui::TableSetColumnIndex(1);
            DrawCurrentFolderContent();

            ImGui::EndTable();
        }
        //DrawToolbar();
        //DrawAssetTable();
        DrawCreateFolderPopup();
        HandleExternalFileDrop(windowMin, windowMax);

        if (!mState.AssetRequests.FolderOperationError.empty())
            ImGui::OpenPopup("Folder Operation Error");

        if (ImGui::BeginPopupModal("Folder Operation Error", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextWrapped("%s", mState.AssetRequests.FolderOperationError.c_str());
            if (ImGui::Button("OK"))
            {
                mState.AssetRequests.FolderOperationError.clear();
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }

        ImGui::End();
        
    }

    void XJContentBrowserPanel::DrawToolbar()
    {
        if (!mConfig)
            return;

        char filterBuffer[256] = {};
        std::strncpy(filterBuffer, mConfig->filter.c_str(), sizeof(filterBuffer) - 1);

        ImGui::PushItemWidth(200);
        if (ImGui::InputTextWithHint("##AssetFilter", "Search assets...", filterBuffer, sizeof(filterBuffer)))
            mConfig->filter = filterBuffer;
        ImGui::PopItemWidth();

        ImGui::SameLine();
        if (ImGui::Button("Clear"))
            mConfig->filter.clear();
        
        ImGui::SameLine();
        if (ImGui::Button("Refresh")&& mState.AssetRegistry)
        {
            mState.AssetRequests.RequestRefreshRegistry = true;
        }
        
        ImGui::SameLine();
        ImGui::Checkbox("Show Type", &mConfig->showAssetType);

        ImGui::SameLine();
        ImGui::Checkbox("Show Handle", &mConfig->showHandle);

        ImGui::Separator();
    }

    void XJContentBrowserPanel::DrawAssetTable()
    {
        XJAssetRegistry* registry = mState.AssetRegistry;
        if (!registry)        
        {
            ImGui::Text("No Asset Registry");
            return;
        }

        // const auto& metas = registry->XJGetAllMetas();
        //const auto metas = registry->XJGetAllMetas();
        const auto& metas = GetCachedMetas();
        if (metas.empty())
        {
            ImGui::TextDisabled("No assets registered");
            return;
        }
        const std::string filter = mConfig ? mConfig->filter : "";
        std::filesystem::path currentPath = mConfig ? std::filesystem::path(mConfig->currentPath) : std::filesystem::path();

        ImGuiTableFlags tableFlags = ImGuiTableFlags_BordersV//显示垂直边框
                                   | ImGuiTableFlags_BordersOuterH//显示水平外边框
                                   | ImGuiTableFlags_Resizable//允许调整列宽
                                   | ImGuiTableFlags_RowBg//交替行背景色
                                   | ImGuiTableFlags_ScrollY;//启用垂直滚动
                                   
        bool pendingDeleteAsset = false;
        XJAssetHandle pendingDeleteHandle = 0;
        if(ImGui::BeginTable("AssetTable", 4, tableFlags))
        {
           
            ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);//名称列占满剩余空间
            ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 80.0f);//类型列固定宽度
            ImGui::TableSetupColumn("Handle", ImGuiTableColumnFlags_WidthFixed, 180.0f);//句柄列固定宽度
            ImGui::TableSetupColumn("Source Path", ImGuiTableColumnFlags_WidthStretch);//源路径列占满剩余空间
            ImGui::TableHeadersRow();//显示表头

            for (const auto& [handle, meta] : metas)
            {
                std::filesystem::path sourcePath = meta.SourcePath;
                if (!currentPath.empty()  && sourcePath.parent_path() != currentPath)
                    continue;//如果当前路径不为空且资产的源路径的父路径不等于当前路径，则跳过该资产的显示，这样可以实现只显示当前文件夹下的资产

                if (!filter.empty())
                {
                    bool nameMatch = meta.Name.find(filter) != std::string::npos;
                    bool pathMatch = meta.SourcePath.string().find(filter) != std::string::npos;
                
                    if (!nameMatch && !pathMatch)
                        continue;
                }

                ImGui::TableNextRow();
                ImGui::TableNextColumn();   
                // apply filter 这里我们简单地根据资产名称进行过滤，如果用户在搜索框中输入了文本，但资产名称不包含该文本，则跳过该资产的显示
                
                //if (mState.Selection.SelectedAsset == pendingDeleteHandle)
                //{
                //    mState.Selection.SelectedAsset = 0;
                //}
                bool isSelected = (mState.Selection.SelectedAsset == handle);
                bool isRenaming = (mRenamingAsset == handle);

                if (isRenaming)
                {
                    const std::string renameId = std::to_string(handle);
                    ImGui::PushID(renameId.c_str());//保留完整 64 位 handle，避免截断后 ID 冲突

                    if (mFocusRenameAssetInput)
                    {
                        ImGui::SetKeyboardFocusHere();
                        mFocusRenameAssetInput = false;
                    }

                    ImGui::SetNextItemWidth(-1.0f);
                    bool submitted = ImGui::InputText("##RenameAsset", mRenameAssetBuffer, sizeof(mRenameAssetBuffer), ImGuiInputTextFlags_EnterReturnsTrue);

                    if (ImGui::IsKeyPressed(ImGuiKey_Escape))
                    {
                        mRenamingAsset = 0;
                    }
                    else if (submitted || ImGui::IsItemDeactivatedAfterEdit())
                    {
                        SubmitRenameAsset(handle);
                    }

                    ImGui::PopID();
                }
               else if (ImGui::Selectable(meta.Name.c_str(), isSelected, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick))
                {
                    HandleSelection(handle);

                    if(ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && meta.Type == XJAssetType::Scene)//双击场景Json文件
                    {
                        mState.SceneRequests.RequestOpenScene = true;
                        mState.SceneRequests.RequestedScenePath = meta.SourcePath;
                        mState.SceneRequests.RequestedSceneHandle = handle;
                    }
                    else if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) &&
                             meta.Type == XJAssetType::Script)
                    {
                        OpenScriptEditor(meta);
                    }
                }
                if (!isRenaming &&
                    (meta.Type == XJAssetType::Mesh || meta.Type == XJAssetType::Model ||
                     meta.Type == XJAssetType::Scene || meta.Type == XJAssetType::Script) &&
                    ImGui::BeginDragDropSource())
                {
                    XJEditorAssetDragPayload payload{};
                    payload.Handle = handle;
                    payload.Type = meta.Type;
                
                    ImGui::SetDragDropPayload(XJ_ASSET_PAYLOAD_NAME, &payload, sizeof(payload));
                    ImGui::Text("%s %s", AssetTypeToString(meta.Type), meta.Name.c_str());
                    ImGui::EndDragDropSource();
                }
                
                 // right-click context menu 右键点击打开上下文菜单，提供选项如 "Select in Inspector" 或 "Delete Asset"
                if (!isRenaming && ImGui::BeginPopupContextItem())
                {
                    if (ImGui::BeginMenu("Create"))
                    {
                        std::filesystem::path targetDirectory = currentPath.empty() ? meta.SourcePath.parent_path() : currentPath;
                     
                        if (ImGui::MenuItem("Material"))
                            RequestCreateAsset(XJEditorCreateAssetType::Material, targetDirectory);
                     
                        if (ImGui::MenuItem("Scene"))
                            RequestCreateAsset(XJEditorCreateAssetType::Scene, targetDirectory);

                        if (ImGui::MenuItem("Prefab from Selection", nullptr, false,
                            !mState.WorkspaceReadOnly && mState.Selection.SelectedEntity != XJ_INVALID_EDITOR_ENTITY_ID))
                            RequestCreateAsset(XJEditorCreateAssetType::Prefab, targetDirectory);

                        if (ImGui::MenuItem("Script"))
                            RequestCreateAsset(XJEditorCreateAssetType::Script, targetDirectory);
                    
                        ImGui::EndMenu();
                    }

                    ImGui::Separator();

                    if (ImGui::MenuItem("Find References In Scene"))
                    {
                        mState.SceneRequests.RequestFindEntitiesUsingAsset = handle;
                        mState.Selection.SelectedAsset = handle;
                        mState.Selection.SelectedEntity = XJ_INVALID_EDITOR_ENTITY_ID;
                        mState.Selection.HighlightedEntities.clear();
                    }
                
                    ImGui::Separator();
                
                    if (ImGui::MenuItem("Copy Asset Path"))
                    {
                        ImGui::SetClipboardText(meta.SourcePath.string().c_str());
                    }

                    if (ImGui::MenuItem("Rename"))
                    {
                        BeginRenameAsset(handle, meta.Name);
                    }

                    ImGui::Separator();
                    
                    if (ImGui::MenuItem("Delete Asset"))
                    {
                        pendingDeleteAsset = true;
                        pendingDeleteHandle = handle;
                    }
                
                    ImGui::EndPopup();
                }


                ImGui::TableNextColumn();
                ImGui::TextUnformatted(AssetTypeToString(meta.Type));//显示资产类型，使用 AssetTypeToString 函数将枚举转换为字符串

                ImGui::TableNextColumn();
                ImGui::Text("0x%016llX", static_cast<uint64_t>(handle));//显示资产句柄，格式化为 16 位十六进制数

                ImGui::TableNextColumn();
                ImGui::TextUnformatted(meta.SourcePath.string().c_str());//显示资产的源文件路径
            }

            ImGui::EndTable();
        }
        
        if(pendingDeleteAsset)
        {
            mState.AssetRequests.RequestDeleteAsset = true;
            mState.AssetRequests.DeleteAsset.Handle = pendingDeleteHandle;
        }

    }

    void XJContentBrowserPanel::OpenScriptEditor(const XJAssetMeta& meta)
    {
        std::ifstream input(meta.SourcePath, std::ios::binary);
        if (!input.is_open())
        {
            mScriptEditorDiagnostics = {"Failed to open script file."};
            mScriptEditorOpen = true;
            return;
        }

        mScriptEditorSource.assign(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>());
        if (mScriptEditorSource.size() >= 3 &&
            static_cast<unsigned char>(mScriptEditorSource[0]) == 0xEF &&
            static_cast<unsigned char>(mScriptEditorSource[1]) == 0xBB &&
            static_cast<unsigned char>(mScriptEditorSource[2]) == 0xBF)
        {
            mScriptEditorSource.erase(0, 3);
        }

        mScriptEditorHandle = meta.Handle;
        mScriptEditorPath = meta.SourcePath;
        mScriptEditorName = meta.Name;
        mScriptEditorDirty = false;
        mScriptEditorOpen = true;
        mScriptEditorDiagnostics.clear();

        const auto compiled = XJScriptAssetCompiler::CompileSource(
            mScriptEditorSource, mScriptEditorPath);
        if (compiled)
        {
            for (const auto& diagnostic : compiled->Diagnostics)
            {
                mScriptEditorDiagnostics.push_back(
                    std::to_string(diagnostic.Line) + ":" +
                    std::to_string(diagnostic.Column) + " " + diagnostic.Message);
            }
        }
    }

    void XJContentBrowserPanel::DrawScriptEditor()
    {
        if (!mScriptEditorOpen)
            return;

        auto& requests = mState.AssetRequests;
        if (mObservedScriptSaveRevision != requests.ScriptSaveRevision)
        {
            mObservedScriptSaveRevision = requests.ScriptSaveRevision;
            if (requests.LastSavedScriptHandle == mScriptEditorHandle)
            {
                mScriptEditorDiagnostics = requests.ScriptSaveDiagnostics;
                if (requests.LastScriptSaveSucceeded)
                    mScriptEditorDirty = false;
            }
        }

        const std::string title = "Script Editor - " + mScriptEditorName + "###XJScriptEditor";
        if (!ImGui::Begin(title.c_str(), &mScriptEditorOpen,
                          ImGuiWindowFlags_MenuBar | ImGuiWindowFlags_NoCollapse))
        {
            ImGui::End();
            return;
        }

        if (ImGui::BeginMenuBar())
        {
            if (ImGui::MenuItem("Save", "Ctrl+S", false, mScriptEditorHandle != 0))
            {
                mState.AssetRequests.RequestSaveScriptSource = true;
                mState.AssetRequests.SaveScriptSource.Handle = mScriptEditorHandle;
                mState.AssetRequests.SaveScriptSource.Source = mScriptEditorSource;
            }
            if (ImGui::MenuItem("Reload", nullptr, false, mScriptEditorHandle != 0) &&
                mState.AssetRegistry)
            {
                const auto meta = mState.AssetRegistry->GetMeta(mScriptEditorHandle);
                if (meta)
                    OpenScriptEditor(*meta);
            }
            ImGui::EndMenuBar();
        }

        ImGui::TextUnformatted(mScriptEditorPath.generic_string().c_str());
        if (mScriptEditorDirty)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("(modified)");
        }

        const float diagnosticsHeight = mScriptEditorDiagnostics.empty() ? 0.0f : 110.0f;
        ImVec2 editorSize = ImGui::GetContentRegionAvail();
        editorSize.y = std::max(80.0f, editorSize.y - diagnosticsHeight);
        if (ImGui::InputTextMultiline(
                "##ScriptSource",
                &mScriptEditorSource,
                editorSize,
                ImGuiInputTextFlags_AllowTabInput))
        {
            mScriptEditorDirty = true;
        }

        if (!mScriptEditorDiagnostics.empty())
        {
            ImGui::SeparatorText("Diagnostics");
            for (const auto& message : mScriptEditorDiagnostics)
                ImGui::TextWrapped("%s", message.c_str());
        }
        if (!mState.AssetRequests.ScriptOperationError.empty())
            ImGui::TextWrapped("Save error: %s", mState.AssetRequests.ScriptOperationError.c_str());

        ImGui::End();
    }

    const char* XJContentBrowserPanel::AssetTypeToString(XJAssetType type)
    {
        switch (type)
        {
            case XJAssetType::None:     return "None";
            case XJAssetType::Mesh:     return "Mesh";
            case XJAssetType::Model:    return "Model";
            case XJAssetType::Texture:  return "Texture";
            case XJAssetType::Material: return "Material";
            case XJAssetType::Scene:    return "Scene";
            case XJAssetType::Shader: return "Shader";
            case XJAssetType::Script: return "Script";
            default:                    return "Unknown";
        }
    }
    void XJContentBrowserPanel::HandleSelection(XJAssetHandle handle)
    {
        mState.Selection.SelectedAsset = handle;
        mState.Selection.SelectedEntity = XJ_INVALID_EDITOR_ENTITY_ID;//切换到资源选择时，清除实体选择
        mState.Selection.HighlightedEntities.clear();
    }

    void XJContentBrowserPanel::BeginRenameAsset(XJAssetHandle handle, const std::string& currentName)
    {
        if (handle == 0)
            return;

        mRenamingAsset = handle;
        std::memset(mRenameAssetBuffer, 0, sizeof(mRenameAssetBuffer));

        const std::string name = currentName.empty() ? "UnnamedAsset" : currentName;
        std::strncpy(mRenameAssetBuffer, name.c_str(), sizeof(mRenameAssetBuffer) - 1);

        mFocusRenameAssetInput = true;
    }

    void XJContentBrowserPanel::SubmitRenameAsset(XJAssetHandle handle)
    {
        if (handle == 0 || mRenamingAsset != handle || !mState.AssetRegistry)
            return;

        mState.AssetRequests.RequestRenameAsset = true;
        mState.AssetRequests.RenameAsset.Handle = handle;
        mState.AssetRequests.RenameAsset.Name = mRenameAssetBuffer;

        mRenamingAsset = 0;
    }
    void XJContentBrowserPanel::DrawFolderTree()//左侧 Resource 文件夹树
    {
        if(!mConfig)
            return;

        std::filesystem::path rootPath = mConfig->rootPath;
        if(!std::filesystem::exists(rootPath))
        {
            ImGui::TextDisabled("Root path not found: %s", rootPath.string().c_str());
            return;
        }

        DrawFolderNode(rootPath);

        if (mPendingDeleteFolder)//删除文件夹的操作不能立即执行，因为可能正在遍历该文件夹的目录结构，这会导致迭代器失效和崩溃。因此我们设置一个标记，在当前帧结束后再执行删除操作，确保安全地修改文件系统
        {
            TryDeleteFolder(mPendingDeleteFolderPath);
            mPendingDeleteFolder = false;
            mPendingDeleteFolderPath.clear();
        }
    }

    void XJContentBrowserPanel::DrawFolderNode(const std::filesystem::path& folderPath)
    {
        // 缓存优先：仅在缺失时遍历磁盘一次，避免每帧重复 directory_iterator。
        const std::string key = folderPath.lexically_normal().generic_string();

        auto cacheIt = mFolderChildrenCache.find(key);
        if (cacheIt == mFolderChildrenCache.end())
        {
            std::vector<std::filesystem::path> children;

            std::error_code ec;
            for (const auto& entry : std::filesystem::directory_iterator(folderPath, ec))
            {
                if (entry.is_directory())
                    children.push_back(entry.path());
            }

            if (ec)
                return;

            cacheIt = mFolderChildrenCache.emplace(key, std::move(children)).first;
        }

        const std::vector<std::filesystem::path>& children = cacheIt->second;
        const bool hasChildren = !children.empty();

        std::string folderName = folderPath.filename().string();
        if(folderName.empty())
            folderName = folderPath.string();//根目录显示完整路径

        // bool selected = mConfig && std::filesystem::equivalent(folderPath, std::filesystem::path(mConfig->currentPath));
        bool selected = mConfig && folderPath.generic_string() == std::filesystem::path(mConfig->currentPath).generic_string();

       // ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanFullWidth;//默认展开/收起行为，节点占满整行
        ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanFullWidth;//默认展开/收起行为，节点占满整行
        if(!hasChildren)
            flags |= ImGuiTreeNodeFlags_Leaf;//如果没有子文件夹，标记为叶节点
        if(selected)
            flags |= ImGuiTreeNodeFlags_Selected;//如果当前文件夹被选中，标记为选中状态
        
        bool opened = ImGui::TreeNodeEx(folderName.c_str(), flags);
        if(ImGui::IsItemClicked())
        {
            SetCurrentPath(folderPath);
        }

        if(ImGui::BeginPopupContextItem())
        {
            if(ImGui::MenuItem("Create Folder"))
            {
                OpenCreateFolderPopup(folderPath);//打开创建文件夹的弹窗，传入当前文件夹路径作为父路径
            }

            ImGui::Separator();
            if (ImGui::BeginMenu("Create Asset"))
            {
                if (ImGui::MenuItem("Material"))
                    RequestCreateAsset(XJEditorCreateAssetType::Material, folderPath);
             
                if (ImGui::MenuItem("Scene"))
                    RequestCreateAsset(XJEditorCreateAssetType::Scene, folderPath);

                if (ImGui::MenuItem("Prefab from Selection", nullptr, false,
                    !mState.WorkspaceReadOnly && mState.Selection.SelectedEntity != XJ_INVALID_EDITOR_ENTITY_ID))
                    RequestCreateAsset(XJEditorCreateAssetType::Prefab, folderPath);

                if (ImGui::MenuItem("Script"))
                    RequestCreateAsset(XJEditorCreateAssetType::Script, folderPath);
            
                ImGui::EndMenu();
            }

            ImGui::Separator();
            //if(folderPath != std::filesystem::path(mConfig->rootPath) && std::filesystem::is_empty(folderPath))//根目录不能删除，非空文件夹不能删除
            if(folderPath != std::filesystem::path(mConfig->rootPath))//根目录不能删除，非空文件夹不能删除
            {
                if(ImGui::MenuItem("Delete Folder"))
                {
                    //TryDeleteFolder(folderPath);   
                    mPendingDeleteFolder = true;
                    mPendingDeleteFolderPath = folderPath;
                }
            }
            ImGui::Separator();

            if(ImGui::MenuItem("Open Folder"))
            {
                OpenFolderInExplorer(folderPath);
            }
            

            ImGui::EndPopup();
        }

        if (opened)
        {
            for (const auto& child : children)
                DrawFolderNode(child);

            ImGui::TreePop();
        }
    }

    void XJContentBrowserPanel::DrawCurrentFolderContent()
    {
        if(!mConfig)
            return;

        if (!mConfig->currentPath.empty())
        {
            std::error_code ec;
            if (!std::filesystem::exists(mConfig->currentPath, ec))
            {
                // 当前目录被删除后返回资源根目录，避免继续遍历不存在的路径。
                mConfig->currentPath = std::filesystem::path(mConfig->rootPath)
                    .lexically_normal()
                    .generic_string();
            }
        }

        //打开对应的文件夹
        if (mState.RequestSelectAssetInContentBrowser && mState.AssetRegistry && mConfig)
        {
            mState.RequestSelectAssetInContentBrowser = false;
        
            XJAssetHandle handle = mState.RequestedContentBrowserAsset;
            mState.RequestedContentBrowserAsset = 0;
        
            auto metaOpt = mState.AssetRegistry->GetMeta(handle);
            if (metaOpt)
            {
                const auto& meta = metaOpt.value();
            
                mConfig->currentPath = meta.SourcePath.parent_path().generic_string();
                mConfig->filter.clear();
            
                mState.Selection.SelectedAsset = handle;
                mState.Selection.SelectedEntity = XJ_INVALID_EDITOR_ENTITY_ID;
                mState.Selection.HighlightedEntities.clear();
            }
        }
    
        ImGui::Text("Path: %s", mConfig->currentPath.c_str());
        ImGui::Separator();//分割线
        DrawToolbar();
        DrawAssetTable();

    }

    void XJContentBrowserPanel::SetCurrentPath(const std::filesystem::path& path)
    {
        if (mConfig)
            mConfig->currentPath = path.generic_string();
    }

    void XJContentBrowserPanel::OpenCreateFolderPopup(const std::filesystem::path& parent)
    {
        mPendingCreateFolderParent = parent;
        std::memset(mNewFolderNameBuffer, 0 , sizeof(mNewFolderNameBuffer));//默认新文件夹名称为 "NewFolder"，并确保缓冲区以 null 结尾
        std::strncpy(mNewFolderNameBuffer, "NewFolder", sizeof(mNewFolderNameBuffer) - 1);//将默认文件夹名称复制到输入缓冲区，确保不会溢出
        //ImGui::OpenPopup("Create New Folder");//打开 ImGui 弹窗，标题为 "Create New Folder"
        mRequestOpenCreateFolderPopup = true;
    }

    void XJContentBrowserPanel::DrawCreateFolderPopup()
    {
        if(mRequestOpenCreateFolderPopup)
        {
            ImGui::OpenPopup("Create New Folder");//打开 ImGui 弹窗，标题为 "Create New Folder"
            mRequestOpenCreateFolderPopup = false;
        }
        if(ImGui::BeginPopupModal("Create New Folder", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::InputText("Folder Name", mNewFolderNameBuffer, sizeof(mNewFolderNameBuffer));

            if(ImGui::Button("Create"))
            {
                TryCreateFolder(mPendingCreateFolderParent, mNewFolderNameBuffer);
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if(ImGui::Button("Cancel"))
            {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
    }

    void XJContentBrowserPanel::TryCreateFolder(const std::filesystem::path& parent, const std::string& name)
    {
        if(name.empty())
            return;

        std::filesystem::path newFolderPath = parent / name;
        if(std::filesystem::exists(newFolderPath))
            return;
        
        std::error_code ec;
        std::filesystem::create_directory(newFolderPath, ec);

        if (!ec)
        {
            SetCurrentPath(newFolderPath);
            InvalidateFolderCache();// 文件夹创建不经过 AssetDetailEpoch，手动失效子树缓存
        }
       
    }

    void XJContentBrowserPanel::TryDeleteFolder(const std::filesystem::path& path)
    {
        if(!mConfig || !mState.AssetRegistry)
            return;

        const std::filesystem::path rootPath = std::filesystem::path(mConfig->rootPath).lexically_normal();
        const std::filesystem::path folderPath = path.lexically_normal();

        if(folderPath == rootPath)
        {
            mState.AssetRequests.FolderOperationError = "The asset root folder cannot be deleted.";
            return;
        }

        // UI 只发请求；Controller 会在目录树遍历结束后执行事务式删除和 registry 保存。
        mState.AssetRequests.RequestDeleteFolder = true;
        mState.AssetRequests.DeleteFolder.FolderPath = folderPath;
    }
    void XJContentBrowserPanel::HandleExternalFileDrop(const ImVec2& windowMin, const ImVec2& windowMax)
    {
        if (!mState.HasPendingExternalDrop)
            return;

        const glm::vec2 dropPos = mState.PendingExternalDropMousePos;

        const bool insideContentBrowser =
            dropPos.x >= windowMin.x &&
            dropPos.x <= windowMax.x &&
            dropPos.y >= windowMin.y &&
            dropPos.y <= windowMax.y;

        if (!insideContentBrowser)
        {
            // Leave this event available to other drop targets. The global
            // frame-end cleanup discards it if no target consumes it.
            return;
        }

        // Consume the event exactly once and transfer ownership to the import request.
        auto droppedFiles = std::move(mState.PendingExternalDroppedFiles);
        mState.PendingExternalDroppedFiles.clear();
        mState.PendingExternalDropMousePos = glm::vec2(0.0f);
        mState.HasPendingExternalDrop = false;

        if (droppedFiles.empty())
            return;

        mState.AssetRequests.RequestImportExternalFiles = true;
        mState.AssetRequests.ImportExternalFiles.DestinationDirectory = GetCurrentAssetDirectory();
        mState.AssetRequests.ImportExternalFiles.SourcePaths = std::move(droppedFiles);
    }

    std::filesystem::path XJContentBrowserPanel::GetCurrentAssetDirectory() const
    {
        if (mConfig && !mConfig->currentPath.empty())
            return std::filesystem::path(mConfig->currentPath);

        return "Resource";
    }

    void XJContentBrowserPanel::RequestCreateAsset(XJEditorCreateAssetType type, const std::filesystem::path& directory)
    {
        if (type == XJEditorCreateAssetType::None)
            return;

        mState.AssetRequests.RequestCreateAsset = true;
        mState.AssetRequests.CreateAsset.Type = type;
        mState.AssetRequests.CreateAsset.PrefabRoot =
            type == XJEditorCreateAssetType::Prefab ? mState.Selection.SelectedEntity : 0;
        mState.AssetRequests.CreateAsset.Directory = directory.empty() ? GetCurrentAssetDirectory() : directory;

        if (mConfig)
        {
            mConfig->currentPath = mState.AssetRequests.CreateAsset.Directory.generic_string();
            mConfig->filter.clear();
        }
    }

    const std::unordered_map<XJAssetHandle, XJAssetMeta>& XJContentBrowserPanel::GetCachedMetas()
    {
        if(mCachedMetasEpoch != mState.AssetDetailEpoch)
        {
            mCachedMetas = mState.AssetRegistry->XJGetAllMetas();// 仅在失效时拷贝一次
            mCachedMetasEpoch = mState.AssetDetailEpoch;
        }
        return mCachedMetas;
    }

    void XJContentBrowserPanel::InvalidateFolderCache()
    {
        mFolderChildrenCache.clear();
    }
}
