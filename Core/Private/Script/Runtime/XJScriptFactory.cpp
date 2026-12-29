#include "Script/Runtime/XJScriptFactory.h"

#include "Asset/Loader/XJScriptAssetLoader.h"
#include "Asset/XJAssetManager.h"
#include "Asset/XJScriptAsset.h"
#include "ECS/Component/XJScriptComponent.h"
#include "Script/Runtime/XJScriptRuntime.h"

#include <algorithm>
#include <iterator>
#include <stdexcept>
#include <utility>

namespace XJ
{
    namespace
    {
        // 场景保存的是稳定字段 ID，脚本字段调整顺序后仍能找到对应的公开字段。
        bool ApplyFieldOverrides(
            XJScriptInstance& instance,
            const XJScriptBytecodeModule& module,
            const XJScriptSlot& slot)
        {
            for (const auto& [fieldId, value] : slot.FieldOverrides)
            {
                const auto field = std::find_if(
                    module.Fields.begin(),
                    module.Fields.end(),
                    [fieldId](const auto& item)
                    {
                        return item.Access == XJScriptAccess::Public &&
                               item.StableId == fieldId &&
                               fieldId != 0;
                    });

                if (field == module.Fields.end())
                    return false;

                const auto index = static_cast<uint32_t>(
                    std::distance(module.Fields.begin(), field));

                if (!instance.SetField(index, value))
                    return false;
            }

            return true;
        }
    }

    XJScriptInstance XJScriptFactory::CreateInstance(
        const XJScriptSlot& source,
        const XJAssetManager* assets,
        XJScriptAssetLoadContext loadContext,
        std::shared_ptr<const XJScriptAsset>& outAsset)
    {
        if (!source.Script.IsValid() || source.Script.Type != XJAssetType::Script)
            throw std::runtime_error("Invalid Script asset reference");

        // 项目使用统一资产缓存，只有注册表的调用方仍可使用预加载缓存。
        const auto handle = source.Script.Handle;
        auto asset = assets ? assets->LoadScript(handle)
                            : XJScriptAssetLoader::LoadScript(handle, loadContext);

        if (!asset || !asset->IsCompiled())
        {
            if (asset && !asset->Diagnostics.empty())
                throw std::runtime_error(asset->Diagnostics.front().Message);

            throw std::runtime_error("Script asset failed to compile");
        }

        // 先按字节码初始化默认值，再应用当前槽位保存的字段值。
        XJScriptInstance instance;
        const auto error = XJScriptRuntime::InitializeInstance(instance, asset->Module);
        if (error)
            throw std::runtime_error(error->Message);

        if (!ApplyFieldOverrides(instance, *asset->Module, source))
            throw std::runtime_error("Script field overrides are invalid");

        outAsset = std::move(asset);
        return instance;
    }
}
