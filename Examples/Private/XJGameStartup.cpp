#include "Runtime/XJProjectContext.h"
#include "Asset/XJPackagedAssetSource.h"
#include "Runtime/XJSceneManager.h"
#include "Edit/XJGlfwWindow.h"
#include "Input/XJInput.h"
#include "Render/XJRenderContext.h"
#include "Graphic/XJVulkanDevice.h"
#include "ECS/XJScene.h"
#include <spdlog/spdlog.h>

using namespace XJ;
namespace fs = std::filesystem;

static bool OpenWorld(XJProjectContext& project, XJGlfwWindow& window)
{
    constexpr XJAssetHandle sceneId = 268435457;
    XJSceneManager scenes;
    if (!scenes.LoadScene(sceneId, project.Render))
        return false;

    // 启动示例只推进一帧，验证与 Play 共用的脚本和物理调度。
    constexpr float deltaTime = 1.0f / 60.0f;
    XJInput input;
    input.SetWindow(&window);
    window.PollEvents();
    input.Update(deltaTime);
    scenes.BeginStatisticsFrame(1);
    scenes.PublishScriptInput(input.GetInputState(), true);
    scenes.Update(deltaTime);
    spdlog::info("Opened scene {} with {} runtime entities", sceneId, scenes.GetScene()->GetEntities().size());
    scenes.UnloadScene();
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

        const bool ok = OpenWorld(project, window);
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
