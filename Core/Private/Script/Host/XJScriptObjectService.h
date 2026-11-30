#pragma once
#include "Script/Host/XJEcsScriptEntityService.h"

namespace XJ {
std::shared_ptr<IXJScriptObjectService> MakeScriptObjectService(XJScene& scene,
    std::shared_ptr<XJEcsScriptEntityService> entities, std::shared_ptr<IXJScriptPhysicsService> physics);
}
