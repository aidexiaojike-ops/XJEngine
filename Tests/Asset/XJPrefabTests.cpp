#include "Asset/Instantiation/XJSceneInstantiator.h"
#include "Asset/Serialization/XJSceneAssetSerializer.h"
#include "ECS/Component/XJPhysicsJointComponent.h"
#include "ECS/Component/XJScriptComponent.h"
#include "ECS/Component/XJTransformComponent.h"
#include "ECS/XJEntity.h"
#include "ECS/XJScene.h"

#include <cstdlib>
#include <spdlog/spdlog.h>

using namespace XJ;

namespace
{
    void Check(bool ok, const char* message)
    {
        if (!ok)
        {
            spdlog::error("Prefab test failed: {}", message);
            std::exit(EXIT_FAILURE);
        }
    }
}

int main()
{
    XJScene scene;
    auto* parent = scene.CreateEntityWithTransform("Parent");
    auto* root = scene.CreateEntityWithTransform("Root");
    auto* child = scene.CreateEntityWithTransform("Child");
    parent->XJAddChild(root);
    root->XJAddChild(child);
    child->SetActiveSelf(false);
    child->GetComponent<XJTransformComponent>().SetLocalPosition({1, 2, 3});
    auto& joint = root->AddComponent<XJPhysicsJointComponent>();
    joint.Settings.OtherEntity = parent->XJGetUUID();
    Check(!XJSceneAssetSerializer::BuildPrefab(*root), "external joint was exported");
    joint.Settings.OtherEntity = child->XJGetUUID();
    auto& script = child->AddComponent<XJScriptComponent>();
    auto* slot = script.AddSlot({101, XJAssetType::Script});
    Check(slot && script.SetFieldOverride(slot->SlotId, 17, true), "script setup");
    auto asset = XJSceneAssetSerializer::BuildPrefab(*root);
    Check(asset && asset->Entities.size() == 2 && asset->Entities.front().Parent == 0, "subtree export");

    const auto path = std::filesystem::temp_directory_path() /
        ("XJPrefab-" + std::to_string(static_cast<uint64_t>(root->XJGetUUID())) + ".xjscene");
    Check(XJSceneAssetSerializer::SaveToFile(*asset, path), "save prefab");
    asset = XJSceneAssetSerializer::LoadFromFile(path);
    std::filesystem::remove(path);
    Check(asset && asset->Entities.size() == 2, "reload prefab");

    // 故意将子节点放在父节点前，且目标场景已有全部源 UUID。
    std::swap(asset->Entities[0], asset->Entities[1]);
    XJSceneInstantiateContext context;
    auto* a = XJSceneInstantiator::AppendPrefab(scene, *asset, {10, 0, 0}, context);
    auto* b = XJSceneInstantiator::AppendPrefab(scene, *asset, {20, 0, 0}, context);
    Check(a && b && a != b && scene.GetEntities().size() == 7, "append twice");
    Check(asset->Entities[0].Parent == root->XJGetUUID() && root->XJGetParent() == parent, "source changed");
    Check(a->GetComponent<XJTransformComponent>().GetLocalPosition().x == 10 &&
          b->GetComponent<XJTransformComponent>().GetLocalPosition().x == 20, "root placement");
    for (auto* instance : {a, b})
    {
        const auto& copy = instance->GetComponent<XJPhysicsJointComponent>();
        auto* target = scene.FindEntityByUUID(copy.Settings.OtherEntity);
        Check(target && target->XJGetParent() == instance && !target->IsActiveSelf(), "joint or hierarchy");
        Check(target->GetComponent<XJTransformComponent>().GetLocalPosition().y == 2, "child local transform");
        const auto& scripts = target->GetComponent<XJScriptComponent>();
        const auto& copied = scripts.GetSlots().at(0);
        Check(copied.SlotId != asset->Entities[0].Script.Slots[0].SlotId &&
              scripts.XJGetUUID() != asset->Entities[0].Script.UUID &&
              copied.Script.Handle == 101 && std::get<bool>(copied.FieldOverrides.at(17)), "script identity");
    }

    // 创建第二个实体失败时，只回滚本次追加的内容。
    auto bad = *asset;
    std::swap(bad.Entities[0], bad.Entities[1]);
    bad.Entities[1].Script.Slots[0].Script = {};
    Check(!XJSceneInstantiator::AppendPrefab(scene, bad, {}, context) &&
          scene.GetEntities().size() == 7, "partial append rollback");
    bad = *asset;
    bad.Entities[1].Parent = bad.Entities[0].UUID;
    Check(!XJSceneInstantiator::AppendPrefab(scene, bad, {}, context), "cycle accepted");

    {
        XJScene::ScriptExecutionScope scope(scene);
        Check(!XJSceneInstantiator::AppendPrefab(scene, *asset, {}, context), "append during script");
    }

    auto snapshot = XJSceneAssetSerializer::BuildFromScene(scene);
    XJScene restored;
    Check(snapshot && XJSceneInstantiator::Instantiate(*snapshot, restored) &&
          restored.GetEntities().size() == 7, "scene snapshot restore");
    scene.DestroyEntity(a);
    Check(scene.GetEntities().size() == 5 && b->XJGetChildren().size() == 1, "instance isolation");

    auto multi = *asset;
    multi.Entities[0].Parent = 0;
    multi.Entities[1].Children.clear();
    auto* group = XJSceneInstantiator::AppendPrefab(scene, multi, {3, 0, 0}, context);
    Check(group && group->XJGetChildren().size() == 2, "multi-root scene");
    return EXIT_SUCCESS;
}
