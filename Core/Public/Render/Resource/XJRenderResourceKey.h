#ifndef XJ_RENDER_RESOURCE_KEY_H
#define XJ_RENDER_RESOURCE_KEY_H

#include "Asset/XJAsset.h"
#include "Graphic/VulkanCommon.h"

#include <compare>
#include <cstdint>
#include <filesystem>

namespace XJ
{
    // 记录从文件加载的资源版本信息。
    //
    // 当前先使用文件路径、修改时间、大小。
    // 后续可以由 XJAssetManager 提供内容版本号。
    struct XJResourceSourceStamp
    {
        std::filesystem::path SourcePath;
        std::filesystem::file_time_type SourceTime{};
        std::uintmax_t SourceSize = 0;
        auto operator<=>(const XJResourceSourceStamp&) const = default;

    };

    // GPU Mesh 的唯一缓存标识。
    struct XJMeshResourceKey
    {
        XJAssetHandle Handle = 0;

        // Model 中第几个 Mesh。
        // 普通内置 Mesh 使用 0。
        uint32_t MeshIndex = 0;

        // 主动失效时递增。
        uint64_t Revision = 0;

        XJResourceSourceStamp Source;

        auto operator<=>(
            const XJMeshResourceKey&) const = default;
    };

    // GPU Texture 创建参数。
    struct XJTextureCreateInfo
    {
        // 第一版保留当前引擎原有的 UNORM 行为。
        VkFormat Format =
            VK_FORMAT_R8G8B8A8_UNORM;

        auto operator<=>(
            const XJTextureCreateInfo&) const = default;
    };

    // GPU Texture 的缓存标识。
    struct XJTextureResourceKey
    {
        XJAssetHandle Handle = 0;

        uint64_t Revision = 0;

        XJTextureCreateInfo CreateInfo;

        auto operator<=>(
            const XJTextureResourceKey&) const = default;
    };


    // Sampler 没有必要依赖资产 Handle。
    //
    // 创建参数相同即可共享。
    struct XJSamplerResourceKey
    {
        VkFilter Filter = VK_FILTER_LINEAR;

        VkSamplerAddressMode AddressMode =
            VK_SAMPLER_ADDRESS_MODE_REPEAT;

        auto operator<=>(
            const XJSamplerResourceKey&) const = default;
    };
}

#endif