#ifndef XJ_SCRIPT_HOST_NATIVE_INVOKER_H
#define XJ_SCRIPT_HOST_NATIVE_INVOKER_H

#include "Script/Runtime/XJScriptNativeInvoker.h"
#include "Script/Host/XJScriptHostServices.h"

namespace XJ
{
    class XJScriptHostNativeInvoker final
        : public XJScriptNativeInvoker
    {
        public:
            explicit XJScriptHostNativeInvoker(
                XJScriptHostServices services);
            
            std::shared_ptr<const XJScriptNativeCatalogue>
            GetNativeCatalogue() const override;
            
            XJScriptNativeInvokeResult Invoke(
                XJScriptNativeFunctionId functionId,
                std::span<const XJScriptValue> arguments,
                XJScriptNativeContext& context) override;
            
        private:
            XJScriptNativeInvokeResult InvokeTransform(
                int operation,
                bool explicitEntity,
                std::span<const XJScriptValue> arguments,
                XJScriptNativeContext& context);

            // EntityRef -> XJUUID。失败返回 false。
            // 走实体服务做 scope/generation 校验，绝不把句柄位模式当 UUID。
            bool ResolveEntityArgument(const XJScriptValue& value,
                XJUUID& outEntity) const;

            // XJUUID -> EntityRef。UUID 为 0 时返回空引用。
            XJScriptNativeInvokeResult MakeEntityRefResult(XJUUID entity) const;

            XJScriptHostServices mServices;
    };
}

#endif