#include "Services/XJPhysicsSettingsService.h"
#include "ECS/XJUUID.h"

#include <spdlog/spdlog.h>
#include <cstdlib>
#include <filesystem>
#include <string>

int main()
{
    using namespace XJ;
    namespace fs = std::filesystem;
    // 不读写项目本身的 Physics.json。
    const auto root = fs::temp_directory_path() /
        ("XJPhysicsSettings-" + std::to_string(uint64_t(XJUUID{})));
    if (!fs::create_directory(root))
        return EXIT_FAILURE;

    XJPhysicsSettings config;
    config.World.Gravity = {1.0, -3.5, 2.0};
    config.World.MaxBodies = 128;
    config.World.WorkerThreadCount = 2;
    config.FixedDeltaTime = 1.0f / 120.0f;
    config.MaxFixedStepsPerFrame = 3;
    config.World.Layers.Set(1, 31, false);
    const bool saved = XJPhysicsSettingsService::Save(root, config);
    const auto loaded = XJPhysicsSettingsService::Load(root);

    auto invalid = loaded;
    invalid.FixedDeltaTime = 0;
    const bool rejected = !XJPhysicsSettingsService::Save(root, invalid);
    const auto preserved = XJPhysicsSettingsService::Load(root);
    fs::remove(root / "Config/Physics.json");
    fs::remove(root / "Config");
    fs::remove(root);

    if (!saved || !rejected || loaded.World.Gravity != config.World.Gravity ||
        loaded.World.MaxBodies != config.World.MaxBodies ||
        loaded.World.WorkerThreadCount != config.World.WorkerThreadCount ||
        loaded.World.Layers.Rows != config.World.Layers.Rows ||
        loaded.FixedDeltaTime != config.FixedDeltaTime ||
        loaded.MaxFixedStepsPerFrame != config.MaxFixedStepsPerFrame ||
        preserved.FixedDeltaTime != config.FixedDeltaTime)
    {
        spdlog::error("Project physics settings did not survive save/load or rejected update.");
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
