#include "Services/XJEditorAssetService.h"
#include "Controllers/XJEditorAssetController.h"
#include "ECS/Component/XJSceneAssetComponents.h"
#include "ECS/Component/XJScriptComponent.h"
#include "Asset/Serialization/XJSceneAssetSerializer.h"
#include "Services/XJEditorSceneService.h"
#include "ECS/XJEntity.h"
#include "ECS/Component/XJLightComponent.h"
#include "ECS/Component/XJRigidBodyComponent.h"
#include "ECS/Component/XJTransformComponent.h"

#include "Asset/XJAssetRegistry.h"
#include "Asset/Importer/XJScriptAssetCompiler.h"
#include "ECS/XJScene.h"
#include "UI/XJEditorUIState.h"
#include "Workspace/XJEditorWorkspace.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <spdlog/spdlog.h>
#include <spdlog/sinks/ostream_sink.h>
#include <sstream>
#include <iterator>
#include <string>
#include <string_view>

namespace
{
    void Check(bool condition, std::string_view message)
    {
        if (!condition)
        {
            spdlog::error("FAILED: {}", message);
            std::exit(EXIT_FAILURE);
        }
    }

    std::string ReadText(const std::filesystem::path& path)
    {
        std::ifstream input(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    }

    void TestDeleteReferenceReport(const std::filesystem::path& root)
    {
        using namespace XJ;
        XJAssetRegistry registry;
        XJEditorAssetController controller;
        XJEditorUIState state;
        XJScene live;
        const auto savedPath = root / "Other.xjscene";
        const auto currentPath = root / "Editing.xjscene";
        const auto registryPath = root / "DeleteRegistry.json";
        const auto handle = XJEditorAssetService::CreateScriptAsset(registry, root, registryPath);
        Check(handle != 0, "delete fixture asset created");
        Check(registry.RegisterAsset({37, XJAssetType::Scene, "Other", savedPath, {}}), "register saved scene");
        XJSceneAsset saved;
        auto& entity = saved.Entities.emplace_back();
        entity.Name = "SavedUser";
        entity.UUID = 100;
        entity.HasScript = true;
        entity.Script.UUID = 401;
        auto& slot = entity.Script.Slots.emplace_back();
        slot.SlotId = 402;
        slot.Script = {handle, XJAssetType::Script};
        Check(XJSceneAssetSerializer::SaveToFile(saved, savedPath), "save referencing scene");
        controller.SetAssetRegistry(&registry);
        controller.SetRegistryPath(registryPath);
        controller.SetScene(&live);
        const auto tryDelete = [&] {
            std::ostringstream output;
            auto sink = std::make_shared<spdlog::sinks::ostream_sink_mt>(output);
            auto logger = spdlog::default_logger();
            logger->sinks().push_back(sink);
            state.AssetRequests.RequestDeleteAsset = true;
            state.AssetRequests.DeleteAsset.Handle = handle;
            controller.ProcessRequests(state, currentPath);
            logger->sinks().pop_back();
            return output.str();
        };
        auto report = tryDelete();
        Check(registry.Contains(handle) && report.find(savedPath.generic_string()) != std::string::npos &&
              report.find("SavedUser [100]  Script / Slot 402") != std::string::npos, "closed scene blocks delete and names the field");

        saved.Entities.clear();
        Check(XJSceneAssetSerializer::SaveToFile(saved, savedPath), "remove saved reference");
        auto* liveUser = live.CreateEntityWithUUIDAndTransform(201, "LiveUser");
        auto& script = liveUser->AddComponent<XJScriptComponent>();
        Check(script.AddSlot({handle, XJAssetType::Script}) != nullptr, "add unsaved script reference");
        report = tryDelete();
        Check(registry.Contains(handle) && report.find("LiveUser [201]") != std::string::npos &&
              report.find(currentPath.generic_string()) != std::string::npos && state.Selection.HighlightedEntities.count(201),
              "unsaved reference identifies and highlights current entity");
        live.DestroyEntity(liveUser);
        std::filesystem::remove(savedPath);
        report = tryDelete();
        Check(registry.Contains(handle) && report.find("Unable to check") != std::string::npos,
              "unreadable registered scene blocks unverified delete");
        Check(XJSceneAssetSerializer::SaveToFile(saved, savedPath), "restore empty saved scene");
        report = tryDelete();
        Check(report.find("Cannot delete") == std::string::npos && !registry.Contains(handle), "unreferenced asset deletes after recheck");
    }

    void TestMaterialTextureDeletion(const std::filesystem::path& root)
    {
        using namespace XJ;
        XJAssetRegistry registry;
        const auto texture = root / "fixture.png";
        const auto material = root / "fixture.xjmat";
        const auto schema = root / "fixture.schema";
        std::ofstream(texture) << "fixture";
        std::ofstream(material) << R"({"shader":"fixture.xjshader","parameters":{"DetailMap":42}})";
        std::ofstream(root / "fixture.xjshader") << R"({"schema":"fixture.schema"})";
        Check(registry.RegisterAsset({42, XJAssetType::Texture, "Texture", texture, {}}), "register test texture");
        Check(registry.RegisterAsset({43, XJAssetType::Material, "Material", material, {}}), "register test material");
        const auto remove = [&] { return XJEditorAssetService::DeleteAsset(registry, 42, root / "TextureRegistry.json"); };
        Check(!remove() && registry.Contains(42) && std::filesystem::exists(texture), "missing schema protects texture");
        std::ofstream(schema) << R"({"parameters":[{"name":"DetailMap","type":"texture2D","default":0,"sampler":"detail"}]})";
        Check(!remove() && registry.Contains(42) && std::filesystem::exists(texture), "custom texture reference protects source");
        std::ofstream(material) << R"({"shader":"fixture.xjshader","parameters":{"DetailMap":0}})";
        Check(remove() && !registry.Contains(42) && !std::filesystem::exists(texture), "unreferenced texture can be deleted");
    }

    void TestRuntimeBinding()
    {
        XJ::XJEditorWorkspace workspace;
        auto& state = workspace.GetUIState();
        state.Selection.SelectedEntity = 123;
        state.Selection.SelectedAsset = 456;
        state.Selection.HighlightedEntities.insert(123);
        auto runtime = std::make_unique<XJ::XJScene>();

        workspace.SetMode(XJ::XJEditorWorkspaceMode::PlayReadOnly);
        workspace.SetRuntimeScene(runtime.get());
        Check(state.RuntimeInspection && workspace.GetRuntimeScene() == runtime.get(),
              "runtime inspector binds the runtime scene");
        state.Selection.SelectedEntity = 789;
        state.Selection.SelectedAsset = 0;
        state.Selection.HighlightedEntities.clear();
        state.RuntimeScriptRequests.push_back({});
        state.RuntimeInspectorEdits.push_back({});

        // Resume/Pause 不得覆盖进入 Play 前保存的编辑器选择。
        workspace.SetRuntimeScene(runtime.get());
        Check(state.RuntimeScriptRequests.size() == 1,
              "rebinding the same scene preserves pending runtime commands");
        runtime.reset();
        Check(workspace.GetRuntimeScene() == nullptr,
              "expired runtime scene is not exposed as a dangling pointer");
        workspace.SetRuntimeScene(nullptr);
        workspace.SetMode(XJ::XJEditorWorkspaceMode::Edit);
        Check(!state.RuntimeInspection && state.RuntimeScriptRequests.empty() && state.RuntimeInspectorEdits.empty(),
              "stop clears runtime inspection and queued commands");
        Check(state.Selection.SelectedEntity == 123 &&
              state.Selection.SelectedAsset == 456 &&
              state.Selection.HighlightedEntities.count(123) == 1,
              "stop restores editor selection and highlights");
    }
    void TestRuntimeInspectorFields()
    {
        XJ::XJScene editor, runtime;
        const XJ::XJUUID id{321};
        auto* original = editor.CreateEntityWithUUIDAndTransform(id, "Original");
        auto* live = runtime.CreateEntityWithUUIDAndTransform(id, "Live");
        auto& light = live->AddComponent<XJ::XJLightComponent>();
        XJ::XJRuntimeInspectorEdit edit;
        edit.EntityId = 321;
        edit.LocalPosition = glm::vec3{1,2,3};
        edit.LocalRotationDegrees = glm::vec3{0,30,0};
        edit.LocalScale = glm::vec3{2,3,4};
        edit.LightIntensity = 0.0f;
        XJ::XJEditorSceneService::ApplyRuntimeInspectorEdit(runtime, edit);
        const auto& transform = live->GetComponent<XJ::XJTransformComponent>();
        Check(transform.GetLocalPosition() == *edit.LocalPosition &&
              transform.GetLocalScale() == *edit.LocalScale &&
              glm::length(transform.GetLocalEulerAngles() - *edit.LocalRotationDegrees) < 0.001f &&
              light.XJGetIntensity() == 0.0f, "runtime local transform and zero light intensity applied");
        Check(original->GetComponent<XJ::XJTransformComponent>().GetLocalPosition() == glm::vec3{0},
              "same UUID in editor scene remains unchanged");
        live->AddComponent<XJ::XJRigidBodyComponent>();
        edit.LocalPosition = glm::vec3{99};
        edit.LightIntensity = 4.0f;
        XJ::XJEditorSceneService::ApplyRuntimeInspectorEdit(runtime, edit);
        Check(transform.GetLocalPosition() == glm::vec3{1,2,3} && light.XJGetIntensity() == 4.0f,
              "physics transform remains read-only while light is editable");
    }
}

int main()
{
    const auto root = std::filesystem::temp_directory_path() / "XJEditorScriptAssetTests";
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(root, ec);
    Check(!ec, "temporary directory created");

    XJ::XJAssetRegistry registry;
    const auto registryPath = root / "AssetRegistry.json";
    const XJ::XJAssetHandle first =
        XJ::XJEditorAssetService::CreateScriptAsset(registry, root, registryPath);
    const XJ::XJAssetHandle second =
        XJ::XJEditorAssetService::CreateScriptAsset(registry, root, registryPath);
    Check(first != 0 && second != 0 && first != second, "unique scripts created");

    const auto firstMeta = registry.GetMeta(first);
    const auto secondMeta = registry.GetMeta(second);
    Check(firstMeta && firstMeta->Type == XJ::XJAssetType::Script,
          "first script registered");
    Check(secondMeta && secondMeta->Type == XJ::XJAssetType::Script,
          "second script registered");
    Check(firstMeta->SourcePath.stem() == "ScriptName", "default script name");
    Check(secondMeta->SourcePath.stem() == "ScriptName_1", "conflicting script name uniquified");
    Check(ReadText(firstMeta->SourcePath) ==
              "class ScriptName : ScriptBehaviour\n{\n}\n",
          "default script source matches file name");
    Check(XJ::XJScriptAssetCompiler::CompileFile(firstMeta->SourcePath)->IsCompiled(),
          "default script source compiles");
    Check(ReadText(secondMeta->SourcePath) ==
              "class ScriptName_1 : ScriptBehaviour\n{\n}\n",
          "unique script class matches file name");

    const std::string edited =
        "class ScriptName : ScriptBehaviour\n{\n"
        "public:\n[[FieldId(\"1001\")]] float speed = 1.0f;\n};\n";
    std::string error;
    Check(XJ::XJEditorAssetService::SaveScriptSource(registry, first, edited, error),
          "script source saved");
    Check(error.empty() && ReadText(firstMeta->SourcePath) == edited,
          "saved source persisted");
    Check(XJ::XJScriptAssetCompiler::CompileFile(firstMeta->SourcePath)->IsCompiled(),
          "saved source compiles");

    TestRuntimeBinding();
    TestDeleteReferenceReport(root);
    TestMaterialTextureDeletion(root);
    TestRuntimeInspectorFields();
    std::filesystem::remove_all(root, ec);
    spdlog::info("XJEditor script asset tests passed.");
    return EXIT_SUCCESS;
}
