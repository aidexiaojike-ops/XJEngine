#pragma once
#include "Asset/XJAssetSource.h"
#include <filesystem>

namespace XJ
{
    // 针对可信项目的第一版离线发布格式。先解包，再复用现有路径型加载器。
    class XJPackagedAssetSource
    {
    public:
        // resourceDir 指向 Resource。要求输出文件不存在，且位于资源目录外。
        static bool Pack(const std::filesystem::path& resourceDir,
                         const std::filesystem::path& output);

        // destination 必须是尚不存在的新目录。失败后禁止使用该目录。
        static bool Mount(const std::filesystem::path& archive,
                          const std::filesystem::path& destination);

        // 注册表使用 Mount 的 Resource/Config/AssetRegistry.json。
        static XJAssetSource FromPackage();
    };
}
