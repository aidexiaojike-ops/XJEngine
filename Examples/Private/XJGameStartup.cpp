#include "Runtime/XJProjectContext.h"
#include "Asset/XJPackagedAssetSource.h"
#include "Asset/Instantiation/XJSceneInstantiator.h"
#include "Edit/XJGlfwWindow.h"
#include "Render/XJRenderContext.h"
#include "Graphic/XJVulkanDevice.h"
#include "ECS/XJScene.h"
#include "ECS/XJEntity.h"
#include "ECS/System/XJScriptSystem.h"
#include <spdlog/spdlog.h>

using namespace XJ;
namespace fs = std::filesystem;

static bool OpenWorld(XJProjectContext& project)
{
    constexpr XJAssetHandle sceneId = 268435457;
    auto asset = project.Assets.LoadScene(sceneId);
    if (!asset) return false;

    // 每个世界单独创建上下文，避免共享可写的材质和 VM。
    XJSceneInstantiateContext ctx;
    ctx.SourceScene = {sceneId, XJAssetType::Scene};
    ctx.Registry = &project.Registry;
    ctx.Resources = &project.Render;
    ctx.RequireCompiledScripts = true;
    XJScene world;
    if (!XJSceneInstantiator::Instantiate(*asset, world, &ctx)) return false;

    XJScriptSystem scripts(world, project.Assets);
    // 启动验证只创建系统。正式游戏在这里接入 Scheduler、物理和主循环。
    spdlog::info("Opened scene {} with {} source entities", sceneId, asset->Entities.size());
    return true;
}

int main(int argc, char** argv)
{
    if (argc != 3)
    {
        spdlog::error("Usage: XJGameStartup <archive> <fresh-directory>");
        return 2;
    }
    try
    {
        auto root = fs::absolute(argv[2]);
        if (!XJPackagedAssetSource::Mount(argv[1], root)) return 1;
        fs::current_path(root); // 只允许在独立进程启动时切换。
        XJGlfwWindow window(640, 360, "XJ Asset Startup");
        XJRenderContext render(&window);
        XJProjectContext project(XJPackagedAssetSource::FromPackage());
        if (!project.Registry.Load("Resource/Config/AssetRegistry.json")) return 1;
        if (!project.InitRender(render.XJGetDevice(), fs::absolute("Resource/Shader/Unlit.xjshader")))
            return 1;

        const bool ok = OpenWorld(project);
        render.XJGetDevice()->WaitIdle(); // 只在关停边界等待。
        project.ShutdownRender();
        return ok ? 0 : 1;
    }
    catch (const std::exception& e)
    {
        spdlog::error("Startup failed: {}", e.what());
        return 1;
    }
}