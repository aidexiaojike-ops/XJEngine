# 物理世界与关节

[English](Physics.md) | **简体中文**

[文档首页](README_CN.md) · [Play 调度](PlayLifecycle_CN.md) · [场景持久化](SceneAssets_CN.md)

## 从一扇门看关节怎么工作

打开 [PlayerMove](../Resource/Scenes/PlayerMove.xjscene)，在 Edit 模式选中 `Door`，检查 **Inspector → Physics Joint**。再进入 Play，聚焦 Game Preview，按住 A/D 或左右方向键。门应绕门框转动，角色也会响应同一组按键。

| 检查项 | 示例中的含义 |
| --- | --- |
| A 和 B | A 是动态门板 `Door`，B 是静态门框 `DoorFrame`。只有 Collider 的实体也可提供静态端点。`Not connected` 表示暂不创建关节。 |
| Local anchor A/B | 两个锚点分别处在各自实体的局部空间。系统用含缩放的世界变换换算锚点。门绕中心转时，先检查锚点是否落在门边。 |
| Hinge axis / Reference direction | 两个方向都在 A 的局部空间中定义。示例绕局部 Y 轴旋转。编辑时两个向量都要非零且不能平行。 |
| 角度与力 | Inspector 显示 ±60°，场景保存弧度。[Door.xjs](../Resource/Script/Door.xjs) 在固定更新中沿世界 Z 轴施力。 |

## 保存什么，运行时再计算什么

场景 v5 的 `components.physicsJoint` 保存组件 UUID、另一端的实体 UUID、启用状态、类型、局部锚点和约束参数。加载后由 [XJPhysicsSystem](../Core/Private/Physics/XJPhysicsSystem.cpp) 通过管理器维护实体 UUID 到物理体的映射。两个端点都有有效物理体时，`SyncJoints()` 才能创建约束。两端不能同时为静态体。

- 编辑时删除 B 或它的父节点，指向被删子树的关节会断开。Undo 可恢复连接。若 Play 快照过滤掉停用的 B，断开仅影响运行副本。
- 运行时若物理体失效、目标变化或关节组件被替换，检查约束是否清理并重新绑定。不要跨 Play 会话复用上次取得的 Body ID。
- Fixed 固定相对姿态，Point 使锚点重合，Hinge 允许绕指定轴旋转，Distance 约束锚点间距。Distance 的任一限位填 `-1` 表示采用创建时的锚点距离。显式指定两个非负限位时，下限不能大于上限。

## 沿固定步定位故障

| 现象 | 建议断点或检查项 |
| --- | --- |
| 门板没有碰撞线框 | 在 Game Preview 打开 **Display → Collision wireframe**。检查实体启用状态、Collider 和 `XJPhysicsDescBuilder::BuildBody` 的返回结果。Scene 里的编辑预览无法证明运行时创建成功。 |
| 门板自由下落 | 在 `SyncJoints` 检查两端映射和目标 UUID。确认 B 在运行场景中存在，且两个端点不同。 |
| 关节存在但按键无效 | 先看 `DoorPush.OnFixedUpdate` 的 Horizontal 输入，再看 `PendingCommands` 里的 AddForce 命令和目标是否为动态刚体。 |
| 物理体动了但画面不动 | 检查 `Manager.Step` 的结果、`WriteBackTransforms` 后的运行场景 Transform 和 `FailedWriteBacks`。重建失败时，写回依据仍是管理器中实际存在的物理体类型。 |
| 接触事件缺失 | 检查碰撞层配对、`TakeRawContacts` 和 `ProcessContacts`，再看脚本收件箱。原始接触要在实体映射仍有效时转换为 Enter、Stay、Exit。 |

## 从 ECS 组件到物理世界

1. `XJPhysicsSystem::Impl::SyncStructure` 处理待删除对象，检查组件身份、启用状态和刚体世界缩放。任一轴与上次记录的缩放差值超过 `1e-4` 时，会请求重建。直接修改质量、形状或角色尺寸后，调用 `MarkPhysicsDirty(entity)`。
2. [XJPhysicsDescBuilder](../Core/Private/Physics/XJPhysicsDescBuilder.cpp) 读取组件和世界变换，生成刚体、角色或关节描述。通过 [XJPhysicsBuildResult](../Core/Public/Physics/XJPhysicsCreationTypes.h) 区分跳过、禁用、缺少依赖和配置错误。例如，同一实体同时挂角色控制器和刚体会产生组件冲突。
3. [XJPhysicsManager](../Core/Private/Physics/XJPhysicsManager.cpp) 为每个物理世界分别维护实体映射。创建关节时，它将两个实体 UUID 解析为当前世界的 Body ID。编辑预览创建临时管理器，运行时对象留在 Play 世界中。
4. [XJPhysicsFactory](../Core/Private/Physics/XJPhysicsFactory.cpp) 校验描述后调用 [XJPhysicsWorld](../Core/Public/Physics/XJPhysicsWorld.h)。从下表区分配置问题与后端创建失败。

| 接口 | 输入约束举例 |
| --- | --- |
| `CreateWorld` | 输出指针须为空。候选世界初始化成功后才转交所有权。 |
| `ValidateBody` | 至少一个形状，位姿有限，旋转四元数归一化，缩放各轴非零。动态体质量为正。三角网格和高度场只供静态体使用。 |
| `ValidateCharacter` | 位置有限，角色设置已启用且通过自身校验。 |
| `ValidateJoint` | 输入是解析后的两个有效且不同的 Body ID。铰链方向在这一层须相互正交。 |

验证描述与在后端创建对象是两个步骤。即使描述通过校验，调用方仍需检查创建返回值，再使用输出 ID。

## 重建与延迟删除

- **替换动态体**。先创建候选对象并恢复运动状态。动态体换成动态体时保留线速度和角速度，清零新配置锁定的轴。禁止休眠时强制激活。创建或恢复失败会保留旧体。修正参数后再次标记脏状态以重试。
- **恢复关节**。替换成功才释放旧对象及关联约束。`SyncJoints` 在刚体同步之后执行，即使设置未变，也会为已替换的端点重建约束。
- **在接触回调中删除实体**。回调只登记物理删除请求。下一固定步先清理目标命令、关联关节和对象，再过滤失效的接触记录。断点处看到旧物理体计数时，可继续执行一个固定步再核对。

## 回归检查

在 Debug 构建中，非 MSVC 模式的 GCC 和 Clang 默认使用 `-O2` 编译 Jolt。调试符号和断言仍保留，但单步调试时可能跳行，部分局部变量也可能不可见。需要逐行跟踪 Jolt 时，先运行 `cmake -S . -B build -DXJ_JOLT_OPTIMIZE_DEBUG=OFF`，再运行 `cmake --build build --config Debug`。将选项改回 `ON` 并重新构建即可恢复默认设置。此选项不改变 Core 和 Editor 的编译参数。

```powershell
ctest --test-dir build -C Debug -R 'XJPhysics(Settings|World|System|Serialization|Query|Contact)Tests' --output-on-failure --no-tests=error
```

手动验证时先记录 Door 的初始姿态，运行后把门推到两个限位。Stop 后确认姿态恢复。再在 Edit 中删除 DoorFrame，确认关节断开，执行 Undo 后重新进入 Play 检查连接。使用场景副本操作，避免改动示例资产。
