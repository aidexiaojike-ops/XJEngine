#include "Render/XJEditorRenderResources.h"
#include "Render/XJRenderContext.h"
#include "Asset/XJAssetRegistry.h"

namespace XJ
{
    XJEditorRenderResources::~XJEditorRenderResources()
    {
        Shutdown();
    }


    bool XJEditorRenderResources::Init(
        XJRenderContext& renderContext,
        XJAssetRegistry& registry,
        const std::filesystem::path& defaultShaderPath)
    {
        XJRenderResourceContext context;

        context.Device =
            renderContext.XJGetDevice();

        context.Registry = &registry;

        context.DefaultShaderPath =
            defaultShaderPath;


        return mManager.Init(context);
    }


    void XJEditorRenderResources::Shutdown()
    {
        mManager.Shutdown();
    }
}