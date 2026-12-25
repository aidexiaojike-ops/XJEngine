#ifndef XJ_EDITOR_RENDER_RESOURCES_H
#define XJ_EDITOR_RENDER_RESOURCES_H

#include "Render/Resource/XJRenderResourceManager.h"

#include <memory>
#include <filesystem>

namespace XJ
{
    class XJRenderContext;
    class XJAssetRegistry;

    // Editor 层的资源管理器封装。
    //
    // 所有真正的 GPU 资源创建和缓存逻辑都位于 Core。
    class XJEditorRenderResources
    {
        public:

            XJEditorRenderResources() = default;

            ~XJEditorRenderResources();


            XJEditorRenderResources(
                const XJEditorRenderResources&) = delete;

            XJEditorRenderResources& operator=(
                const XJEditorRenderResources&) = delete;


            bool Init(
                XJRenderContext& renderContext,
                XJAssetRegistry& registry,
                const std::filesystem::path&
                    defaultShaderPath);


            void Shutdown();


            bool IsInitialized() const
            {
                return mManager.IsInitialized();
            }


            XJRenderResourceManager& GetManager()
            {
                return mManager;
            }

            const XJRenderResourceManager&
                GetManager() const
            {
                return mManager;
            }


            const std::shared_ptr<XJTexture>&
                GetDefaultTexture() const
            {
                return mManager.GetDefaultTexture();
            }


            const std::shared_ptr<XJSampler>&
                GetDefaultSampler() const
            {
                return mManager.GetDefaultSampler();
            }


        private:

            XJRenderResourceManager mManager;
    };
}

#endif