#ifndef XJ_EDITOR_ASSET_REQUESTS_H
#define XJ_EDITOR_ASSET_REQUESTS_H

#include "Asset/XJAsset.h"

#include <filesystem>
#include <string>
#include <vector>

namespace XJ
{
    enum class XJEditorCreateAssetType
    {
        None = 0,
        Material,
        Scene,
        Prefab,
        Script
    };

    struct XJEditorCreateAssetRequest
    {
        XJEditorCreateAssetType Type = XJEditorCreateAssetType::None;
        std::filesystem::path Directory;
        uint64_t PrefabRoot = 0;
    };

    struct XJEditorRenameAssetRequest
    {
        XJAssetHandle Handle = 0;
        std::string Name;
    };

    struct XJEditorDeleteAssetRequest
    {
        XJAssetHandle Handle = 0;
    };

    struct XJEditorDeleteFolderRequest
    {
        std::filesystem::path FolderPath;
    };

    struct XJEditorImportExternalFilesRequest
    {
        std::filesystem::path DestinationDirectory;
        std::vector<std::filesystem::path> SourcePaths;
    };

    struct XJEditorSaveScriptSourceRequest
    {
        XJAssetHandle Handle = 0;
        std::string Source;
    };

    struct XJEditorAssetRequestState
    {
        bool RequestRefreshRegistry = false;

        bool RequestCreateAsset = false;
        XJEditorCreateAssetRequest CreateAsset;

        bool RequestRenameAsset = false;
        XJEditorRenameAssetRequest RenameAsset;

        bool RequestDeleteAsset = false;
        XJEditorDeleteAssetRequest DeleteAsset;

        bool RequestDeleteFolder = false;
        XJEditorDeleteFolderRequest DeleteFolder;

        bool RequestImportExternalFiles = false;
        XJEditorImportExternalFilesRequest ImportExternalFiles;

        bool RequestSaveScriptSource = false;
        XJEditorSaveScriptSourceRequest SaveScriptSource;

        std::string FolderOperationError;
        std::string ScriptOperationError;
        uint64_t ScriptSaveRevision = 0;
        XJAssetHandle LastSavedScriptHandle = 0;
        bool LastScriptSaveSucceeded = false;
        std::vector<std::string> ScriptSaveDiagnostics;
    };
}

#endif
