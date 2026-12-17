#include "Services/XJPhysicsSettingsService.h"

#include "Physics/XJPhysicsLayerJson.h"
#include "Asset/Serialization/XJJsonIO.h"

#include <nlohmann/json.hpp>

#include <fstream>
#include <limits>
#include <stdexcept>

#include <spdlog/spdlog.h>

namespace XJ
{
    namespace
    {
        uint32_t ReadUInt(
            const nlohmann::json& object,
            const char* key,
            uint32_t fallback)
        {
            if (!object.contains(key))
                return fallback;

            const auto& value = object.at(key);

            if (!value.is_number_unsigned())
            {
                spdlog::error(
                    "Invalid physics integer setting {}",
                    key);

                throw std::invalid_argument(
                    "Invalid physics integer setting.");
            }

            const auto number = value.get<uint64_t>();

            if (number > UINT32_MAX)
            {
                spdlog::error(
                    "Physics integer setting {} is too large",
                    key);

                throw std::out_of_range(
                    "Physics integer setting is too large.");
            }

            return static_cast<uint32_t>(number);
        }
    }

    XJPhysicsSettings XJPhysicsSettingsService::Load(
        const std::filesystem::path& root)
    {
        const auto path = root / "Config/Physics.json";

        XJPhysicsSettings settings;

        std::ifstream input(path);

        if (!input)
            return settings;

        try
        {
            const auto json =
                nlohmann::json::parse(input);

            if (!json.is_object() ||
                ReadUInt(json, "Version", 0) != XJPhysicsSettings::CurrentVersion ||
                json.value("Backend", std::string{"Jolt"}) != "Jolt")
            {
                spdlog::warn(
                    "Unsupported physics configuration {}",
                    path.string());

                return {};
            }

            const auto& world = json.at("World");

            const auto& gravity = world.at("Gravity");

            if (!gravity.is_array() ||
                gravity.size() != 3)
            {
                spdlog::warn("Invalid physics gravity.");

                return {};
            }

            settings.World.Gravity = {
                gravity.at(0).get<double>(),
                gravity.at(1).get<double>(),
                gravity.at(2).get<double>()
            };

            settings.World.MaxBodies = ReadUInt(
                world,
                "MaxBodies",
                settings.World.MaxBodies);

            settings.World.MaxBodyPairs = ReadUInt(
                world,
                "MaxBodyPairs",
                settings.World.MaxBodyPairs);

            settings.World.MaxContactConstraints = ReadUInt(
                world,
                "MaxContactConstraints",
                settings.World.MaxContactConstraints);

            settings.World.TempAllocatorSize = ReadUInt(
                world,
                "TempAllocatorSize",
                settings.World.TempAllocatorSize);

            settings.World.WorkerThreadCount = ReadUInt(
                world,
                "WorkerThreadCount",
                settings.World.WorkerThreadCount);

            if (settings.World.WorkerThreadCount >
                static_cast<uint32_t>(
                    std::numeric_limits<int>::max()))
            {
                spdlog::warn(
                    "Physics worker count exceeds backend limits.");

                return {};
            }

            const uint32_t combine = ReadUInt(
                world,
                "MaterialCombine",
                0);

            using Combine =
                XJPhysicsWorldConfig::XJPhysicsMaterialCombine;

            if (combine > static_cast<uint32_t>(Combine::Maximum))
            {
                spdlog::warn("Invalid material combine mode.");

                return {};
            }

            settings.World.MaterialCombine =
                static_cast<Combine>(combine);

            const auto& simulation = json.at("Simulation");
            if (!simulation.is_object())
            {
                spdlog::warn("Invalid physics simulation settings.");
                return {};
            }

            settings.FixedDeltaTime = simulation.value(
                "FixedDeltaTime",
                settings.FixedDeltaTime);

            settings.MaxFixedStepsPerFrame = ReadUInt(
                simulation,
                "MaxFixedStepsPerFrame",
                settings.MaxFixedStepsPerFrame);

            if (json.contains("Layers") &&
                !DecodeLayers(
                    json.at("Layers"),
                    settings.World.Layers))
            {
                spdlog::warn(
                    "Invalid physics collision layers.");

                return {};
            }

            if (!settings.IsValid())
            {
                spdlog::warn(
                    "Invalid physics configuration {}",
                    path.string());

                return {};
            }

            return settings;
        }
        catch (const std::exception& exception)
        {
            spdlog::error(
                "Could not load physics configuration {}, error={}",
                path.string(),
                exception.what());

            return {};
        }
    }

    bool XJPhysicsSettingsService::Save(
        const std::filesystem::path& root,
        const XJPhysicsSettings& settings)
    {
        if (!settings.IsValid())
            return false;

        const auto& world = settings.World;

        nlohmann::json json;

        json["Version"] =
            XJPhysicsSettings::CurrentVersion;

        json["Backend"] = "Jolt";

        json["World"] = {
            {
                "Gravity",
                {
                    world.Gravity.x,
                    world.Gravity.y,
                    world.Gravity.z
                }
            },

            {"MaxBodies", world.MaxBodies},

            {"MaxBodyPairs", world.MaxBodyPairs},

            {
                "MaxContactConstraints",
                world.MaxContactConstraints
            },

            {
                "TempAllocatorSize",
                world.TempAllocatorSize
            },

            {
                "WorkerThreadCount",
                world.WorkerThreadCount
            },

            {
                "MaterialCombine",
                static_cast<uint32_t>(world.MaterialCombine)
            }
        };

        json["Simulation"] = {
            {
                "FixedDeltaTime",
                settings.FixedDeltaTime
            },

            {
                "MaxFixedStepsPerFrame",
                settings.MaxFixedStepsPerFrame
            }
        };

        json["Layers"] = EncodeLayers(world.Layers);

        try
        {
            return WriteJsonFileAtomic(root / "Config/Physics.json", json);
        }
        catch (const std::exception& error)
        {
            spdlog::error("Failed to save project physics configuration: {}", error.what());
            return false;
        }
    }
}
