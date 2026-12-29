#ifndef XJ_SCENE_INSTANTIATOR_H
#define XJ_SCENE_INSTANTIATOR_H

#include "Asset/XJSceneAsset.h"
#include "Asset/Loader/XJScriptAssetLoader.h"
#include "Render/Resource/XJMaterialScope.h"
#include <memory>
#include <unordered_map>
#include <vector>

namespace XJ
{
    class XJScene;
    class XJEntity;
    class XJAssetRegistry;
    class XJMesh;
    class XJTexture;
    class XJSampler;
    class XJSurfaceMaterial;
    class XJModelAsset;
    class XJRenderResourceManager;

    struct XJPreparedModel//预加载的模型资源，包含模型资产和其 GPU 网格
    {
        std::filesystem::path SourcePath;
        // 文件变化和主动失效都由项目资产管理器生成新版本。
        uint64_t Revision = 0;


        std::shared_ptr<const XJModelAsset> Asset;


        // 保证模型验证和 ECS 创建期间，
        // 对应的 GPU Mesh 不会提前释放。
        std::vector<
            std::shared_ptr<XJMesh>
        > Meshes;
    };


    struct XJSceneInstantiateContext//场景实例化上下文，包含加载场景时需要的各种资源和缓存
    {
        // CPU 资产注册表。
        // 当前脚本、模型等加载逻辑仍然需要。
        XJAssetRegistry* Registry = nullptr;


        // 统一渲染资源管理器。
        XJRenderResourceManager* Resources = nullptr;


        // 当前场景资产引用。
        XJAssetRef SourceScene;


        // 当前场景独立的材质实例作用域。
        XJMaterialScope MaterialScope;


        // 模型准备缓存。
        std::unordered_map<
            XJAssetHandle,
            XJPreparedModel
        > ModelCache;


        // 验证期间临时持有普通 GPU Mesh。
        //
        // 当 Instantiate 成功并由 ECS 接管后清空。
        std::unordered_map<
            XJAssetHandle,
            std::shared_ptr<XJMesh>
        > PreparedMeshes;


        // 场景实例化期间的实体映射。
        std::unordered_map<
            XJUUID,
            XJEntity*
        > EntityMap;


        // 脚本资源缓存。
        std::unordered_map<
            XJAssetHandle,
            XJScriptAssetCacheEntry
        > ScriptCache;


        // 标记实例化是否已经修改目标场景。
        bool TargetSceneModified = false;


        // Play 时需要提前编译脚本。
        bool RequireCompiledScripts = false;

    };

    class XJSceneInstantiator
    {
        public:
            static bool Instantiate(const XJSceneAsset& asset, XJScene& outScene, XJSceneInstantiateContext* context = nullptr);
            static XJEntity* FindInstantiatedEntity(const XJSceneInstantiateContext& ctx, XJUUID id);//根据场景实例化上下文和实体 ID 查找已经实例化的运行时实体
            // 追加模板，不替换当前场景。返回本次新建的根实体。
            static XJEntity* AppendPrefab(XJScene& scene, const XJSceneAsset& asset,
                                          const glm::dvec3& position, const XJSceneInstantiateContext& context);
            static XJEntity* AppendPrefab(XJScene& scene, XJAssetHandle handle,
                                          const glm::dvec3& position, const XJSceneInstantiateContext& context);
            static XJEntity* AppendModelInstance(XJScene& scene, const XJAssetRef& model, const glm::dvec3& position, XJSceneInstantiateContext& context);
            static bool SetModelRenderer(XJScene& scene, XJEntity& root, XJAssetRef model, XJAssetRef material, XJSceneInstantiateContext& context);
            static void RemoveModelRenderer(XJScene& scene, XJEntity& root);
        
        private:
            static bool CreateEntities(const XJSceneAsset& asset, XJScene& scene, XJSceneInstantiateContext& context);
            static bool ValidateAsset(const XJSceneAsset& asset, XJSceneInstantiateContext& context);
            static XJEntity* CreateEntity(const XJSceneEntityData& data, XJScene& scene, XJSceneInstantiateContext& context);//根据场景实体数据创建一个运行时实体，并应用其组件数据
            static void ApplyTransform(const XJSceneEntityData& data, XJEntity& entity);//将场景实体数据中的变换信息应用到运行时实体的变换组件上
            static bool ApplyMeshRenderer(const XJSceneEntityData& data, XJEntity& entity, XJSceneInstantiateContext& context);//   将场景实体数据中的网格渲染信息应用到运行时实体的网格渲染组件上，包括加载网格资源和设置材质
            static bool ApplyHierarchy(const XJSceneAsset& asset, XJSceneInstantiateContext& context);//根据场景资产中的父子关系数据，建立运行时实体之间的层级关系
            static void ApplyLight(const XJSceneEntityData& data, XJEntity& entity);//将场景实体数据中的灯光信息应用到运行时实体的灯光组件上
            static bool ApplyScript(const XJSceneEntityData& data, XJEntity& entity);
            static void ApplyRigidBody(const XJSceneEntityData& data, XJEntity& entity);
            static void ApplyCollider(const XJSceneEntityData& data, XJEntity& entity);
    };
}

#endif
