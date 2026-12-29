#ifndef XJ_SCRIPT_FACTORY_H
#define XJ_SCRIPT_FACTORY_H

#include <memory>

namespace XJ
{
    class XJAssetManager;
    class XJScriptAsset;
    class XJScriptInstance;
    struct XJScriptAssetLoadContext;
    struct XJScriptSlot;

    // 只创建脚本实例，生命周期回调由 XJScriptSystem 驱动。
    class XJScriptFactory final
    {
        public:
            XJScriptFactory() = delete;

            // 各槽位共享只读资产，实例字段独立。创建成功后才写入 outAsset。
            [[nodiscard]]
            static XJScriptInstance CreateInstance(
                const XJScriptSlot& source,
                const XJAssetManager* assets,
                XJScriptAssetLoadContext loadContext,
                std::shared_ptr<const XJScriptAsset>& outAsset);
    };
}

#endif
