#include "Runtime/XJProjectContext.h"
#include "Asset/XJPackagedAssetSource.h"
#include "Asset/XJModelAsset.h"
#include "Asset/XJSceneAsset.h"
#include "Asset/XJScriptAsset.h"
#include "Asset/XJTextureAsset.h"
#include "Asset/XJMaterialAsset.h"
#include <spdlog/spdlog.h>
#include <stdexcept>
#include <fstream>

namespace fs = std::filesystem;
using namespace XJ;

static void Check(bool ok, const char* name)
{
    if (!ok) throw std::runtime_error(name);
}

int main(int argc, char** argv)
{
    try
    {
        Check(argc == 3, "Usage: XJPackageCheck <archive> <fresh-directory>");
        const auto root = fs::absolute(argv[2]);
        Check(XJPackagedAssetSource::Mount(argv[1], root), "mount");
        // 独立验证进程中设置一次，确保相对路径只访问解包目录。
        fs::current_path(root);
        XJProjectContext project(XJPackagedAssetSource::FromPackage());
        Check(project.Registry.Load("Resource/Config/AssetRegistry.json"), "registry");
        auto& a = project.Assets;

        // 测试数据来自本项目的 AssetRegistry.json，移植到其他项目时替换。
        constexpr XJAssetHandle r = 2790402419954539420ull;
        constexpr XJAssetHandle mat = 8557768953746195919ull;
        Check(!a.LoadMesh(r) && !a.LoadTexture(0), "wrong type or invalid handle");
        auto t = a.LoadTexture(r);
        auto m = a.LoadMaterial(mat);
        Check(t && t == a.LoadTexture(r) && m && m == a.LoadMaterial(mat), "shared cache");
        const auto v = a.GetRevision(mat);
        a.Invalidate(r);
        Check(a.GetRevision(mat) > v && a.LoadMaterial(mat) != m && a.LoadMaterial(mat),
              "texture dependency");
        Check(t->mHandle == r && a.LoadTexture(r) && a.LoadTexture(r) != t, "old reference");

        auto model = a.LoadModel(112231601533046109ull);
        auto mesh = a.LoadMesh(536870914);
        auto script = a.LoadScript(2208031170186802523ull);
        auto scene = a.LoadScene(268435457);
        Check(model && !model->Meshes.empty(), "GLB");
        Check(mesh && mesh->mVertices.size() == 24 && mesh->mIndices.size() == 36, "TJCube");
        Check(script && script->IsCompiled(), "script");
        Check(scene && !scene->Entities.empty(), "scene");

        const auto before = a.GetRevision(r);
        a.TrimUnused();
        Check(a.CachedCount() == 4 && a.GetRevision(r) == before, "trim");
        a.InvalidateAll();
        Check(a.CachedCount() == 0 && a.GetRevision(r) > before, "invalidate all");

        // 故意让第一次读取失败，确保空指针不会被永久缓存。
        int reads = 0;
        XJAssetSource memory;
        memory.ReadTexture = [&](const XJAssetMeta&) -> std::shared_ptr<XJTextureAsset>
        {
            if (++reads == 1) return nullptr;
            return std::make_shared<XJTextureAsset>();
        };
        XJAssetManager retry(project.Registry, std::move(memory));
        Check(!retry.LoadTexture(r) && retry.LoadTexture(r) && reads == 2, "retry");
        // 在刚建立的临时目录测试文件模式，绝不覆盖包内脚本。
        const auto probe = root / "probe.xjs";
        constexpr XJAssetHandle id = 42;
        XJAssetRegistry testRegistry;
        Check(testRegistry.RegisterAsset({id, XJAssetType::Script, "Probe", probe}), "register");
        XJAssetManager files(testRegistry, XJAssetSource::FromFiles());
        const auto missing = files.GetRevision(id);
        std::ofstream(probe) << "invalid {";
        auto invalid = files.LoadScript(id);
        const auto broken = files.GetRevision(id);
        Check(broken > missing && invalid && !invalid->IsCompiled() &&
              !invalid->Diagnostics.empty(), "script diagnostics");
        std::ofstream(probe, std::ios::binary) << script->Source;
        auto fixed = files.LoadScript(id);
        Check(files.GetRevision(id) > broken && fixed && fixed->IsCompiled(), "file changed");
        Check(testRegistry.RemoveAsset(id) && !files.GetRevision(id) && !files.LoadScript(id),
              "registry removal");
        spdlog::info("Package and CPU cache checks passed");
        return 0;
    }
    catch (const std::exception& e)
    {
        spdlog::error("Check failed: {}", e.what());
        return 1;
    }
}