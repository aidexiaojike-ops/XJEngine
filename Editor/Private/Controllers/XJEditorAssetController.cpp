#include "Controllers/XJEditorAssetController.h"
#include "Asset/Serialization/XJSceneAssetSerializer.h"
#include "ECS/Component/XJSceneAssetComponents.h"
#include "ECS/XJEntity.h"

#include "Asset/XJAssetRegistry.h"
#include "Services/XJEditorAssetService.h"
#include "UI/XJEditorUIState.h"

#include "Services/XJEditorSceneService.h"
#include <spdlog/spdlog.h>
#include <utility>
#include <sstream>

namespace XJ
{
    static std::string BuildSceneReferenceReport(const XJAssetRegistry& registry,
        XJAssetHandle handle, XJScene* current, const std::filesystem::path& currentPath)
    {
        std::ostringstream report;
        const auto matches = [handle](const XJAssetRef& ref) {
            return ref.IsValid() && ref.Handle == handle;
        };
        const auto scan = [&](const XJSceneAsset* scene, const std::string& label) {
            if (!scene) {
                report << "\n" << label << "\n  Unable to check scene references.\n";
                return;
            }
            bool started = false;
            for (const auto& entity : scene->Entities) {
                const auto add = [&](std::string_view field) {
                    if (!started) {
                        report << "\n" << label << "\n";
                        started = true;
                    }
                    report << "  " << entity.Name << " ["
                           << static_cast<uint64_t>(entity.UUID) << "]  " << field << '\n';
                };
                if (entity.ModelInstance) {
                    if (matches(entity.ModelInstance->Model)) add("Model Instance / Model");
                    if (matches(entity.ModelInstance->Material)) add("Model Instance / Material");
                }
                if (entity.HasMeshRenderer) {
                    if (matches(entity.MeshRenderer.Mesh)) add("Mesh Renderer / Mesh");
                    for (size_t i = 0; i < entity.MeshRenderer.Materials.size(); ++i)
                        if (matches(entity.MeshRenderer.Materials[i])) add("Mesh Renderer / Materials[" + std::to_string(i) + "]");
                }
                if (entity.HasScript)
                    for (const auto& slot : entity.Script.Slots)
                        if (matches(slot.Script)) add("Script / Slot " + std::to_string(static_cast<uint64_t>(slot.SlotId)));
            }
        };
        if (current) {
            const std::string currentLabel = "Current scene (editing): " + currentPath.generic_string();
            scan(XJSceneAssetSerializer::BuildFromScene(*current).get(),
                 currentLabel);
            // SourceScene is attached when instantiating the scene, not serialized in its snapshot.
            bool firstSource = true;
            const auto sources = current->XJGetEcsRegistry().view<XJSceneAssetRefComponent>();
            for (auto id : sources) {
                if (!matches(sources.get<XJSceneAssetRefComponent>(id).SourceScene)) continue;
                const auto* entity = current->GetEntity(id);
                if (!entity) continue;
                if (firstSource) report << '\n' << currentLabel << '\n';
                firstSource = false;
                report << "  " << entity->XJGetName() << " [" << static_cast<uint64_t>(entity->XJGetUUID())
                       << "]  Scene Asset Ref / Source Scene\n";
            }
        }
        for (const auto& [sceneHandle, meta] : registry.XJGetAllMetas()) {
            if (meta.Type != XJAssetType::Scene || sceneHandle == handle) continue;
            const std::string label = meta.Name + " (saved): " + meta.SourcePath.generic_string();
            try {
                scan(XJSceneAssetSerializer::LoadFromFile(meta.SourcePath).get(), label);
            } catch (const std::exception& e) {
                report << '\n' << label << "\n  Unable to check scene references: " << e.what() << '\n';
            }
        }
        return report.str();
    }

    void XJEditorAssetController::SetScene(XJScene* scene)
    {
        mScene = scene;
    }

    void XJEditorAssetController::SetAssetRegistry(XJAssetRegistry* registry)// 设置资产注册表指针
    {
        mAssetRegistry = registry;
    }

    void XJEditorAssetController::SetRegistryPath(const std::filesystem::path& path)// 设置注册表文件的磁盘路径
    {
        mRegistryPath = path;
    }

    void XJEditorAssetController::SetRootPath(const std::filesystem::path& path)// 设置资产根目录（资源文件夹）
    {
        mRootPath = path;
    }

    void XJEditorAssetController::ProcessRequests(XJEditorUIState& uiState, const std::filesystem::path& currentScenePath)
    {
        // 没有注册表则无法进行任何操作
        if (!mAssetRegistry)
            return;
        bool assetsChanged = false;
         // ---------- 刷新资产注册表 ----------
        if (uiState.AssetRequests.RequestRefreshRegistry)
        {
            uiState.AssetRequests.RequestRefreshRegistry = false;
            assetsChanged = XJEditorAssetService::RefreshRegistry(
                *mAssetRegistry, mRootPath, mRegistryPath);
        }
        // ---------- 创建资产 ----------
        if (uiState.AssetRequests.RequestCreateAsset)
        {
            // 取出请求并重置
            auto request = uiState.AssetRequests.CreateAsset;
            uiState.AssetRequests.RequestCreateAsset = false;
            uiState.AssetRequests.CreateAsset = {};
            XJAssetHandle createdHandle = 0;
            // 根据请求的资产类型调用不同的创建函数
            if (request.Type == XJEditorCreateAssetType::Material)
                createdHandle = XJEditorAssetService::CreateMaterialAsset(*mAssetRegistry, request.Directory, mRegistryPath);
            else if (request.Type == XJEditorCreateAssetType::Scene)
                createdHandle = XJEditorAssetService::CreateSceneAsset(*mAssetRegistry, request.Directory, mRegistryPath);
            else if (request.Type == XJEditorCreateAssetType::Prefab && mScene && !uiState.WorkspaceReadOnly)
            {
                if (auto* root = mScene->FindEntityByUUID(request.PrefabRoot))
                    createdHandle = XJEditorAssetService::CreateSceneAsset(
                        *mAssetRegistry, request.Directory, mRegistryPath, root);
            }
            else if (request.Type == XJEditorCreateAssetType::Script)
                createdHandle = XJEditorAssetService::CreateScriptAsset(*mAssetRegistry, request.Directory, mRegistryPath);
            // 创建成功时自动选中新资产，并清除实体选中和高亮
            if (createdHandle != 0)
            {
                uiState.Selection.SelectedAsset = createdHandle;
                uiState.Selection.SelectedEntity = XJ_INVALID_EDITOR_ENTITY_ID;
                uiState.Selection.HighlightedEntities.clear();
                assetsChanged = true;
                if (request.Type == XJEditorCreateAssetType::Script)
                {
                    uiState.RequestOpenScriptEditor = true;
                    uiState.RequestedScriptEditorAsset = createdHandle;
                }
            }
        }
        // ---------- 重命名资产 ----------
        if (uiState.AssetRequests.RequestRenameAsset)
        {
            auto request = uiState.AssetRequests.RenameAsset;
            uiState.AssetRequests.RequestRenameAsset = false;
            uiState.AssetRequests.RenameAsset = {};
            // 调用资产服务执行重命名（会修改文件并更新注册表）
            if (XJEditorAssetService::RenameAsset(*mAssetRegistry, request.Handle, request.Name, mRegistryPath))
            {
                uiState.Selection.SelectedAsset = request.Handle;
                uiState.Selection.SelectedEntity = XJ_INVALID_EDITOR_ENTITY_ID;
                uiState.Selection.HighlightedEntities.clear();
                assetsChanged = true;
            }
        }
        // ---------- 删除资产 ----------

        if (uiState.AssetRequests.RequestDeleteFolder)
        {
            auto request = std::move(uiState.AssetRequests.DeleteFolder);
            uiState.AssetRequests.RequestDeleteFolder = false;
            uiState.AssetRequests.DeleteFolder = {};
            uiState.AssetRequests.FolderOperationError.clear();

            std::string error;
            const bool deleted = XJEditorAssetService::DeleteEmptyFolder(
                *mAssetRegistry,
                request.FolderPath,
                mRootPath,
                mRegistryPath,
                error);
            // ---------- 删除文件夹 ----------
            if (!deleted)
            {
                uiState.AssetRequests.FolderOperationError = std::move(error);
            }
            else 
            {
                assetsChanged = true;
                if (uiState.Selection.SelectedAsset != 0 &&
                     !mAssetRegistry->Contains(uiState.Selection.SelectedAsset))
                {
                    uiState.Selection.SelectedAsset = 0;
                }
            }
        }
        
        if (uiState.AssetRequests.RequestDeleteAsset)
        {
            auto request = uiState.AssetRequests.DeleteAsset;
            uiState.AssetRequests.RequestDeleteAsset = false;
            uiState.AssetRequests.DeleteAsset = {};
        
            const auto report = BuildSceneReferenceReport(*mAssetRegistry, request.Handle, mScene, currentScenePath);
            const auto users = mScene ? XJEditorSceneService::FindEntitiesUsingAsset(*mScene, request.Handle)
                                      : std::vector<XJEditorEntityId>{};
            if (!report.empty() || !users.empty())
            {
                const auto meta = mAssetRegistry->GetMeta(request.Handle);
                std::string error = fmt::format("Cannot delete {} [{}].\n", meta ? meta->Name : "asset", request.Handle);
                error += report;
                if (report.empty()) {
                    error += "Current scene (editing): " + currentScenePath.generic_string() + "\n";
                    for (auto id : users)
                        error += fmt::format("  Entity [{}]\n", id);
                }
                spdlog::warn("{}", error);
                uiState.Selection.SelectedAsset = request.Handle;
                uiState.Selection.SelectedEntity = XJ_INVALID_EDITOR_ENTITY_ID;
                uiState.Selection.HighlightedEntities.clear();
                uiState.Selection.HighlightedEntities.insert(users.begin(), users.end());
            }
            else if (XJEditorAssetService::DeleteAsset(*mAssetRegistry, request.Handle, mRegistryPath))
            {
                assetsChanged = true;
                if (uiState.Selection.SelectedAsset == request.Handle)
                    uiState.Selection.SelectedAsset = 0;
            }
        }
        // ---------- 导入外部文件 ----------
        if (uiState.AssetRequests.RequestImportExternalFiles)
        {
            // 移动请求数据以避免拷贝
            auto request = std::move(uiState.AssetRequests.ImportExternalFiles);
            uiState.AssetRequests.RequestImportExternalFiles = false;
            uiState.AssetRequests.ImportExternalFiles = {};

            bool importedAny = false;
            // 遍历所有源文件路径，逐个导入到目标目录
            for (const auto& sourcePath : request.SourcePaths)
                importedAny |= XJEditorAssetService::ImportExternalFile(
                    *mAssetRegistry,
                    sourcePath,
                    request.DestinationDirectory,
                    mRegistryPath);

            if (importedAny)
            {
                assetsChanged = true;
            }
        }

        if (uiState.AssetRequests.RequestSaveScriptSource)
        {
            auto request = std::move(uiState.AssetRequests.SaveScriptSource);
            uiState.AssetRequests.RequestSaveScriptSource = false;
            uiState.AssetRequests.SaveScriptSource = {};
            uiState.AssetRequests.ScriptOperationError.clear();
            uiState.AssetRequests.ScriptSaveDiagnostics.clear();
            uiState.AssetRequests.LastSavedScriptHandle = request.Handle;

            std::string error;
            const bool saved = XJEditorAssetService::SaveScriptSource(
                *mAssetRegistry,
                request.Handle,
                request.Source,
                error,
                &uiState.AssetRequests.ScriptSaveDiagnostics);
            uiState.AssetRequests.LastScriptSaveSucceeded = saved;
            ++uiState.AssetRequests.ScriptSaveRevision;
            if (!saved)
            {
                uiState.AssetRequests.ScriptOperationError = std::move(error);
            }
        }

        if (assetsChanged)
            ++uiState.AssetDetailEpoch;
    }
}
