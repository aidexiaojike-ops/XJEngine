#ifndef XJ_RENDER_RESOURCE_CONTEXT_H
#define XJ_RENDER_RESOURCE_CONTEXT_H

#include "Asset/XJAssetManager.h"

#include <filesystem>

namespace XJ
{
    class XJVulkanDevice;
    class XJAssetRegistry;

    // 渲染资源管理器初始化所需要的外部依赖。
    //
    // Device、Registry 和 Assets 均由宿主持有，渲染层只借用。
    // 它们必须比 RenderResourceManager 活得更久。
    struct XJRenderResourceContext
    {
        // 当前 GPU 设备。
        XJVulkanDevice* Device = nullptr;

        // 当前项目的资产注册表。
        XJAssetRegistry* Registry = nullptr;

        // 借用项目缓存，加载只读定义，并将主动失效通知 CPU 层。
        XJAssetManager* Assets = nullptr;

        // 默认材质使用的 Shader Asset。
        // 由 Runtime 或 Editor 宿主传入。
        std::filesystem::path DefaultShaderPath = "Resource/Shader/Unlit.xjshader";

        bool IsValid() const noexcept
        {
            return Device != nullptr &&
                   Registry != nullptr &&
                   Assets != nullptr &&
                   Assets->IsValid() &&
                   &Assets->GetRegistry() == Registry &&
                   !DefaultShaderPath.empty();
        }
    };
}

#endif
