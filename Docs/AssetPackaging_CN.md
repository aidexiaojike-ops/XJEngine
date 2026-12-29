# 资产缓存与打包

[English](AssetPackaging.md) | **简体中文**

[文档首页](README_CN.md) · [项目文件](SceneAssets_CN.md) · [渲染资源](RenderResources_CN.md)

## 构建并验证示例

按 [Windows 构建要求](../README_CN.md#快速开始)准备环境，在仓库根目录打开 PowerShell。两个选项默认都关闭。[三个示例目标](../Examples/CMakeLists.txt) 分别提供入口并链接 Core，构建 XJPack 时还会编译项目着色器。

```powershell
cmake -S . -B build -DXJ_BUILD_EDITOR=ON -DXJ_BUILD_ASSET_EXAMPLES=ON -DXJ_BUILD_TESTS=ON
cmake --build build --config Debug --parallel 8
ctest --test-dir build -C Debug -R '^XJAssetPackageRoundTrip$' --output-on-failure --no-tests=error
```

[往返测试](../Tests/Asset/XJAssetPackageRoundTrip.cmake) 在独立工作目录中运行 XJPack 和 XJPackageCheck。成功后清理该目录，失败时保留现场。该测试不会打开 Vulkan 窗口。构建成功后，运行下面的命令可保留产物并验证独立启动。

```powershell
$work = Join-Path 'build' ('package-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $work | Out-Null
$pak = Join-Path $work 'Game.xjpak'
.\bin\XJPack.exe .\Resource $pak
if ($LASTEXITCODE -ne 0) { throw 'XJPack failed' }
.\bin\XJPackageCheck.exe $pak (Join-Path $work 'Check')
if ($LASTEXITCODE -ne 0) { throw 'XJPackageCheck failed' }
.\bin\XJGameStartup.exe $pak (Join-Path $work 'Startup')
if ($LASTEXITCODE -ne 0) { throw 'XJGameStartup failed' }
```

| 工具 | 如何判断成功 |
| --- | --- |
| [XJPack](../Examples/Private/XJPack.cpp) | 生成新包。输入目录下的**所有普通文件**都会入包，包括未注册文件。分享前先检查临时文件和私人内容。要打包本地编辑器项目，可把输入改为 `bin/Resource`。 |
| [XJPackageCheck](../Examples/Private/XJPackageCheck.cpp) | 解包至 `Check/Resource`，输出 `Package and CPU cache checks passed`。覆盖六类资产读取、缓存复用、依赖失效、失败重试、脚本诊断和注册项移除。 |
| [XJGameStartup](../Examples/Private/XJGameStartup.cpp) | 解包到 `Startup/Resource`，打开 640 × 360 的 GLFW 窗口并初始化 Vulkan。用 `LoadScene` 打开 `268435457`，发布输入并推进 1/60 秒的[运行时更新](SceneRuntime_CN.md)，然后卸载。`Opened scene` 记录更新后的实体数，可能包含模型生成节点或补建的相机，不能直接与源场景的对象数比较。 |

两个读包工具仅在各自进程中切换工作目录，都使用[示例注册表](../Resource/Config/AssetRegistry.json)的固定句柄。换用其他项目时，需同时修改检查工具的样本和启动场景 ID。即使资产包有效，也可能因样本不同而检查失败。

## 关闭编辑器构建

在 MinGW 环境中使用单独的构建目录。关闭 `XJ_BUILD_EDITOR` 后跳过 Editor、ImGui、XJEngine 可执行文件、默认项目复制以及依赖编辑器的测试。Platform 和 Core 仍使用 GLFW 与 Vulkan。

```powershell
cmake -S . -B build/standalone -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Debug -DXJ_BUILD_EDITOR=OFF -DXJ_BUILD_TESTS=ON -DXJ_BUILD_ASSET_EXAMPLES=ON
cmake --build build/standalone --parallel 8
ctest --test-dir build/standalone --output-on-failure --no-tests=error
```

此时把上方三个工具的路径前缀从 `.\bin\` 改成 `.\build\standalone\bin\`。打包输入仍是仓库 `Resource/`，着色器仍输出到 `Resource/Shader/`。若要在包内追加 [Player 模板](Prefabs_CN.md)，请同时打入 `Prefabs/Player.xjscene`、元数据、注册表和依赖资产。

## 项目所有权与修订号

[XJProjectContext](../Core/Public/Runtime/XJProjectContext.h) 持有注册表、CPU 资产管理器和渲染管理器。先加载注册表，再请求资产。只检查 CPU 数据时可跳过 `InitRender`。需要渲染时传入有效设备与 Unlit 着色器路径。关闭前先释放系统、场景、作用域和视口，再调用 `ShutdownRender()`，最后销毁设备。

[资产读取器](../Core/Private/Asset/XJAssetSource.cpp) 提供纹理、材质、网格（内置 TJCube）、模型（GLB）、脚本和场景六类定义。[XJAssetManager](../Core/Private/Asset/XJAssetManager.cpp) 返回共享的只读定义。即使是 const 查询也会填充缓存，应在宿主主线程串行调用。

| 操作 | 可观察的行为 |
| --- | --- |
| `GetRevision(h)` | 句柄不存在时返回零。注册元数据变化会推进修订号。文件模式在查询时还检查源文件是否存在、修改时间和大小。资产包模式假设解包目录保持不变。 |
| `LoadMaterial(h)` | 记录标准贴图槽和纹理参数中的依赖。后续查询发现纹理修订号变化时，材质定义随之失效。当前只追踪一层依赖。 |
| `Invalidate(h)` / `InvalidateAll()` | 清除缓存条目，下次查询分配新修订号。外部已持有的共享引用仍然有效。渲染代码调用 `Render.InvalidateAsset(h)` 还会移除匹配的网格和纹理缓存键。 |
| `TrimUnused()` | 释放仅由缓存持有的定义，保留修订号和依赖记录。`CachedCount()` 统计仍驻留的 CPU 资产定义。 |

读取失败后可以重试。脚本编译失败时仍可能返回带有诊断的资产，进入 Play 前应检查 `IsCompiled()`。若材质未刷新，可在引用的纹理失效前后对比材质修订号，再在同一作用域重新获取。已有组件在重新绑定前仍使用原引用。

## 包格式与失败处理

[XJPAK001](../Core/Private/Asset/XJPackagedAssetSource.cpp) 适用于可信项目。挂载时先解包到磁盘，再复用文件读取器。包内存放原始文件内容，未压缩、加密或签名。

- 八字节格式标识后为小端 32 位文件数。条目按路径排序，每条先写两个小端 32 位长度（路径和内容），再写相对路径字节和文件内容。最多 50,000 个文件，单文件最大 512 MiB，文件内容合计最大 4 GiB。
- 相对路径最多 220 个 ASCII 字节，允许字母、数字、空格、下划线、连字符、点和正斜杠。避免符号链接、Windows 保留设备名、仅大小写不同的重名路径、空路径段以及以点或空格结尾的路径段。
- **Missing registered file** — 检查 `Config/AssetRegistry.json`，包括非空的 `imported` 路径。打包和解包都会校验注册表。内置 TJCube 使用网格 URI。
- **Output already exists / Destination must be a new directory** — 在资源目录外选择新包名，每次解包使用不同且尚不存在的目录。先创建父目录。失败后不要使用残留产物，换新工作目录重试。
