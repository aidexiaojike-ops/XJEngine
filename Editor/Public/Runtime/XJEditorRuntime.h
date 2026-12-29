#ifndef XJ_EDITOR_RUNTIME_H
#define XJ_EDITOR_RUNTIME_H

#include "Runtime/XJEditorProjectConfig.h"
#include "Diagnostics/XJPerformanceData.h"
#include <functional>
#include <memory>

namespace XJ
{
    struct XJInputState;
    class XJGlfwWindow;
    class XJRenderContext;
    class XJEditorFrameRenderer;
    class XJEditorWorkspace;
    class XJEditorViewportSystem;
    class XJEditorUIHost;
    class XJEditorRenderResources;
    class XJEditorInputBindings;
    class XJEditorFrameRenderer;

    struct XJEditorRuntimeInitInfo
    {
        XJGlfwWindow* Window = nullptr;
        XJRenderContext* RenderContext = nullptr;
        XJEditorProjectConfig Config;
        std::function<uint64_t()> ReadCurrentFrameId;

        std::function<XJCompletedFrameStatistics()> ReadCompletedFrameStatistics;
    };

    class XJEditorRuntime
    {
        public:
            XJEditorRuntime();
            ~XJEditorRuntime();

            XJEditorRuntime(const XJEditorRuntime&) = delete;
            XJEditorRuntime& operator=(const XJEditorRuntime&) = delete;

            bool Init(const XJEditorRuntimeInitInfo& info);

            void BeginUI();
            void Update(float deltaTime, const XJInputState& input);
            void EndUI();
            void Render();

            void Shutdown();

        private:
            void ShutdownUI();
            class Impl;
            std::unique_ptr<Impl> mImpl;
    };
}

#endif