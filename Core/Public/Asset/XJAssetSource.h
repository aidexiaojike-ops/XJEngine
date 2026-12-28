#ifndef XJ_ASSET_SOURCE_H
#define XJ_ASSET_SOURCE_H

#include <functional>
#include <memory>

namespace XJ
{
    struct XJAssetMeta;
    class XJTextureAsset;
    class XJMaterialAsset;
    class XJMeshAsset;
    class XJModelAsset;
    class XJScriptAsset;
    class XJSceneAsset;

    // 定义资产数据的获取方式。
    //
    // Editor 可以从磁盘读取。
    // Game 可以从资源包读取。
    // 测试可以直接提供内存数据。

    struct XJAssetSource
    {
        template<class T>
        using Reader = std::function<std::shared_ptr<T>(const XJAssetMeta&)>;

        Reader<XJTextureAsset> ReadTexture;
        Reader<XJMaterialAsset> ReadMaterial;
        Reader<XJMeshAsset> ReadMesh;
        Reader<XJModelAsset> ReadModel;
        Reader<XJScriptAsset> ReadScript;
        Reader<XJSceneAsset> ReadScene;

        // 文件源在获取时检查时间与大小。内存源和只读发布包用显式版本。
        bool TrackFiles = false;
        bool IsValid() const noexcept { return ReadTexture && ReadMaterial; }
        bool IsComplete() const noexcept
        {
            return IsValid() && ReadMesh && ReadModel && ReadScript && ReadScene;
        }
        static XJAssetSource FromFiles();
    };
}

#endif