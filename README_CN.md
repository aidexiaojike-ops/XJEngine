# XJEngine

<div align="center">

**[English](README.md)** &nbsp;&nbsp;|&nbsp;&nbsp; **简体中文**

</div>

[![License](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![Platform](https://img.shields.io/badge/Platform-Windows-brightgreen)](https://github.com/aidexiaojike-ops/XJEngine)
[![C++](https://img.shields.io/badge/C++-20-blue.svg)](https://en.cppreference.com/w/cpp/20)
[![Vulkan](https://img.shields.io/badge/Renderer-Vulkan-orange.svg)](https://www.vulkan.org/)
[![CMake](https://img.shields.io/badge/CMake-3.28+-yellow.svg)](https://cmake.org/)

XJEngine 是一个基于 Vulkan 和 EnTT 的实验性 C++20 游戏引擎与编辑器，包含 Schema 驱动的材质管线、资产与场景持久化、内置脚本语言和 ImGui 编辑器。

**当前构建路径面向 Windows。** SDK 配置与运行时 DLL 处理依赖 Windows Vulkan SDK 目录布局，Linux 和 macOS 尚不能直接按现有流程构建。Transform Gizmo 已支持**手柄拾取、悬停高亮，以及带事务提交的单轴移动、旋转和缩放拖拽**；平面/自由移动、吸附和操作切换尚未实现。

## 目录

- [核心特性](#核心特性)
- [快速开始](#快速开始)
- [开发文档](Docs/README_CN.md)
- [构建配置](#构建配置)
- [编辑器工作流](#编辑器工作流)
  - [创建与放置 Prefab](Docs/Prefabs_CN.md)
  - [导入与放置 GLB 模型](#导入与放置-glb-模型)
  - [视口渲染模式与线框](#视口渲染模式与线框)
- [引擎架构](#引擎架构)
- [项目结构](#项目结构)
- [API 示例](#api-示例)
- [测试](#测试)
- [性能与诊断](#性能与诊断)
- [当前限制](#当前限制)
- [路线图](#路线图)
- [开发与贡献](#开发与贡献)
- [许可证](#许可证)

## 核心特性

| 领域 | 已实现能力 |
|------|------------|
| **Vulkan 渲染** | Scene/Game 离屏目标、深度缓冲、构建期 GLSL → SPIR-V、Swapchain acquire/present 与窗口尺寸变化处理、GPU 资源延迟回收及实时统计 |
| **ECS 与变换** | EnTT 实体/组件、稳定 UUID 查找、支持父子层级的 Local/World 变换、带校验的四元数/TRS 编辑 |
| **材质与光照** | JSON Shader Schema、SPIR-V 反射、Unlit/Lit Surface 材质、方向光/点光/聚光灯、材质与管线缓存 |
| **资产与场景** | Model、Mesh 与 GPU 资源分层；二进制 glTF（`.glb`）节点层级与共享网格；`.xjmeta` 元数据和 `.xjscene` v5 模型引用 |
| **内置脚本** | `.xjs` 词法/语法/编译管线、字节码验证、执行限制、带类型的值、宿主服务、ECS 生命周期与运行时槽同步 |
| **编辑器面板** | Hierarchy、Inspector、Content Browser、Console、Scene/Game Preview、Docking 与独立 ImGui 窗口 |
| **Local/World 编辑** | Scene 工具栏坐标空间切换、Inspector 数值编辑、拒绝反馈、基于快照的 Undo/Redo |
| **Transform Gizmo 交互** | 九部件 Local/World Gizmo、近似固定屏幕尺寸、手柄拾取、悬停/活动高亮，以及可一次性提交/取消并进入 Undo 的单轴移动、旋转和缩放拖拽 |
| **Scene 辅助显示** | 自适应世界网格、灯光与相机线框、选中 Mesh 轮廓、AABB + 三角形及相机线框拾取、以命中表面点为轨道旋转中心 |
| **视口显示** | Scene/Game Preview 独立选择 FinalScreen 或网格 Wireframe；碰撞线框、性能统计与帧时间曲线分别控制 |
| **Play 模式** | 运行时场景克隆、Play/Pause/Resume/Stop、运行时检查与脚本槽修改，不直接编辑源场景 |
| **物理** | Play 中的 Jolt 模拟；场景持久化刚体、复合碰撞体、角色控制器和关节；Inspector 支持配置固定、铰链、点和距离关节；支持形状编辑、渲染网格碰撞、32 层碰撞矩阵、查询、接触事件与碰撞线框 |
| **诊断** | 基于 spdlog 的 Console、视口性能快照、帧历史与材质上传统计 |

## 快速开始

### 前置要求

- Windows 10/11 x64。Vulkan 加载器和显卡驱动提供的设备 API 均须支持 **Vulkan 1.2 或更高版本**，设备还须支持 `timelineSemaphore`。
- 支持 C++20 的编译器。以下命令推荐使用安装了**“使用 C++ 的桌面开发”**工作负载的 Visual Studio 2022。
- **CMake 3.28 或更新版本**。顶层文件仍声明 3.10，但仓库内的 EnTT 依赖实际要求 3.28。
- Windows Vulkan SDK，或允许 CMake 自动下载 SDK 的网络环境。其他依赖（包括 Jolt Physics 5.7.0）已包含在 `ThirdParty/` 中。

在准备克隆项目的目录打开 PowerShell，执行：

```powershell
git clone https://github.com/aidexiaojike-ops/XJEngine.git
cd XJEngine
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
.\bin\XJEngine.exe
```

如果 `build/` 已使用其他生成器，请沿用该生成器或另选构建目录，不要复用不兼容的 CMake 缓存。Visual Studio 属于多配置生成器，应通过 `--config Release` 选择配置，而非 `CMAKE_BUILD_TYPE`。

首次配置可能下载较大的 Vulkan SDK 安装包，耗时数分钟。SDK 不能替代 GPU 厂商的显卡驱动。

## 构建配置

### Vulkan SDK 解析

[`cmake/SetupVulkanSDK.cmake`](cmake/SetupVulkanSDK.cmake) 按以下顺序查找：

1. `VULKAN_SDK` 环境变量指向的有效 SDK。
2. `ThirdParty/VulkanSDK` 本地缓存，可通过 `XJ_VULKAN_SDK_LOCAL_DIR` 覆盖。
3. 下载并在本地安装 Windows LunarG Vulkan SDK **1.3.283.0**。

解析后的 SDK 必须包含 `Include/vulkan/vulkan.h`、`Lib/vulkan-1.lib`、`Bin/glslc.exe` 和 `Dll/vulkan-1.dll`。离线构建前应先安装完整 SDK，并设置 `VULKAN_SDK` 或本地缓存路径。

| 配置项 | 用途 | 默认值 |
|--------|------|--------|
| `XJ_BUILD_EDITOR` | 构建 Editor、ImGui 和 XJEngine，准备可编辑的默认项目 | `ON` |
| `XJ_JOLT_OPTIMIZE_DEBUG` | 使用非 MSVC 模式的 GCC 或 Clang 时，仅为 Debug 构建中的 Jolt 启用 `-O2`。[逐行调试 Jolt](Docs/Physics_CN.md#回归检查) 时可关闭。 | `ON` |
| `XJ_BUILD_TESTS` | 构建并注册第一方 CTest 测试 | `OFF` |
| `XJ_BUILD_ASSET_EXAMPLES` | 构建 `XJPack`、`XJPackageCheck` 和 `XJGameStartup`，同时开启测试时注册资产包往返测试 | `OFF` |
| `XJ_VULKAN_SDK_LOCAL_DIR` | 本地 Windows SDK 缓存 | `ThirdParty/VulkanSDK` |
| `XJ_VULKAN_SDK_URL` | SDK 安装包/归档下载地址 | Windows SDK 1.3.283.0 安装包 |
| `XJ_VULKAN_DOWNLOAD_TIMEOUT` | 下载超时，单位为秒 | `1800` |

例如，增加下载超时：

```powershell
cmake -S . -B build -DXJ_VULKAN_DOWNLOAD_TIMEOUT=3600
```

`XJ_BUILD_EXAMPLES`、`XJ_ENABLE_VALIDATION` 和 `XJ_USE_IMGUI` **不是**当前项目提供的构建选项。

### 输出与项目路径

下表适用于默认编辑器构建。使用 `-DXJ_BUILD_EDITOR=OFF` 时，可执行文件与运行库输出到构建目录的 `bin/`，跳过编辑器相关测试和默认项目复制。详见[关闭编辑器构建](Docs/AssetPackaging_CN.md#关闭编辑器构建)。

| 路径 | 用途 |
|------|------|
| `bin/XJEngine.exe` | 编辑器可执行文件；Debug 与 Release 共用 `bin/` |
| `Resource/` | 纳入版本管理的项目模板 |
| `Resource/Shader/*.spv` | Shader 构建产物，与源 GLSL 和 Shader 资产同目录 |
| `bin/Resource/` | 默认启动时编辑器读写的项目资产 |
| `bin/Resource/Config/AssetRegistry.json` | 默认项目的资产注册表 |
| `bin/Resource/Scenes/Default.xjscene` | 默认项目的启动场景 |
| `bin/Resource/.xj-project-initialized` | 同步项目模板时使用的源文件哈希记录 |
| `Resource/Config/EditorUI.json` | 编辑器 UI 初始配置的源模板 |
| `Resource/Config/Physics.json` | 项目物理设置，包括世界参数、固定步长、每帧步数上限和碰撞矩阵 |
| `Saved/Config/EditorUI.json` | 用户编辑器面板设置 |
| `Saved/Config/imgui.ini` | 用户窗口停靠布局 |

构建目标 `PrepareDefaultProject` 在 Shader 编译后运行，以 `Resource/` 为模板初始化 `bin/Resource/`。它会复制模板中的新文件；模板更新时，只替换仍与上一版模板一致的副本。首次同步保留目标目录里已有的文件，后续构建也不会覆盖本地修改或镜像删除。请备份在 `bin/Resource/` 中创作的内容，这些修改不会写回仓库模板。

编辑器项目根目录的优先级为：`--project` > `XJ_PROJECT_ROOT` 环境变量 > 可执行文件所在目录。参数应指向**包含 `Resource/` 的目录**，而非 `Resource/` 本身：

```powershell
.\bin\XJEngine.exe --project "E:\Projects\MyXJProject"
```

默认构建把用户 UI 状态放在 `bin/` 同级的 `Saved/Config/`；首次启动优先沿用旧布局，否则读取项目 `Resource/Config/` 中的模板。显式指定的其他项目使用各自的 `Saved/Config/`。

#### 将默认项目中制作的资产纳入版本管理

Git 会忽略 `bin/`。默认启动时保存的脚本、场景和材质都留在 `bin/Resource/`，重新构建不会把它们写回仓库。

1. 在编辑器里保存修改，只把准备共享的资产及其依赖从 `bin/Resource/` 复制到仓库 `Resource/` 下的对应路径。将每个资产与同目录的 `.xjmeta` 一起复制，以保留引用使用的资产句柄。
2. 用 `--project` 指向仓库根目录启动编辑器。在 **Content Browser** 中点击 **Refresh**，重新扫描该项目并保存注册表。打开复制后的场景，确认脚本、材质和模型引用都能正常解析。
3. 提交选定的源资产、对应的 `.xjmeta`，以及 `Resource/Config/AssetRegistry.json` 中的相关变更。不要从 `bin/Resource/` 整份覆盖注册表，因为其中可能包含仅在本机存在的资产。

### 打包并检查示例项目

从仓库根目录执行以下命令。测试将仓库的 `Resource/` 打包为 `.xjpak`，解包到新目录，再验证注册表、六类资产和 CPU 缓存。默认编辑器项目中的 `bin/Resource/` 改动不会自动包含在内。

```powershell
cmake -S . -B build -DXJ_BUILD_EDITOR=ON -DXJ_BUILD_ASSET_EXAMPLES=ON -DXJ_BUILD_TESTS=ON
cmake --build build --config Debug --parallel 8
ctest --test-dir build -C Debug -R '^XJAssetPackageRoundTrip$' --output-on-failure --no-tests=error
```

[资产缓存与打包指南](Docs/AssetPackaging_CN.md) 包含三个工具的命令和格式限制。另行运行 `XJGameStartup` 可验证 Vulkan 初始化、场景加载和一帧脚本与物理更新。示例记录运行时实体数后卸载场景，尚未实现持续游戏循环。

## 编辑器工作流

### 场景与资产编辑

1. 在 **Hierarchy** 中选择实体，或在 **Scene Preview** 中点击场景几何体或相机线框。几何体拾取先进行世界空间 AABB 粗筛，再执行 CPU 射线-三角形检测。
2. 在 **Inspector** 中编辑组件值、材质参数、相机、灯光和脚本槽。Hierarchy 支持创建、删除、重命名与切换实体启用状态。父级停用会影响子级；停用实体不会被克隆到 Play 场景。
3. 在 **Content Browser** 中管理资产。将 Mesh 拖入 Scene Preview 创建单网格实体，将 Model 拖入则创建模型实例。外部文件拖放由导入控制器处理。
4. 场景保存为 `.xjscene`。场景和材质编辑使用基于快照的 Undo/Redo，最多保留 100 条历史。

### 创建与放置 Prefab

1. 在 Edit 模式选中层级根节点。右键单击 **Content Browser** 中的目标文件夹，选择 **Create Asset → Prefab from Selection**。导出沿用 `.xjscene` v5 格式。关节若指向子树外部，需先断开或改选共同父节点。
2. 将 [Player.xjscene](Resource/Prefabs/Player.xjscene) 或其他场景资产拖入 **Scene Preview**，在落点追加副本。双击则打开场景。多根场景会增加一个分组根节点，保留原有相对位置。
3. 每次追加都会生成新的实体、组件和脚本槽 ID，内部关节指向同一副本中的端点。保存后副本独立于模板层级。运行时可在帧间调用 `XJSceneManager::InstantiatePrefab`。参见[操作示例与回滚规则](Docs/Prefabs_CN.md)。

### 导入与放置 GLB 模型

1. 将 `.glb` 导入项目，或放入 `Resource/` 后刷新资产注册表。即使文件位于 `Resource/Mesh/`，Content Browser 也会将它显示为 **Model**。项目自带 Cube、Monkey 和 Plane 示例。
2. 在 Edit 模式下，从 **Content Browser** 把 Model 拖入 **Scene Preview**，编辑器会在落点创建并选中实例根。也可以在已有实体的 **Mesh Renderer** Inspector 中使用 **Select Mesh or Model**，或拖到 **Drop Mesh or Model Here**。
3. 移动、旋转或缩放实例根即可编辑整个模型。点击生成的网格节点会选中实例根，选中轮廓覆盖实例网格。根实体可指定一个供所有子网格共享的引擎材质覆盖。生成节点不出现在可编辑的 Hierarchy 中，不能逐个编辑。
4. 保存并重开场景，或进入 Play，引擎会从引用的 GLB 重建节点层级。[`TestSwitchScene.xjscene`](Resource/Scenes/TestSwitchScene.xjscene) 包含同一模型的多个实例。移动项目资产时，保留 `.glb`、`.xjmeta` 和场景引用的一致性。

从 Content Browser 删除资产时，编辑器会检查当前编辑场景和已注册的保存场景。若存在阻止删除的引用，Console 会列出场景、实体和字段。删除纹理还会检查材质参数（包括 Schema 定义的纹理参数）；无法读取依赖时会阻止删除，而不是视为未使用。

### Local/World 变换编辑

- 点击 Scene 工具栏的 **Local/World** 按钮切换 Gizmo 朝向；Edit 模式下也会切换 Inspector 坐标空间。选中可编辑的运行时实体时仍可切换 Gizmo 朝向，但 Inspector 保持本地坐标。拖动期间禁用切换，切换不修改场景或 Undo 历史。
- Transform 快照使用双精度，按字段提交请求，保留未编辑的本地分量。
- 世界旋转使用归一化四元数独立于缩放合成。世界缩放是非负的**有损缩放**（世界矩阵轴长），不是带符号的本地缩放；世界缩放编辑保留本地反射符号。
- Service 先在临时候选对象上验证，再应用编辑。拒绝时显示对应实体/空间的原因，不修改场景、dirty 标记或 Undo/Redo 历史；无变化编辑同样不创建历史。
- 组件复制粘贴始终使用 **Local TRS**。Play/Pause 中，没有 Rigid Body、Collider 或 Character Controller 的实体可以用 Scene Gizmo 移动、旋转和缩放，也可在 Inspector 修改本地 Transform；灯光强度也可在运行时调整。这些改动只影响运行时克隆，不进入编辑器 Undo/Redo 历史。

### Transform Gizmo 交互

在可编辑场景中选中具有有效 Transform 的实体后，**Scene Preview** 显示统一的九部件 Gizmo：

- 三个移动箭头、三个旋转环和三个缩放方块，按 X/Y/Z 轴着色。
- 原点跟随实体的**世界位置**。**Local** 使用实体的纯世界旋转；**World** 对齐全局 XYZ 轴。物体缩放不会拉伸 Gizmo 几何。
- 根据投影与视口尺寸计算统一的世界尺度，目标为近似 **110 像素的屏幕半径**，而非固定世界尺寸。
- 使用无光照纯色、双面三角形，不启用深度测试或深度写入，因此不会被场景几何体遮挡。
- Play/Pause 中仅为 Transform 可编辑的运行时实体显示；选择、帧或投影输入无效时跳过绘制。Game Preview 不挂载该通道。

编辑选中实体的操作：

1. 选择 **Local** 或 **World**，将鼠标悬停在手柄上，对应部件变为**黄色**。
2. 在手柄上按住**鼠标左键**拖动，活动手柄变为**橙色**。开始时不要按住 Alt 或鼠标右键/中键，以免与相机手势冲突。
3. 松开左键提交。在 Edit 模式，一次拖动最多产生**一条 Undo**，且仅当最终本地姿态变化时标记场景 dirty。中间预览不写入历史或修改 dirty；运行时拖动不写入编辑器历史。
4. 按 **Escape** 取消，恢复原本地 TRS，不新增历史或改变 dirty 标记。应用失焦、弹窗、指针/图像/按钮状态无效、选择/设置失配、父级或层级变化、相机或图像区域变化也会取消。**拖动期间按 Undo/Redo 快捷键会取消本次拖动**，快捷键被消费而不会额外执行历史操作。切换/卸载场景和进入 Play 前同样先取消交互。

各操作的行为：

- **移动**沿单个箭头计算世界空间位置目标。**旋转**沿单个旋转环，以初始姿态为基础、绕 Local 或 World 环轴生成归一化四元数；采样累加**展开后**的角度增量，跨越 ±180° 仍保持连续。**缩放**沿单轴方块拖拽，以拖拽距离映射为正的指数倍率并限制在 `1e-4`–`1e4`，因此缩放不会穿过零；Local 缩放本地轴，World 缩放非负有损世界缩放，并保留本地反射符号。
- 旋转环接近侧视，或移动/缩放轴几乎正对相机时无法启动拖动，请按提示调整视角。临时射线求交失败时保持最后有效结果，松开仍可提交该结果。
- 拖动冻结开始时的相机/投影、所选手柄及其约束，并且始终从起始快照重新计算，而非累加增量。拖动记录完整本地 TRS、世界姿态、最近带 Transform 祖先的矩阵/旋转和结构修订号；一旦不匹配则取消拖动，不会应用过期预览。
- Gizmo 占用输入时阻止场景选择、相机控制和视口资产拖放；占用手势期间产生的普通场景/资产/空间切换请求直接丢弃，不积压到松开后执行，预览进行中禁止保存。若取消时无法恢复原始姿态，编辑器记录警告并标记场景 dirty，而不会把场景当作干净状态。
- 编辑为单手柄、单实体操作。平面/自由移动、多轴手柄、吸附、拖动中数值输入、Move/Rotate/Scale 操作切换和多选编辑尚未实现。

### 世界网格与视口显示

- Scene Preview 绘制自适应 **1/2/5 系列格距**的世界网格，最小 **1 米**，包含 X/Z 坐标标签、刻线、格距说明和边缘淡出。
- 网格启用深度测试但不写深度。布局随相机和视口变化；相机姿态无效时跳过网格，不复用缓存视图。
- 世界网格、灯光与相机线框、选中 Mesh 轮廓和 Transform Gizmo 均为 Scene 专用辅助显示，Game Preview 不包含这些编辑器通道。Hierarchy 可创建空实体或 Camera 实体。

### 视口渲染模式与线框

在 **Scene Preview** 或 **Game Preview** 打开 **Display → Rendering Mode**。两者独立设置，可以在 Scene 检查网格拓扑，同时让 Game 保持着色显示，也可以在 Play 中只切换 Game。切换只影响视口显示，不修改材质、网格资产、场景文件或物理模拟。

| 控件 | 显示内容 | 适用场景 |
|------|----------|----------|
| **FinalScreen**（渲染模式） | 通过 Base 和 Surface 材质系统正常着色 | 检查材质和光照，或恢复默认显示 |
| **Wireframe**（渲染模式） | 用渲染网格的三角形边替代该视口的常规填充绘制，包含内部三角剖分边 | 检查导入网格的拓扑、三角剖分和子网格 |
| **Collision wireframe**（独立复选框） | 显示物理碰撞形状，不是渲染网格；可叠加在以上任一模式上 | 对比碰撞体与模型外形，或在 Play 中查看 Game 里的实时碰撞形状 |

**快速验证：** 打开包含网格的场景，例如 [`SpawnMeshDemo.xjscene`](Resource/Scenes/SpawnMeshDemo.xjscene)。将 Scene 切到 **Wireframe**，Game 保持 **FinalScreen**；Scene 中应能看到三角形边，Game 则仍显示着色结果。要对比碰撞形状，可打开 [`PlayerMove.xjscene`](Resource/Scenes/PlayerMove.xjscene)，在 Game 打开 **Collision wireframe** 后进入 Play。碰撞体的边不一定与模型的边重合。切回 **FinalScreen** 恢复填充绘制；碰撞线框需要单独关闭。

世界网格、选中轮廓、灯光与相机辅助线及 Transform Gizmo 各有独立渲染通道，切换到 Wireframe 后仍可显示。网格线框会对已有深度做测试，但不写深度，也不先绘制填充网格来遮挡背面的线，因此背面边缘可能可见。它用于检查拓扑，不是消隐线框，也不是只显示外轮廓。**BaseColor**、**LinearDepth**、**WorldNormal** 和 **Lighting** 仍处于禁用状态。

### Play 模式与脚本

- Play 将编辑场景克隆为运行时场景；Pause/Resume 控制模拟，Stop 恢复编辑器选择。
- 运行时 Hierarchy/Inspector 读取运行场景快照。可通过运行时请求增删脚本组件/槽、启停与替换脚本；调度器在安全点同步，暂停期间也可处理。
- 脚本输入要求处于 **Playing**，Game 与应用窗口聚焦，且无活动 UI 控件、文本输入或弹窗。按下/释放边沿仅在 Update 可见，重新获得焦点首帧抑制边沿。
- 保存 `.xjs` 后，Content Browser 接收保存结果与编译诊断。磁盘保存成功仍可能存在编译错误，Play 预检会拒绝无效脚本；脚本编辑器仅在收到保存成功响应后清除 dirty 状态。

### 物理配置与示例

- 在 Edit 模式下，通过 Inspector 添加 **Collider**（默认是盒形）。用 **Add Shape** 添加盒、球或胶囊，组成复合碰撞体；每个形状可单独设置偏移和旋转，同一碰撞体共享传感器标记。选择 **Render Mesh** 可用实体的渲染网格生成碰撞形状：静态或运动学刚体使用三角网格，动态刚体使用凸包近似。只有 Collider 时创建静态刚体；添加 **Rigid Body** 后可配置运动类型、质量、阻尼、重力、摩擦、恢复系数、休眠、CCD 和轴向锁。
- 在 Collider 的 **Collision Layer** 中选层，也可保留 **Automatic**。在 **Game Preview → Collision Layers → Project collision matrix** 中设置 32 个层之间是否互相碰撞。对称矩阵保存到 [`Resource/Config/Physics.json`](Resource/Config/Physics.json)，下一次 Play 生效。
- 添加 **Character Controller** 后，可在脚本中调用 `Character.Move` 驱动胶囊角色。角色控制器使用自己的碰撞形状，不能与 Rigid Body 挂在同一个实体上。打开 [`PlayerMove.xjscene`](Resource/Scenes/PlayerMove.xjscene)，进入 Play 并聚焦 **Game Preview**，用 WASD 或方向键移动并推挤动态刚体，参见 [`PlayerPush.xjs`](Resource/Script/PlayerPush.xjs)。
- 刚体、碰撞体、角色控制器和关节均保存到 `.xjscene`。Play 在克隆场景中模拟，默认固定步频为 60 Hz。每步先运行脚本 `OnFixedUpdate`，物理系统再执行排队命令、步进 Jolt、将位姿写回 Transform 并发布接触事件。Stop 时先销毁脚本系统，再释放物理世界。
- 在 Scene 或 Game Preview 的 **Display → Collision wireframe** 中查看碰撞形状。Scene Preview 显示编辑场景的形状；Game Preview 在 Play 时显示实时物理形状。Game Preview 的 **Display → Performance stats** 显示刚体总数、活跃数、角色数及最近一次和峰值固定步耗时。
- 打开 [`SpawnMeshDemo.xjscene`](Resource/Scenes/SpawnMeshDemo.xjscene)，进入 Play，聚焦 **Game Preview** 后点击鼠标左键。[`SpawnMesh.xjs`](Resource/Script/SpawnMesh.xjs) 复制模板实体上直接挂载的 Mesh Renderer 槽，不复制 Model 实例层级，再为生成实体添加动态刚体和盒形碰撞体。可调整 `count`、`interval`、`mass`、`spawnPosition` 与 `halfExtent`。Stop 后丢弃生成的实体。

#### 调整项目物理设置

编辑器启动时从当前项目读取 [Physics.json](Resource/Config/Physics.json)。默认启动使用 `bin/Resource/Config/Physics.json`。手动修改前先关闭编辑器，重启后再进入 Play。场景文件保存各实体的物理组件，同一项目的场景共享下列设置。

| 字段 | 仓库模板与用法 |
| --- | --- |
| `World` | 重力为 `[0, -9.81, 0]`。还可设置物理体、碰撞对和接触约束的容量、临时内存字节数、工作线程数与材质合并规则。 |
| `Simulation` | `FixedDeltaTime` 以秒计，默认约为 1/60。`MaxFixedStepsPerFrame` 默认是 8。脚本与物理共用固定步，超出预算的整步时间会被丢弃。 |
| `Layers` | 模板省略此项时采用默认矩阵。在 Edit 模式修改层配对后，编辑器原子保存整份配置，保存成功才刷新预览。 |

例如，要以 120 Hz 模拟，可将 `Simulation.FixedDeltaTime` 改成 `0.008333333333333333`。保持每帧 8 步时，单帧最多补算约 67 毫秒。若频繁出现 `Fixed update budget exceeded`，先比较帧耗时与物理固定步耗时。

#### 物理关节

1. 在 Edit 模式选择实体 A，打开 **Inspector → Add Component → Physics Joint**。保持 **Enabled** 勾选，从 **Fixed**（固定）、**Hinge**（铰链）、**Point**（点）或 **Distance**（距离）中选择类型，再通过 **Other entity (B)** 指定另一端。两端都必须处于启用状态，并能在 Play 中创建物理体。只有 Collider、没有 Rigid Body 的实体可以作为静态端点，但两端不能同时为静态体。**Not connected** 表示不创建约束，不是固定到世界。
2. 用 **Local anchor A** 和 **Local anchor B** 设置各自实体局部空间内的锚点。运行时使用两端各自的完整世界变换（含缩放）计算锚点的世界坐标。
3. **Hinge** 使用 A 局部空间的 **Hinge axis (A)** 和 **Reference direction (A)**，两者都不能为零，也不能平行。Inspector 的限位以度为单位，要求 `-180° ≤ min ≤ 0° ≤ max ≤ 180°`，且 `min < max`。**Distance** 的两端限位各自接受非负值，或用 `-1` 取约束创建时的锚点间距；两端都填非负值时，最小值不能大于最大值。
4. 保存场景后进入 Play 验证约束。要体验内置示例，打开 [`PlayerMove.xjscene`](Resource/Scenes/PlayerMove.xjscene)，进入 Play 并聚焦 **Game Preview**，按住 **A/D** 或**左右方向键**。[`Door.xjs`](Resource/Script/Door.xjs) 沿世界 Z 轴施力，动态 `Door` 相对静态 `DoorFrame` 绕局部 Y 轴转动，限位为 ±60°。同一组按键也会移动场景里的角色。Stop 会丢弃模拟产生的位姿，回到编辑场景。

## 引擎架构

```text
Application -> Scene / ECS -> Camera and Material Systems
            -> Off-screen Render Targets -> Editor Frame Renderer -> Swapchain

UI View -> Request -> Controller / Service -> ECS or render state
        <- ViewModel snapshots <-----------+

File / extracted package -> XJAssetManager (CPU) -> XJRenderResourceManager -> GPU
```

### ECS、变换与相机

- `XJEntity` 校验场景生命周期 token；Scene 维护 UUID → EnTT 查找索引并拒绝重复 UUID，引擎/编辑器实体使用保留 UUID 区间。
- `XJTransformComponent` 将本地 TRS 私有化，归一化四元数旋转，提供角度制 XYZ 欧拉角接口（`Rx * Ry * Rz`）。带校验的 setter 返回 `XJTransformStatus`，失败写入保持原子性。
- 世界求值检查父链环和非有限数值；以双精度计算后，GPU 与拾取消费端进一步检查 float 可表示性。
- 相机使用世界位置/旋转，本地前方为 `-Z`、上方为 `+Y`。View Matrix 读取不修改 ECS 或轨道参数，Free/Orbit 控制器提交带校验的世界姿态修改。
- 场景写入使用 **v5**，包含模型实例引用；读取支持 v2 至 v5。加载 v2/v3 时仍会迁移旧 yaw/pitch 相机姿态，但能读取旧场景版本不代表能自动把旧的 GLB Mesh 引用转成 Model 实例。
- [XJSceneManager](Core/Private/Runtime/XJSceneManager.cpp) 统一管理 Play 与独立启动的运行场景。`CloneScene` 使用未保存的编辑快照，`LoadScene` 按资产句柄加载。新场景成功启动后才替换原场景。编辑器打开场景则用 `InstantiateInto` 原地重建。详见[运行时场景、脚本与输入](Docs/SceneRuntime_CN.md)。
- `XJEntityFactory` 统一创建空实体或带 Transform 的实体。`XJCameraFactory` 区分新建相机、给已有实体添加相机和按场景文件恢复相机。
- `XJSystemScheduler` 提供事务式 Start/Stop、带逐帧上限的固定步进和延迟运行时修改安全点；`XJInput` 提供键盘/鼠标保持、按下、释放快照与轴向查询。
- 每个应用独立采集 `XJInput`。失焦时清空输入并消费滚轮量，恢复焦点后首帧按当前状态建立基准。已按住的键不会重复触发按下事件。
- 调度器按 `PrePhysics → Physics → PostPhysics → Default` 顺序执行更新，同一阶段内保持注册顺序。创建仍按注册顺序执行，销毁顺序相反。

### 物理

- `XJPhysicsSystem` 负责 ECS 同步，`XJPhysicsManager` 管理每个场景的物理对象，`XJPhysicsFactory` 统一创建。运行时修改质量、形状或角色尺寸后调用 `MarkPhysicsDirty`。系统会在下一固定步自动检测启用状态、刚体世界缩放和关节设置变化。
- [XJPhysicsDescBuilder](Core/Private/Physics/XJPhysicsDescBuilder.cpp) 从组件和世界变换构建描述。[XJPhysicsManager](Core/Private/Physics/XJPhysicsManager.cpp) 管理 UUID 与运行时对象的映射，通过 [XJPhysicsFactory](Core/Private/Physics/XJPhysicsFactory.cpp) 校验并创建对象。编辑预览使用独立的临时世界。
- 重建时先准备新物理体。创建或恢复运动状态失败时保留原对象。动态体替换为动态体时继承速度，锁定轴上的速度分量清零。替换成功后重新绑定关联关节。接触回调中删除实体时，下一固定步清理物理体和过期接触。
- `XJPhysicsQueryService` 提供带层掩码的射线检测、球形扫掠和球形重叠查询。扫掠与射线命中包含实体 UUID、命中点、法线和距离；重叠查询返回去重且排序的 UUID。
- Core 还提供 C++ 凸包、三角网格和高度场形状。`.xjscene` v5 在 `components.physicsJoint` 下保存 `XJPhysicsJointComponent` 的组件 UUID、目标实体 UUID、启用状态、类型、局部锚点、铰链方向和限位。铰链限位以弧度保存。场景校验拒绝非法配置、自引用和丢失的目标，但允许关节未连接。
- 在 Edit 模式删除目标实体或其父节点时，仍然存在且指向该子树的关节会断开，Undo 可以恢复连接。Play 克隆若跳过停用的目标，只会断开运行时副本。Play 中，`XJPhysicsSystem` 在两端物理体就绪后创建 Jolt 约束。端点物理体失效、目标引用变化或关节组件被替换时，系统会清理或重新绑定约束。
- 固定步后按实体对报告 `Enter`、`Stay` 或 `Exit`，并标记是否为传感器接触。复合碰撞体的多个子形状按实体对合并，不分别报告。

### 渲染与材质

- Vulkan 平台层区分 acquire/present 成功、Swapchain 重建与设备丢失状态。Instance 自动选择最高到 Vulkan 1.3 的 API 版本并传给 ImGui；Sampler 使用 RAII 所有权管理。
- `XJBaseMaterialSystem` 使用动态 Uniform Buffer；`XJSurfaceMaterialSystem` 通过缓存的管线运行时绘制 Schema 驱动的 `XJSurfaceMaterialComponent`。
- JSON `.schema` / `.xjshader` 资产定义参数与绑定；验证、跨阶段 SPIR-V 反射和描述符布局构建将资产连接到运行时参数块与纹理绑定。
- `Unlit.schema` 与 `Lit.schema` 共用 Surface 运行时。Lit 支持基础颜色/Albedo 纹理、高光强度、光泽度与方向光/点光/聚光灯前向光照，尚不是完整 PBR 渲染器。
- 共享 `XJFrameUbo`、`XJLightUbo` 提供相机/帧数据及 **1 个方向光、最多 8 个点光和 8 个聚光灯**。灯光持久化类型、启用状态、颜色、强度、范围和锥角。
- 每个渲染目标在录制前构建独立的 [XJRenderWorld](Core/Private/Render/XJRenderWorld.cpp)，供材质系统读取相机、绘制列表和灯光快照。Scene 与 Game 可以使用不同的相机和显示模式。录制结束后释放绘制项持有的资源引用。
- [XJLightSystem](Core/Private/Render/System/XJLightSystem.cpp) 为编辑器保留活动实体上的已关闭灯光，着色只使用启用的灯。方向光取遍历到的最后一盏，点光和聚光灯各取前 8 盏。参见[视口渲染与灯光](Docs/RenderWorld_CN.md)。
- 材质实例 ID 与参数、资源修订号控制各帧槽的上传。描述符池按需扩容，材质工厂可复用已过期的实例槽。

#### 项目级渲染资源与材质作用域

[XJProjectContext](Core/Public/Runtime/XJProjectContext.h) 为每个项目持有注册表、[XJAssetManager](Core/Private/Asset/XJAssetManager.cpp) 和 [XJRenderResourceManager](Core/Private/Render/Resource/XJRenderResourceManager.cpp)。编辑器以 `FromFiles()` 读取只读 CPU 资产，调用 `InitRender` 绑定设备与默认着色器。`XJEditorRenderResources` 向视口转发请求。编辑场景与 Play 共用项目服务，各自使用独立的 [XJMaterialScope](Core/Public/Render/Resource/XJMaterialScope.h)。

| 资源 | 复用条件 |
| --- | --- |
| Mesh / Model | 句柄、源路径、网格索引和项目资产修订号决定复用。文件模式下，资产管理器在查询时检查修改时间和大小。解包模式假设文件保持不变。 |
| Texture / Sampler | 纹理按句柄、修订号和创建格式区分。采样器按过滤方式和寻址模式共享。管理器持有白色、黑色、法线默认纹理和默认采样器。 |
| Surface 材质 | 同一作用域中，相同句柄和修订号复用一个可变实例。空引用使用该作用域的默认材质。非空引用若类型错误或资产缺失，解析失败。 |

网格、纹理和采样器缓存使用弱引用。`InvalidateAsset(handle)` 提升修订号，后续获取会重新解析资源，已有组件仍持有原对象。管理器的 `CollectGarbage()` 清理过期缓存项；Vulkan 句柄的实际销毁由下文的设备时间线控制。

#### GPU 资源生命周期

[XJGPUResourceFactory](Platform/Public/Graphic/XJGPUResourceFactory.h) 在渲染线程创建缓冲区、图像、采样器和帧缓冲。[XJGPUUploadManager](Platform/Private/Graphic/XJGPUUploadManager.cpp) 通过暂存缓冲区提交静态几何和 RGBA8 纹理的首次上传。成功返回后可释放 CPU 源数据，GPU 完成进度由时间线跟踪。详见[上传约束与失败排查](Docs/GPUResourceLifetime_CN.md#创建与首次上传)。

纹理或缓冲区的 C++ 对象析构时，GPU 可能还在执行引用它的绘制命令。设备持有的 [XJGPUResourceLifetimeManager](Platform/Public/Graphic/XJGPUResourceLifetimeManager.h) 会保留 Vulkan 句柄，直到图形队列执行到对应的完成标记。

1. **移交所有权**。工作线程可以将销毁回调加入队列。回调应按值捕获句柄，声明为 `noexcept`，并且不依赖原 C++ 对象。上传命令缓冲区只有在提交成功后才由管理器接管。
2. **标记回收批次**。[XJEditorFrameRenderer](Editor/Private/Render/XJEditorFrameRenderer.cpp) 更新完 ImGui 平台窗口后调用 `SubmitPendingReleases()`。每个非空批次都向图形队列提交一个新的时间线信号量值。
3. **回收已完成的批次**。后续帧开始时，`CollectGarbage()` 非阻塞查询时间线。渲染线程依次处理已完成的批次。同一批次内先销毁帧缓冲，再销毁图像视图和图像，图像与缓冲区都先于各自的显存释放。

呈现操作单独同步。[XJRenderer](Core/Private/Render/XJRenderer.cpp) 重新获取同一张交换链图像后才复用它的呈现信号量。仅凭图形提交的 Fence 无法确认呈现队列已消费信号。重建交换链和退出时仍可能等待设备空闲。

#### 网格线框渲染流程

1. Display 菜单提交视口请求；[`XJEditorViewportDisplayController`](Editor/Private/Controllers/XJEditorViewportDisplayController.cpp) 校验目标能力，再通过 `XJRenderViewOptions` 应用模式。Scene 和 Game 各自声明对 Wireframe 的支持。
2. Base 和 Surface 系统跳过线框目标的填充绘制。[XJMeshWireframeMaterialSystem](Editor/Private/Render/System/XJMeshWireframeMaterialSystem.cpp) 从当前目标的两份绘制列表中读取网格、子网格索引和世界矩阵。线框提取允许材质为空，因此即使材质无效，仍可能看到网格边。
3. 某个源网格在视口首次绘制时，从 CPU 顶点位置和三角形索引生成线段索引。跳过两个端点索引相同的边，并在**同一子网格内**对无向边去重；不跨子网格去重，也不合并位置相同但索引不同的顶点。线框系统缓存生成的网格，但不会延长源网格的生命周期。
4. [`XJEditorLineMaterialSystem`](Editor/Private/Render/System/XJEditorLineMaterialSystem.cpp) 为网格边和 Scene 的灯光/相机辅助线提供共用的 Vulkan `LINE_LIST` 管线，复用 `EditorLightGizmo` Shader，并通过 Push Constants 传入每次绘制的 MVP 和颜色。线框不通过 `LINE` 多边形光栅化，也不依赖 `fillModeNonSolid`。

### 资产与编辑器所有权

- Asset 保存 CPU 数据，Factory 创建 GPU 网格、纹理与材质；`.xjmeta` 旁置文件保留资产句柄/类型/导入器信息，注册表隔离持久化句柄与运行时生成句柄。
- [`XJModelAsset`](Core/Public/Asset/XJModelAsset.h) 保存父节点关系、节点本地 TRS、共享 Mesh 和模型空间包围盒。导入选用 GLB 的默认场景，未指定默认场景时选第一个。每个网格保留三角形 primitive 范围及 CPU 顶点位置和索引，供拾取与 Wireframe 使用。引用同一源网格的多个节点复用导入后的数据。
- `XJJsonIO` 提供共享 JSON 读取与原子写入；场景序列化器和实例化器负责 `.xjscene` 资产与 ECS 层级之间的转换。
- `Src/main.cpp` 创建 `XJEditorApplication`；`XJEditorRuntime` 管理工作区、Play Controller、视口系统、帧渲染、输入绑定与 UI Host。
- View 读取 ViewModel 并提交请求/输入快照，Controller/Service 应用修改；`XJEditorTransformToolsController` 发布空间设置与 `XJEditorTransformGizmoViewModel`，Gizmo 渲染系统消费显示快照，并发布实际绘制的 `XJGizmoRenderedFrame` 供交互使用。
- `XJGizmoInteractionController` 在使用绘制帧前验证 epoch、实体、空间和设置修订号，再构建对应操作约束。CPU 拾取按绘制倒序检测双面三角形，精确命中优先，并以邻近像素采样辅助细手柄命中。移动使用冻结的轴与拖动平面，旋转累加展开后的绕轴环角度，缩放将轴向距离映射为正指数倍率。所有目标经 Scene Controller/Service 的带校验 `XJGizmoTransformSnapshot` 预览应用：应用前复核实体、结构修订号和父级姿态，再写入本地或世界 TRS，每次拖动统一提交或回滚。
- `XJViewportRenderSurface` 管理离屏渲染目标与 resize 时的延迟描述符释放；`XJEditorLog` 将 spdlog 桥接为按修订号更新的 Console 快照，并裁剪单行日志绘制范围。

#### 模型持久化契约

- v5 场景保存实例根的 Transform 和 `components.modelInstance`，其中包含组件 UUID、持久化 Model 引用 `asset://7/<handle>` 及可选材质引用。普通 Mesh Renderer 仍使用 Mesh 引用 `asset://1/<handle>`。Model 根不会被扁平化为单个 Mesh Renderer 保存。
- [`XJSceneInstantiator`](Core/Private/Asset/Instantiation/XJSceneInstantiator.cpp) 在加载场景和进入 Play 时准备模型几何并生成 ECS 子节点。生成节点不写入场景快照，也没有持久化身份。需要挂载手动创建的实体时，请以实例根为父节点，而不是以生成节点为父节点。
- 旧项目中把 `.glb` 当作 Mesh 引用的场景，需要通过 Inspector 重新选择 Model，或从 Content Browser 重新创建实例。内置资产的 GLB 元数据与场景引用已同步更新；仅修改场景版本号不会修复指向已改类 GLB 的 `asset://1/...` 引用。

### 内置脚本

- 管线：Lexer → Parser → 语义分析 → 编译器 → 字节码验证器 → Runtime。执行受指令预算、调用深度、类型/溢出检查、故障隔离、堆栈跟踪和重入保护约束。
- `XJScriptValue` 支持 bool/int/float/string、`Vec3` 与 `EntityRef`。向量支持算术、标量乘除、分量写入、复合赋值和前后缀增减。
- `XJScriptSystem` 将调度器回调转交给每个运行场景的 `XJScriptManager`。`XJScriptFactory` 按槽创建独立实例，先初始化字节码默认值，再根据公开字段的稳定 `[[FieldId("...")]]` 应用覆盖值。脚本支持 `OnCreate`、`OnUpdate`、`OnFixedUpdate` 和 `OnDestroy`。
- `XJScriptHostNativeInvoker` 注入实体、Transform、输入、物理与日志服务，携带 Owner/槽/帧/阶段上下文。脚本可通过 `Physics.Raycast` 做射线检测，通过 `Physics.OverlapSphere` 与 `Physics.OverlapEntityAt` 枚举球形重叠结果，并通过 `RigidBody` 提交力、冲量、传送和线速度命令。
- `Physics.ContactEventCount` 和 `Physics.ContactEventAt` 读取脚本所属实体在最近一个固定步收到的接触事件。`ContactEventAt` 返回接触的另一方实体，不返回接触阶段或几何信息。
- `Scene.Spawn`、`Entity.AddComponent`、`MeshRenderer.CopyFrom`、`Collider.SetBox` 和 `RigidBody.SetMass` 支持运行时生成与配置实体。脚本可用 `Input.WasLeftClicked` 读取左键边沿，也可使用槽内的 `Timer.Delay`、`Timer.Repeat`、`Timer.Ready`、`Timer.Cancel`；生成示例使用重复计时器按间隔生成实体。
- Transform API 读写本地位置/欧拉角/缩放并读取世界值；`TrySetWorldPosition`、`TrySetWorldEulerAngles`、`TrySetWorldScale` 报告写入失败且不部分修改状态。支持当前 Owner 或显式 `EntityRef`，`Transform.RotateY` 绕本地 Y 轴旋转。
- `Scene.FindByUUID` 接收十进制或 `0x` 十六进制字符串；`Entity.Self`、`Entity.IsValid`、`Entity.GetUUID` 使用会话隔离句柄并保护失效/跨会话引用，格式有效但未找到实体的 UUID 返回 null。
- 编译、验证与分发共用 Native 签名目录；带类型的值序列化拒绝非有限数值。`EntityRef` 不允许持久化、暴露为 public 字段或保存为非空字节码常量。
- 脚本资产支持编译/缓存；场景保留槽 ID、启用状态、资产引用和字段覆盖。`Log.Info`/`Warn`/`Error` 通过 spdlog 输出，受每槽/全局配额限制。

## 项目结构

```text
XJEngine/
├── Core/                    # ECS、相机、输入、几何、资产、脚本、渲染与物理
│   ├── Public/              # 公共接口
│   └── Private/             # 实现
├── Docs/                    # 中英文开发指南
├── Editor/                  # ImGui 编辑器与 MVVM 应用服务
├── Examples/                # 可选的资产打包、检查和启动工具
│   ├── Public/Controllers/  # 场景、资产、相机、变换与显示控制器
│   ├── Public/Services/     # 场景/资产/显示服务
│   ├── Public/Tools/        # 变换类型、网格布局、Gizmo 几何与交互数学
│   ├── Public/UI/           # ViewModel、请求、面板与视口
│   └── Private/             # Controller、Service、UI 与编辑器渲染系统
├── Platform/                # Vulkan、GLFW、事件与平台封装
├── Src/                     # main.cpp 与 XJEditorApplication
├── Resource/                # 默认项目的初始资产模板
│   ├── Shader/              # GLSL、生成的 SPIR-V、.schema 与 .xjshader
│   ├── Mesh/                # 模型资产
│   ├── Texture/             # 纹理资产
│   ├── Material/            # .xjmat 材质
│   ├── Script/              # .xjs 示例与元数据
│   ├── Scenes/              # .xjscene 场景
│   ├── Prefabs/             # 可拖入场景的 .xjscene 模板
│   └── Config/              # 资产注册表与初始 UI 模板
├── Tests/                   # 第一方 CTest 目标
├── ThirdParty/              # 内置依赖与可选本地 Vulkan SDK 缓存
├── cmake/                   # SDK 配置、Shader 编译与依赖配置
├── bin/                     # 生成的可执行文件与运行时 DLL
├── Saved/                   # 默认项目的本地 UI 设置与窗口布局
└── build/                   # 生成的构建目录
```

## API 示例

以下为集成代码片段，不是独立程序。需要有效场景与已初始化的渲染上下文，并保证 GPU 资源生命周期不超出渲染宿主。应用入口与编辑器生命周期见 [`Src/main.cpp`](Src/main.cpp) 和 [`Src/XJEditorApplication.cpp`](Src/XJEditorApplication.cpp)。

### 创建实体并编辑 Transform

```cpp
auto* entity = scene.CreateEntityWithTransform("Cube");
auto& transform = entity->GetComponent<XJ::XJTransformComponent>();

const auto status = transform.SetLocalTRSEuler(
    glm::dvec3(0.0), glm::dvec3(0.0, 45.0, 0.0), glm::dvec3(1.0));
if (status != XJ::XJTransformStatus::Success)
    spdlog::error("Cube transform could not be applied");
```

### 创建已初始化 Schema 的 Surface 材质

假设 `resources` 是已初始化的 `XJ::XJRenderResourceManager&`，当前在渲染线程，`mesh` 有效，`entity` 尚无 Surface 材质组件。这里用独立作用域给实体设置红色，避免修改场景中其他对象共享的默认材质。

```cpp
XJ::XJMaterialScope scope;
auto material = resources.AcquireDefaultMaterial(scope);

if (material && material->SetParameterValue(
        "BaseColor", glm::vec4(1.0f, 0.0f, 0.0f, 1.0f)))
{
    auto& component = entity->AddComponent<XJ::XJSurfaceMaterialComponent>();
    for (uint32_t submesh = 0; submesh < mesh->GetSubmeshCount(); ++submesh)
        component.AddMesh(mesh, material, submesh);
}
else
{
    spdlog::error("Surface material runtime parameters are unavailable");
}
```

`AcquireDefaultMaterial` 初始化 Unlit 参数布局和回退纹理绑定。已有 `.xjmat` 使用 `resources.AcquireMaterial(handle, scope)`。需要多个对象同步修改时复用同一作用域。组件持有材质后，即使局部作用域销毁，材质也会继续存活。

### 脚本示例

以下是 **`.xjs` 语法**，不是 C++ 编译单元：

```cpp
class Rotate : ScriptBehaviour
{
    public:
        [[FieldId("1000000001")]]
        float speed = 180.0f;

        void OnUpdate(float dt)
        {
            Transform.RotateY(speed * dt);
        }
};
```

[`Resource/Script/`](Resource/Script/) 还提供 `PlayerMove.xjs`（键盘移动）、`MoveTarget.xjs`（UUID 查找与跨实体移动）、`WorldPosition.xjs` / `WorldScale.xjs`（检查世界空间写入结果）和 `Lifecycle.xjs`。

## 测试

在仓库根目录启用测试、构建并运行 CTest：

```powershell
cmake -S . -B build -DXJ_BUILD_TESTS=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

覆盖范围包括：

- 脚本语言、编译器、字节码验证器/运行时、Native 契约、带类型的值、资产编译/加载、序列化与编辑器脚本操作。
- ECS 脚本生命周期、运行时槽同步、延迟销毁、实体会话隔离、宿主 Transform、输入焦点/阶段规则与日志配额。
- 四元数/TRS 数学、父级继承、失败写入原子性、相机控制/只读查询、世界空间灯光/拾取/包围盒与场景 v2/v3 → v4 迁移。
- Local/World 验收行为、字段隔离、反射/有损缩放、拒绝反馈与 Undo/Redo 保留。
- [XJPrefabTests](Tests/Asset/XJPrefabTests.cpp) 覆盖子树导出、重复追加、关节重映射、脚本槽隔离、中途失败回滚与多根场景分组。
- [XJMaterialStateTests](Tests/Render/XJMaterialStateTests.cpp) 验证材质上传、缓存命中、弱引用过期、失效后重新获取、模型网格与纹理键区分，以及采样器创建失败后的重试。
- 渲染回归还覆盖两个视口使用同 UUID 的不同相机、禁用相机后重置快照、灯光数量上限和聚光灯半角换算。编辑器的 `XJTransformIntegrationTests` 验证灯光世界方向和关闭灯光后的图标拾取。
- [XJGPUResourceLifetimeTests](Tests/Render/XJGPUResourceLifetimeTests.cpp) 先阻止 GPU 完成提交，检查资源是否被提前释放，再验证回收顺序、上传命令所有权、多线程入队和退出清理。测试会在可用时启用 Khronos 验证层。缺少合适的 Vulkan 环境时，CTest 将返回码 77 标记为跳过。
- `XJViewportDisplayTests` 验证两个视口收到相同的设备统计快照，并检查 Game 的 Wireframe 请求不会改变 Scene 模式。
- `XJGltfImporterTests` 覆盖 accessor 缓冲区边界与溢出、节点层级和网格共享、变换后的包围盒、循环层级拒绝、内置 GLB 元数据及加载，以及生成节点不写入快照。编辑器测试还覆盖模型渲染器的 Inspector 视图和资产删除前的依赖检查。
- 无需 GPU 的世界网格布局、Transform Gizmo 几何与帧计算：九个唯一手柄、有限且非退化的三角形列表、几何边界、透视尺寸调整与无效视口高度。
- `XJTransformGizmoGeometryTests` 还验证 X 轴手柄拾取、无效帧拒绝与拖拽数学：沿 X 轴移动、重复计算不累积、正对视线轴拒绝、旋转后的 Local X 跟随其世界方向，以及跨越 ±180° 的连续旋转展开。
- `XJGizmoTransactionTests` 在无 GPU 环境下直接驱动 Controller/Service 预览事务：取消完整恢复姿态且不产生历史或 dirty；一次缩放拖动提交只创建一条 Undo，Redo 恢复最终缩放；无变化提交保留原有 Redo 链；World 有损缩放保留本地反射符号；负 World 缩放被拒绝且不写历史。
- `XJOutlineNormalsTests` 验证选中 Mesh 轮廓使用的 CPU 平滑法线生成，包括按位置共享的顶点。
- `XJPhysicsWorldTests` 无需 GPU 直接驱动 `XJPhysicsWorld`：动态盒体落到静态平面后稳定在预期高度、X/Z 不漂移、最终静止并休眠；反复初始化/关闭可正确复用进程级 Jolt 运行时；非法输入（未初始化即创建、重复初始化、零/负步长、零半长、负质量、零平面法线）会被拒绝。
- `XJPhysicsSystemTests` 覆盖物理创建、双世界隔离、重建失败保护、关节重绑、角色切换、延迟销毁和启动回滚。`XJPhysicsSettingsTests` 验证世界参数、固定步和碰撞层的保存与加载。相关回归测试还验证无效步长不会覆盖上次保存的配置、运行期间拒绝更改调度参数，以及接触回调中删除实体后的清理。
- `XJPhysicsSerializationTests` 检查物理组件的保存/加载和不含物理组件的旧场景；`XJSystemSchedulerPhaseTests` 检查阶段顺序与生命周期回滚；`XJPhysicsQueryTests` 覆盖层过滤、扫掠与射线检测、重叠查询和复合碰撞体命中去重；`XJPhysicsContactTests` 覆盖实体对接触状态、传感器和脚本收件箱；`XJScriptSystemTests` 还验证 `SpawnMesh.xjs` 可编译。
- 物理回归还覆盖禁用层对、休眠与唤醒计数、线框采集与清理、角色编辑态线框和角色控制器序列化。Gizmo 回归覆盖不写入编辑器历史的运行时编辑，以及 Undo/Redo 时保留 Scene 相机视角。
- 关节回归包括 `XJPhysicsSerializationTests` 的 v5 场景保存和加载、`XJPhysicsSystemTests` 的运行时重绑和带初始旋转的门铰链，以及 `XJTransformIntegrationTests` 的目标子树删除和撤销。

这些测试不能替代手动 Vulkan 验证或视口视觉检查。预览事务已有 Controller/Service 级覆盖；视口输入占用、取消触发条件和生命周期路径仍需手动集成检查。

**线框画面验收：** 在 Edit 和 Play 中分别切换两个视口，再切回 FinalScreen，并独立开关 Collision wireframe。检查多子网格模型、停用实体和视口尺寸变化：网格边只应出现在选了 Wireframe 的视口中，停用实体不应绘制，切回 FinalScreen 应恢复填充，碰撞线框则只受自己的开关控制。

## 性能与诊断

### 如何读 GPU 回收统计

在 Scene 或 Game 中打开 **Display → Performance stats**。两个视口显示同一份[设备统计快照](Platform/Public/Graphic/XJGPUResourceLifetimeStats.h)，对比时不要重复相加。

| 叠层字段 | 含义 |
| --- | --- |
| GPU done/submitted、lag | 已完成和已提交的回收批次序号。两者之差是尚未完成的批次数。连续多帧都可能没有新批次。 |
| Uploads pending/total | 等待清理的上传命令数和累计成功提交数。 |
| Pending/in flight、Freed last/total | 等待提交标记、等待 GPU 完成的回调数，以及最近一次和累计执行的回调数。 |
| Pending/in flight MiB、Peak、batches | 队列中登记的待释放内存、历史峰值和累计时间线提交次数。内存统计不含仍在使用的资产和队列外的分配。 |

**快速检查**。连续调整视口大小，然后停止拖动，让编辑器继续渲染。观察已完成序号能否追上已提交序号、待释放内存是否回落。历史峰值可以保持不变。如果积压持续增长，检查提交序号是否仍在推进，并在 Console 中查找提交失败或设备丢失的报错。

### 帧与渲染诊断

- 视口叠层显示已完成帧耗时/FPS、脚本 CPU 时间与活动实例数、Draw Call 和材质上传，保留 **128 个帧历史采样**；这些快照不是 GPU 计时或性能保证。
- 已有优化包括 UUID 索引、按修订号刷新 ViewModel/Console、材质/纹理/管线复用、逐 frame slot 上传跟踪与可复用的脚本执行 scratch 存储。
- 每个视口首次使用某个网格的 Wireframe 时，需要在 CPU 上生成边并上传缓冲；后续绘制复用缓存。可用 **Display → Performance stats** 比较同一视图的 Draw Call，但材质绘制减少不代表 GPU 耗时一定下降。
- 看不到网格线时，先确认视口有有效相机，实体已启用，并且 Base/Surface 材质槽引用了带三角形索引的网格。关闭 **Collision wireframe**，切回 **FinalScreen** 确认模型可见。若显示仍异常，查看 Console 和构建生成的 Shader 文件，包括 `EditorLightGizmo.vert.spv` 与 `EditorLightGizmo.frag.spv`。
- 诊断使用 **spdlog** 与编辑器 Console，常规统计采集不依赖逐帧 info/debug 日志。
- 启动或资源失败时先检查 SDK 解析、显卡驱动、项目根目录与生成的 `.spv`；脚本无输入时先检查 Game/应用焦点和 Play 状态。

## 当前限制

- Gizmo 编辑每次拖动仅限一个手柄和一个实体。平面/自由移动、多轴手柄、吸附、拖动中数值输入、Move/Rotate/Scale 操作切换和多选编辑尚未实现。旋转需要旋转环有足够可见度，移动/缩放轴接近正对视线时需要调整视角。缩放倍率始终为正，拖拽缩放不能穿过零或翻转本地反射符号。
- 编辑器仅在 Play 中运行物理模拟。关节在 Edit 模式配置，两端都需要实体对应的物理体。Inspector 不支持直接编辑凸包、三角网格或高度场的原始几何数据。静态平面由底层 C++ 物理世界提供，不是 ECS 碰撞体类型；球形扫掠暂无脚本接口。
- Scene/Game Preview 支持 FinalScreen 和网格 Wireframe。网格线框不会用填充面遮挡背面边缘，也不绘制非三角形图元；BaseColor、LinearDepth、WorldNormal 和 Lighting 视口模式尚未实现。
- Windows SDK/DLL 构建流程仍需针对 Linux/macOS 适配。
- Lit 为基础前向光照；完整 PBR、阴影、后处理和骨骼动画尚未实现。
- Model 导入支持二进制 `.glb` 的静态三角形几何，不计算蒙皮、形态目标或动画，不把 GLB 内嵌材质导入为可编辑的引擎材质，也不支持为生成节点逐个覆盖材质。剪切等无法表示为本地 TRS 的矩阵会被拒绝。物理 **Render Mesh** 和脚本 `MeshRenderer.CopyFrom` 使用实体自身的几何，不合并 Model 根的生成子节点。
- 编辑器仍需读取所选项目的 `Resource/` 目录，暂不支持一键导出项目。可使用[命令行工具 XJPack](Docs/AssetPackaging_CN.md) 将该目录打包为 `.xjpak` 资产包。
- 资源所有权与较大场景行为仍需持续验证，不承诺固定实体数量、加载并发能力或帧率。

## 路线图

以下为状态概览，不是发布时间表：

- [x] 编辑器面板、资产操作、场景持久化与 Undo/Redo
- [x] 带验证的脚本管线、宿主服务与运行时槽同步
- [x] 统一四元数变换、场景 v4 迁移与 Local/World 数值编辑
- [x] 自适应世界网格与 Transform Gizmo 可视化
- [x] Gizmo 手柄拾取/高亮与可提交/取消的 Local/World 单轴移动、旋转和缩放拖拽
- [x] 场景持久化物理组件、Play 中的查询与接触事件、脚本生成刚体
- [x] Inspector 逐项编辑 Collider 形状、项目碰撞矩阵、角色控制器和碰撞诊断
- [x] Scene/Game Preview 独立的网格 Wireframe 模式
- [x] 保留层级的 GLB 模型实例、v5 场景引用和资产删除依赖检查
- [x] Inspector 关节配置、v5 场景保存与可交互的门铰链示例
- [ ] Gizmo 平面/自由移动、吸附、操作切换与多选编辑
- [ ] BaseColor、LinearDepth、WorldNormal 和 Lighting 视口模式
- [ ] PBR、阴影与后处理
- [ ] 动画与更广泛的核心/渲染集成测试
- [x] 可信项目的命令行 `.xjpak` 资产打包、解包验证与独立场景启动示例
- [ ] 在编辑器中一键导出项目
- [ ] 独立游戏主循环和非 Windows 构建支持
- [ ] 持续审查所有权、性能分析与 API 文档

## 开发与贡献

- ECS 组件放在 `Core/Public/ECS/Component/`，实现在 `Core/Private/ECS/Component/`。
- 渲染系统继承 [`XJMaterialSystem`](Core/Public/Render/System/XJMaterialSystem.h)，实现 `OnInit` / `OnRender` / `OnDestroy`，由渲染目标或视口宿主注册。
- 新编辑器 View 仅读取 ViewModel、提交请求；通过 Controller/Service 修改 ECS/渲染状态，并保留已有渲染宿主生命周期接口。
- GLSL 与 Shader 资产放在 `Resource/Shader/`；新增 Shader 文件后重新配置 CMake，刷新构建期 Shader 列表。
- 遵循周边命名与 include guard 风格。诊断日志统一使用 `spdlog::`；需要异常传播时先记录，再抛出标准异常。
- 提交聚焦的 Pull Request，补充相关测试并同步中英文文档；通过 [GitHub Issues](https://github.com/aidexiaojike-ops/XJEngine/issues) 提供复现步骤、构建配置与日志。

依赖包括 GLFW、EnTT、GLM、spdlog、stb_image、tinyobjloader、tinygltf、Dear ImGui、nlohmann/json、SPIRV-Reflect、Jolt Physics 5.7.0 和 Vulkan SDK。Jolt 由 [`cmake/JoltPhysics.cmake`](cmake/JoltPhysics.cmake) 构建为私有静态库并链接到 Core，公开引擎 API 不暴露 Jolt 头文件。感谢这些项目的作者与维护者，内置项目见 `ThirdParty/`。

## 许可证

XJEngine 基于 [MIT 许可证](LICENSE) 开源。任何人均可使用、修改和再分发，包括商业用途，但须按许可证要求保留版权与许可声明。

许可文本：[English（英文原文）](LICENSE) | [简体中文（参考译文）](LICENSE_CN.md)。中文译文仅供参考，如有解释差异，以英文原文为准。

**合法使用提醒（不构成额外许可条件）：** 使用本项目须遵守适用法律。MIT 许可证不使违法犯罪行为合法化，也不免除相应法律责任。使用者应对自身使用行为负责。

第三方依赖各自保留其许可证，项目的 MIT 许可证不替代其授权条款。
