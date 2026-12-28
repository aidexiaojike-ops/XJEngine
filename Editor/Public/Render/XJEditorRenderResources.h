#ifndef XJ_EDITOR_RENDER_RESOURCES_H
#define XJ_EDITOR_RENDER_RESOURCES_H

#include "Runtime/XJProjectContext.h"

namespace XJ
{
    // 只保留视口使用的接口。注册表、CPU 和 GPU 管理器都由项目持有。
    class XJEditorRenderResources
    {
        public:
            explicit XJEditorRenderResources(XJProjectContext& project) : mProject(project) {}
            bool IsInitialized() const { return mProject.Render.IsInitialized(); }
            XJAssetManager* GetAssetManager() const { return &mProject.Assets; }
            XJRenderResourceManager& GetManager() { return mProject.Render; }
            const XJRenderResourceManager& GetManager() const { return mProject.Render; }
            const auto& GetDefaultTexture() const { return mProject.Render.GetDefaultTexture(); }
            const auto& GetDefaultSampler() const { return mProject.Render.GetDefaultSampler(); }

        private:
            XJProjectContext& mProject;
    };
}

#endif
