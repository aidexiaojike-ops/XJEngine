#ifndef XJ_SCENE_MANAGER_H
#define XJ_SCENE_MANAGER_H

#include "Asset/XJAsset.h"
#include "Diagnostics/XJPerformanceData.h"
#include "Physics/XJPhysicsDiagnostics.h"
#include "Physics/XJPhysicsSettings.h"

#include <glm/vec3.hpp>
#include <functional>
#include <memory>
#include <vector>

namespace XJ
{
    class XJScene;
    class XJSceneAsset;
    class XJEntity;
    class XJSystem;
    class XJRenderResourceManager;
    struct XJSceneInstantiateContext;
    struct XJInputState;

    // 每个运行宿主持有一个管理器。项目资源必须比运行场景活得更久。
    class XJSceneManager final
    {
        public:
            using SystemFactory = std::function<std::shared_ptr<XJSystem>(XJScene&)>;

            XJSceneManager();
            ~XJSceneManager();
            XJSceneManager(const XJSceneManager&) = delete;
            XJSceneManager& operator=(const XJSceneManager&) = delete;

            // 在帧间调用。加载或启动失败时保留当前运行场景。
            [[nodiscard]]
            bool LoadScene(XJAssetHandle handle, XJRenderResourceManager& resources,
                           const XJPhysicsSettings& settings = {});
            [[nodiscard]]
            bool CloneScene(const XJScene& source, XJRenderResourceManager& resources,
                            const XJPhysicsSettings& settings = {});
            XJEntity* InstantiatePrefab(XJAssetHandle handle, const glm::dvec3& position);
            void UnloadScene();

            // 编辑器复用原场景地址。若实例化已修改目标，调用者可用快照回滚。
            [[nodiscard]]
            static bool InstantiateInto(const XJSceneAsset& asset, XJAssetHandle handle,
                                        XJScene& scene, XJSceneInstantiateContext& context);

            XJScene* GetScene() const;
            XJEntity* GetCamera() const;
            bool RegisterSystemFactory(SystemFactory factory);
            void ClearSystemFactories();
            void Update(float deltaTime);
            void SynchronizeScripts();
            void PublishScriptInput(const XJInputState& input, bool enabled);

            void BeginStatisticsFrame(uint64_t frameId);
            XJScriptStatistics GetScriptStatistics() const;
            XJPhysicsStatistics GetPhysicsStatistics() const;
            void GetPhysicsWire(XJPhysicsDebugFrame& frame) const;

        private:
            bool StartScene(const XJSceneAsset& asset, XJAssetHandle handle,
                            XJRenderResourceManager& resources, const XJPhysicsSettings& settings);

            struct Runtime;
            std::unique_ptr<Runtime> mActive;
            std::vector<SystemFactory> mSystemFactories;
            uint64_t mStatisticsFrameId = 0;
            XJScriptStatistics mCachedScriptStatistics;
            bool mBusy = false;
    };
}

#endif
