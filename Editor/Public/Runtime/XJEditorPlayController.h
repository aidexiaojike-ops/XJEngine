#ifndef XJ_EDITOR_PLAY_CONTROLLER_H
#define XJ_EDITOR_PLAY_CONTROLLER_H

#include "Runtime/XJEditorPlayState.h"
#include "Diagnostics/XJPerformanceData.h"
#include "Physics/XJPhysicsSettings.h"
#include "Physics/XJPhysicsDiagnostics.h"

#include <functional>
#include <memory>

namespace XJ
{
    class XJAssetRegistry;
    class XJEntity;
    class XJScene;
    class XJSystem;
    class XJTexture;
    class XJSampler;
    struct XJInputState;

    class XJEditorPlayController
    {
        public:
            using SystemFactory = std::function<std::shared_ptr<XJSystem>(XJScene&)>;

            XJEditorPlayController();
            ~XJEditorPlayController();

            XJEditorPlayController(const XJEditorPlayController&) = delete;
            XJEditorPlayController& operator=(const XJEditorPlayController&) = delete;

            bool Start(
                const XJScene& editorScene,
                XJAssetRegistry& registry,
                const std::shared_ptr<XJTexture>& defaultTexture,
                const std::shared_ptr<XJSampler>& defaultSampler,
                const XJPhysicsSettings& physicsSettings = {});
            XJPhysicsStatistics GetPhysicsStatistics() const;
            void GetPhysicsWire(XJPhysicsDebugFrame& frame) const;
            bool Pause();
            bool Resume();
            void Update(float deltaTime);
            void Stop();

            bool RegisterSystemFactory(SystemFactory factory);
            void ClearSystemFactories();
            void SynchronizeScripts();//同步脚本

            XJEditorPlayState GetState() const;
            XJScene* GetRuntimeScene() const;
            XJEntity* GetRuntimeCamera() const;

            void BeginStatisticsFrame(uint64_t frameId);
            XJScriptStatistics GetScriptStatistics() const;
            void PublishScriptInput(const XJInputState& input, bool enabled);

        private:
            class Impl;
            std::unique_ptr<Impl> mImpl;
    };
}

#endif
