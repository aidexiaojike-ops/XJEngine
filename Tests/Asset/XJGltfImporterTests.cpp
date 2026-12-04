#include "Asset/Importer/XJModelImporter.h"
#include "Asset/Loader/XJModelAssetLoader.h"
#include "Asset/Metadata/XJAssetMetadataSerializer.h"
#include "Asset/Register/XJAssetRegistryScanner.h"
#include "Asset/XJAssetRegistry.h"
#include "Asset/Serialization/XJSceneAssetSerializer.h"
#include "ECS/Component/XJSceneAssetComponents.h"
#include "ECS/XJEntity.h"
#include "ECS/XJScene.h"

#include <tiny_gltf.h>
#include <spdlog/spdlog.h>

#include <cstring>
#include <limits>

namespace
{
    using namespace XJ;

    bool passed = true;

    void Check(bool condition, const char* message)
    {
        if (!condition)
        {
            spdlog::error("FAILED: {}", message);
            passed = false;
        }
    }

    tinygltf::Model MakeTriangles()
    {
        tinygltf::Model model;
        model.buffers.resize(1);
        auto& bytes = model.buffers[0].data;
        bytes.resize(96);

        // 前面和后面各一份数据，测试 view 边界时仍然在物理 buffer 内。
        const float body[] = {0, 0, 0, 1, 0, 0, 0, 1, 0};
        const float gear[] = {0, 0, 0, 2, 0, 0, 0, 2, 0};
        std::memcpy(bytes.data() + 16, body, sizeof(body));
        std::memcpy(bytes.data() + 52, gear, sizeof(gear));

        model.bufferViews.resize(2);
        model.accessors.resize(2);
        model.meshes.resize(2);

        for (int i = 0; i < 2; ++i)
        {
            auto& view = model.bufferViews[i];
            view.buffer = 0;
            view.byteOffset = i == 0 ? 16 : 52;
            view.byteLength = 36;

            auto& positions = model.accessors[i];
            positions.bufferView = i;
            positions.type = TINYGLTF_TYPE_VEC3;
            positions.componentType = TINYGLTF_COMPONENT_TYPE_FLOAT;
            positions.count = 3;

            auto& primitive = model.meshes[i].primitives.emplace_back();
            primitive.mode = TINYGLTF_MODE_TRIANGLES;
            primitive.attributes["POSITION"] = i;
        }
        return model;
    }

    void TestAccessorRanges()
    {
        auto model = MakeTriangles();
        auto& view = model.bufferViews[0];
        auto& accessor = model.accessors[0];

        const auto imports = [&]()
        {
            const auto mesh = XJGltfImporter::ExtractMesh(model, 0);
            return mesh && mesh->mPrimitives.size() == 1;
        };

        Check(imports(), "packed positions end exactly at bufferView boundary");

        accessor.byteOffset = 4;
        Check(!imports(), "positions cannot cross into a neighboring bufferView");
        accessor.byteOffset = 0;

        // 制作 3 个实际交错的顶点：每个位置是 12 字节，步长 16。
        auto& bytes = model.buffers[0].data;
        const float interleaved[] = {0, 0, 0, 9, 1, 0, 0, 9, 0, 1, 0};
        std::memcpy(bytes.data() + 16, interleaved, sizeof(interleaved));
        view.byteStride = 16;
        view.byteLength = 44;

        // 移开相邻 view，确保合法 fixture 的两个 view 不重叠。
        model.bufferViews[1].byteOffset = 60;

        Check(imports(), "last interleaved element does not need trailing padding");
        view.byteLength = 43;
        Check(!imports(), "one byte past bufferView is rejected");

        view.byteLength = 44;
        accessor.count = (std::numeric_limits<size_t>::max)();
        Check(!imports(), "overflow-sized accessor count is rejected");

        accessor.count = 3;
        accessor.byteOffset = (std::numeric_limits<size_t>::max)();
        Check(!imports(), "overflow-sized accessor offset is rejected");

        accessor.byteOffset = 0;
        view.byteOffset = (std::numeric_limits<size_t>::max)();
        Check(!imports(), "overflow-sized view offset is rejected");

        view.byteOffset = 16;
        view.byteLength = (std::numeric_limits<size_t>::max)();
        Check(!imports(), "overflow-sized view length is rejected");
    }

    void TestModelGraph()
    {
        auto source = MakeTriangles();
        source.nodes.resize(4);
        source.nodes[0].name = "Parent";
        source.nodes[0].translation = {10.0, 0.0, 0.0};
        source.nodes[0].children = {1, 2, 3};

        source.nodes[1].mesh = 0;
        source.nodes[2].mesh = 1;
        source.nodes[2].translation = {3.0, 0.0, 0.0};
        source.nodes[3].mesh = 1;
        source.nodes[3].translation = {-4.0, 0.0, 0.0};

        source.scenes.resize(1);
        source.scenes[0].nodes = {0};
        source.defaultScene = 0;

        const auto model = XJGltfImporter::ExtractModel(source);
        Check(model && model->Nodes.size() == 4 && model->Meshes.size() == 2,
              "two meshes and four nodes survive import");

        if (model && model->Nodes.size() == 4 && model->Meshes.size() == 2)
        {
            Check(model->Nodes[0].Parent == -1 && model->Nodes[0].Mesh == -1,
                  "transform-only parent is retained");
            Check(model->Nodes[1].Parent == 0 && model->Nodes[2].Parent == 0 &&
                  model->Nodes[3].Parent == 0, "children keep their parent");
            Check(model->Nodes[1].Mesh != model->Nodes[2].Mesh &&
                  model->Nodes[2].Mesh == model->Nodes[3].Mesh,
                  "repeated mesh reference shares one geometry");
            Check(model->Nodes[2].Translation.x == 3.0 &&
                  model->Nodes[3].Translation.x == -4.0,
                  "shared geometry does not share local transforms");
            Check(model->Bounds.Min.x == 6.0f && model->Bounds.Max.x == 15.0f,
                  "bounds include the parent offset and both mesh instances");
        }

        source.nodes[3].children = {0};
        Check(!XJGltfImporter::ExtractModel(source), "cyclic hierarchy is rejected");
    }

    void TestProjectModels(const std::filesystem::path& resources)
    {
        XJAssetRegistry registry;
        Check(registry.Load(resources / "Config/AssetRegistry.json"), "project registry loads");
        for (const auto& file : {"Cube.glb", "Monkey.glb", "Plane.glb"})
        {
            const auto path = resources / "Mesh" / file;
            const auto sidecar = XJAssetMetadataSerializer::Load(path);
            Check(sidecar.Succeeded() && sidecar.Metadata->Type == XJAssetType::Model &&
                  XJAssetRegistryScanner::GetAssetTypeFromExtension(path) == XJAssetType::Model,
                  "GLB scanner and sidecar agree on Model");
            if (!sidecar.Succeeded())
                continue;
            const auto model = XJModelAssetLoader::Load(sidecar.Metadata->Handle, registry);
            Check(model && model->Bounds.IsValid() && model->mPath == path,
                  "sidecar handle resolves to the same importable GLB in the registry");
        }
    }

    void TestGeneratedNodesAreNotSerialized()
    {
        XJScene scene;
        auto* root = scene.CreateEntityWithTransform("ModelRoot");
        auto* generated = scene.CreateEntityWithTransform("DerivedNode");
        auto* authored = scene.CreateEntityWithTransform("AuthoredChild");
        Check(root && generated && authored, "snapshot fixture entities created");

        if (!root || !generated || !authored)
            return;

        root->AddComponent<XJModelInstanceComponent>().Model = {
            42, XJAssetType::Model
        };
        generated->AddComponent<XJGeneratedModelNodeComponent>().InstanceRoot =
            root->XJGetUUID();

        root->XJAddChild(generated);
        root->XJAddChild(authored);

        for (bool activeOnly : {false, true})
        {
            const auto snapshot = XJSceneAssetSerializer::BuildFromScene(scene, activeOnly);
            Check(snapshot && snapshot->Entities.size() == 2,
                  "save and Play snapshots both omit generated entities");

            if (!snapshot)
                continue;

            const auto* data = snapshot->FindEntity(root->XJGetUUID());
            Check(data && data->ModelInstance &&
                  data->ModelInstance->Model.Handle == 42,
                  "snapshot keeps model reference on root");
            Check(data && data->Children.size() == 1 &&
                  data->Children[0] == authored->XJGetUUID(),
                  "snapshot filters generated child UUID but keeps authored child");
        }
    }
}

int main(int argc, char** argv)
{
    TestAccessorRanges();
    TestModelGraph();
    TestGeneratedNodesAreNotSerialized();
    Check(argc == 2, "expected project Resource directory");
    if (argc == 2)
        TestProjectModels(argv[1]);
    return passed ? 0 : 1;
}
