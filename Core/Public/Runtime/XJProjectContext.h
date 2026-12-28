
#ifndef XJ_PROJECT_CONTEXT_H
#define XJ_PROJECT_CONTEXT_H

#include "Asset/XJAssetManager.h"
#include "Render/Resource/XJRenderResourceManager.h"

namespace XJ
{
    // 每个已打开的项目持有一组服务。先创建注册表，最后销毁注册表。
    class XJProjectContext final
    {
    public:
        explicit XJProjectContext(XJAssetSource source)
            : Assets(Registry, std::move(source)) {}

        XJProjectContext(const XJProjectContext&) = delete;
        XJProjectContext& operator=(const XJProjectContext&) = delete;

        bool InitRender(XJVulkanDevice* device, const std::filesystem::path& shader)
        {
            if (!Assets.IsValid() || Render.IsInitialized()) return false;
            XJRenderResourceContext ctx;
            ctx.Device = device;
            ctx.Registry = &Registry;
            ctx.Assets = &Assets;
            ctx.DefaultShaderPath = shader;
            return Render.Init(ctx);
        }

        // 调用者先释放所有 Scene、Scope、视口与系统，Device 最后销毁。
        void ShutdownRender() { Render.Shutdown(); }

        XJAssetRegistry Registry;
        XJAssetManager Assets;
        XJRenderResourceManager Render;
    };
}

#endif