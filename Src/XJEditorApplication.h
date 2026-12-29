#ifndef XJ_EDITOR_APPLICATION_H
#define XJ_EDITOR_APPLICATION_H

#include "XJApplication.h"
#include "Runtime/XJEditorRuntime.h"

namespace XJ
{
    class XJEditorApplication final : public XJApplication
    {
        protected:
            void OnConfiguration(AppSettings* settings) override;
            void OnInit() override;
            void OnBeginFrame() override;
            void OnUpdate(float deltaTime) override;
            void OnEndFrame() override;
            void OnRender() override;
            void OnDestroy() override;

        private:
            // Runtime 必须在 XJApplication 的 RenderContext 销毁前 Shutdown。
            XJEditorRuntime mEditor;
    };
}

#endif