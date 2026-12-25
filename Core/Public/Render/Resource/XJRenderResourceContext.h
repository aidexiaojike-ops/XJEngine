#ifndef XJ_RENDER_RESOURCE_CONTEXT_H
#define XJ_RENDER_RESOURCE_CONTEXT_H

#include <filesystem>

namespace XJ
{
    class XJVulkanDevice;
    class XJAssetRegistry;

    // 渲染资源管理器初始化所需要的外部依赖。
    //
    // 这里只保存借用指针，不负责销毁 Device 和 Registry。
    // 它们必须比 RenderResourceManager 活得更久。
    struct XJRenderResourceContext
    {
        // 当前 GPU 设备。
        XJVulkanDevice* Device = nullptr;

        // 当前项目的资产注册表。
        XJAssetRegistry* Registry = nullptr;

        // 默认材质使用的 Shader Asset。
        // 由 Runtime 或 Editor 宿主传入。
        std::filesystem::path DefaultShaderPath = "Resource/Shader/Unlit.xjshader";

        bool IsValid() const noexcept
        {
            return Device != nullptr &&
                   Registry != nullptr &&
                   !DefaultShaderPath.empty();
        }
    };
}

#endif