#ifndef XJ_SCENE_ASSET_SERIALIZER_H
#define XJ_SCENE_ASSET_SERIALIZER_H

#include "Asset/XJSceneAsset.h"
#include <filesystem>
#include <memory>

namespace XJ
{
    class XJScene;
    class XJEntity;

    class XJSceneAssetSerializer//.xjscene 文件读写。只负责数据，不创建 ECS entity。
    {
        public:
           
            static bool SaveToFile(const XJSceneAsset& sceneAsset, const std::filesystem::path& path); //将一个 XJSceneAsset（场景资产数据）写入磁盘文件（.xjscene）
            static std::shared_ptr<XJSceneAsset> LoadFromFile(const std::filesystem::path& path); //从磁盘读取 .xjscene 文件，返回一个 XJSceneAsset 对象

            
            static std::shared_ptr<XJSceneAsset> BuildFromScene(const XJScene& scene, bool activeOnly = false);
            
            // 将选中的实体子树保存为可独立加载的场景模板。
            static std::shared_ptr<XJSceneAsset> BuildPrefab(const XJEntity& root);

            static XJSceneEntityData BuildEntityData(const XJEntity& entity);//从 单个运行时实体（XJEntity） 构建 XJSceneEntityData（序列化表示）
    };


}
#endif
