#ifndef XJ_CHARACTER_CONTROLLER_COMPONENT_H
#define XJ_CHARACTER_CONTROLLER_COMPONENT_H

#include "ECS/XJComponent.h"
#include "Physics/XJCharacterSettings.h"

namespace XJ
{
    // 角色控制器配置。
    //
    // 和 XJRigidBodyComponent 是互斥的：一个实体要么是物理刚体，
    // 要么是角色。两者同时存在会被物理系统拒绝。
    //
    // 角色由 CharacterVirtual 实现：
    //   - 不受力，不被其他刚体推动
    //   - 自己处理斜坡、台阶、贴地
    //   - 由游戏逻辑每帧提交期望速度
    class XJCharacterControllerComponent : public XJComponent, public XJCharacterSettings
    {
        public:
            // 期望移动速度（世界空间，米/秒）。
            // 脚本/游戏逻辑每帧写这个值，物理系统在固定步里消费。
            float DesiredVelocityX = 0.0f;
            float DesiredVelocityY = 0.0f;
            float DesiredVelocityZ = 0.0f;

    };
}

#endif
