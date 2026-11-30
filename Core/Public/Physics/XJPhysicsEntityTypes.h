#pragma once

#include "ECS/XJUUID.h"
#include <glm/vec3.hpp>
#include <glm/gtc/quaternion.hpp>

namespace XJ
{
     // ---------------- 查询结果 ----------------

    // 一次成功命中的结果。Entity 为 0 表示命中了但无法映射到实体
    // （理论上不该发生，出现说明 BodyToEntity 映射缺失）。
    struct XJPhysicsHit
    {
        XJUUID Entity{0};
        glm::dvec3 Point{0.0};
        glm::dvec3 Normal{0.0};

        double Distance = 0.0;
        bool HasEntity() const{return Entity != XJUUID(0);}
    };

     // ---------------- 接触事件 ----------------

    enum class XJPhysicsContactPhase
    {
        Enter = 0,   // 上一步没有、这一步有
        Stay,        // 上一步有、这一步还有
        Exit         // 上一步有、这一步没有
    };
    // 派发给 ECS / 脚本的接触事件。
    // 语义是"实体对"级别，不是"子形状对"级别：
    // 复合碰撞体的某个子形状分离，只要还有别的子形状接触，就不会产生 Exit。
    struct XJPhysicsContactEvent
    {
        XJPhysicsContactPhase Phase = XJPhysicsContactPhase::Stay;
        XJUUID EntityA{ 0 };
        XJUUID EntityB{ 0 };
        glm::dvec3 Point{ 0.0 };
        glm::dvec3 Normal{ 0.0 };   // A -> B
        bool Sensor = false;
    };

    // ---------------- 脚本/游戏逻辑提交给物理的命令 ----------------

    enum class XJPhysicsCommandType
    {
        Teleport = 0,      // 直接设置位姿
        AddForce,          // 持续力
        AddImpulse,        // 瞬时冲量
        SetLinearVelocity  // 直接设置线速度
    };

    // 命令按 FIFO 执行，同一次 FixedUpdate 内按提交顺序应用。
    // 用 UUID 而不是 ECS 实体句柄：命令可能在队列里等待，
    // 期间实体可能被销毁，UUID 能可靠判定失效。
    struct XJPhysicsCommand
    {
        XJPhysicsCommandType Type = XJPhysicsCommandType::Teleport;
        XJUUID Entity{ 0 };

        glm::dvec3 Vector{ 0.0 };                         // 力 / 冲量 / 速度
        glm::dvec3 Position{ 0.0 };                       // Teleport 目标
        glm::dquat Rotation{ 1.0, 0.0, 0.0, 0.0 };        // Teleport 目标
    };

}
