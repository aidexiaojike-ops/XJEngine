# Vulkan 资源回收

[English](GPUResourceLifetime.md) | **简体中文**

[文档首页](README_CN.md)

## 创建与首次上传

[XJGPUResourceFactory](../Platform/Private/Graphic/XJGPUResourceFactory.cpp) 在渲染线程创建资源，调用方持有返回的对象。复用由[项目资源管理器](RenderResources_CN.md)处理。包装交换链图像时只借用句柄，不为它分配显存。

| 数据 | 创建和写入路径 |
| --- | --- |
| 静态顶点和索引 | `CreateVertexBuffer` / `CreateIndexBuffer` 要求非空初始数据和非零大小。[缓冲区构造](../Platform/Private/Graphic/XJVulkanBuffer.cpp) 会自动提交上传，无需再复制一次。 |
| 动态顶点和 Uniform Buffer | `CreateDynamicVertexBuffer` / `CreateUniformBuffer` 创建 CPU 可写缓冲区。只更新已经可复用的帧槽，避免覆盖 GPU 正在读取的数据。 |
| 采样纹理 | [XJTexture](../Core/Private/Render/Resource/XJTexture.cpp) 先创建图像和颜色视图，上传成功提交后才将两者写入对象成员。 |

[XJGPUUploadManager](../Platform/Private/Graphic/XJGPUUploadManager.cpp) 先将 CPU 数据复制到暂存缓冲区，再录制和提交命令。成功返回后可以释放源数据。此时 GPU 可能仍在执行复制，命令缓冲区和暂存资源随帧末批次回收。

- `UploadBuffer` 要求目标缓冲区不对主机可见，字节数等于整个缓冲区大小。传输写入后通过屏障保证后续命令可见。
- `UploadTexture` 用于首次上传自有的单采样二维 RGBA8 图像，支持 UNORM 和 SRGB，要求 `TRANSFER_DST` 与 `SAMPLED` 用途。像素必须紧密排列，共 `width × height × 4` 字节。布局按 `UNDEFINED → TRANSFER_DST_OPTIMAL → SHADER_READ_ONLY_OPTIMAL` 转换。不要把它用于已采样图像的局部更新。
- **失败排查**。先核对渲染线程和设备，再查大小、格式和用途。缓冲区工厂遇到非法参数会抛异常，图像创建或上传参数校验失败可分别返回空指针或 false。录制失败时丢弃未提交命令，调用方仍须处理底层异常。

## 所有权和完成点

[项目渲染资源管理器](RenderResources_CN.md)的 `CollectGarbage()` 清理过期弱引用、材质槽和闲置的 CPU 资产定义。这里的设备级 `CollectGarbage()` 查询 GPU 完成进度。即使项目缓存已清空，先前提交的绘制也可能仍在使用底层句柄。

`XJVulkanDevice` 持有 `XJGPUResourceLifetimeManager`。它在设备初始化线程上管理第一条 Graphics Queue 的 Timeline Semaphore。序号只在这个设备实例内有效，设备重建后从零开始。句柄、序号和统计快照都不写入场景或项目配置。

1. Vulkan 包装类通过 `Retire` 移交句柄并将成员置空。自定义回调按值捕获必要的句柄，不能捕获已释放对象的 `this`。所有分配使用默认 Vulkan allocator。
2. 渲染线程保留待释放任务，直到主窗口与所有 ImGui 平台窗口都完成本轮提交。录制中途释放对象也不会立即执行销毁。
3. 有待释放任务时，`SubmitPendingReleases` 在同一条队列上追加一次只发送 Timeline 信号的提交。成功后按销毁阶段转移任务，失败时保留原队列和原序号。空批次不提交。
4. 下一轮 `CollectGarbage` 查询 Timeline。只能回收序号不大于完成值的批次。批次内先移除外部 Descriptor，再销毁 Framebuffer、ImageView、Image 和 Memory。独立的 CPU 帧槽 Fence 仍然控制帧资源复用。

例如，视口缩放时先创建新附件，再交换到原 RenderTarget，保留场景、相机和材质系统。旧 ImGui Descriptor 和附件一起进入批次 101。GPU 完成值为 100 时旧 DrawData 仍可使用它们，完成值达到 101 后才会释放。UI 在新附件首次成功提交后取得新的 Descriptor。

## 添加资源类型

```cpp
auto& lifetime = mDevice->XJGetLifetimeManager();
lifetime.RetireBuffer(mBuffer, mBufferMemory, mAllocationSize);
```

- 只有所有者才能移交句柄。独立内存分配只在释放 VkDeviceMemory 时计入一次 `VkMemoryAllocateInfo::allocationSize`。共享内存由分配器负责计数。Swapchain Image 是借用句柄。
- 阶段排序只适用于同一批次。所有者必须保证依赖对象不会在后续批次继续引用已退役资源。可重用命令缓冲要持有资源直到缓存失效。当前帧命令使用一次性录制。
- 工作线程可以通过 `RetireBuffer`、`Retire` 或 `EnqueueRelease` 移交资源。只有渲染线程可以录制、提交、查询快照及执行回收。关闭设备之前，必须先停止并汇合所有移交资源的工作线程。
- 资源销毁和数据覆盖需要分别同步。写入仍在读取的 Uniform Buffer 或更新仍在使用的 DescriptorSet 时，应使用已完成的帧槽或新版本。离屏 RenderPass 的入口依赖覆盖上一次片元采样和深度写入，出口依赖将颜色写入和布局切换同步到后续 ImGui 片元采样。跨窗口采样不能假设相同像素区域。
- Buffer 和纹理在第一条 Graphics Queue 上异步上传。上传命令提交成功后，命令缓冲区、暂存资源和独立内存交给帧末的同一完成点回收。复制到后续 GPU 读取的可见性由屏障保证。上传函数返回时 CPU 不能假定复制已完成。
- 材质池扩容先分配新池、两组描述符和每帧的 UBO 槽位，成功后一次切换。旧版本通过 Timeline 回收。未来引入独立 Transfer 或 Compute Queue 时，需让 Graphics Queue 等待对应完成点或分别跟踪所有相关队列。

## 窗口和退出

Present 使用按交换链图像复用的 Binary Semaphore。交换链重建保留设备空闲等待。旧交换链由窗口系统单独保存，待旧附件移交、所有平台窗口提交且回收队列排空后销毁。普通离屏 Resize 不走此路径。

主提交失败后放弃本轮命令并进入应用清理，避免重用已获取图像的信号量。设备丢失也进入清理路径，不尝试自动重建设备。退出时先释放视口，再于 ImGui Vulkan 后端和 DescriptorPool 销毁前排空回调，最终释放主渲染目标、交换链、Timeline 和 Device。

## 统计与验证

在 Scene 或 Game 的 Performance stats 中查看设备级快照。两个窗口共享同一份数据。Lag 为已提交与已完成的回收批次数之差。Uploads pending/total 显示尚未回收的上传命令数和累计成功提交数。一个 Buffer 和它的独立内存合为一个回收任务。MiB 仅覆盖等待释放的独立分配。峰值从管理器初始化开始累计。

```powershell
cmake -S . -B build -DXJ_BUILD_TESTS=ON
cmake --build build --target XJEngine XJGPUResourceLifetimeTests XJViewportDisplayTests
$env:VK_LAYER_ENABLES = "VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT"
ctest --test-dir build -R "XJGPUResourceLifetimeTests|XJViewportDisplayTests" --output-on-failure
```

GPU 测试使用独立 Timeline 暂停图形队列，验证录制时释放、两批回收顺序、计数、重复回收和退出清理。安装 Khronos 验证层时会自动启用并检查错误。没有兼容的 Vulkan 1.2 设备时 CTest 显示跳过。

在同一个 PowerShell 会话中启动编辑器以启用同步验证，检查日志中是否出现 `SYNC-HAZARD` 或 `VUID`。集成回归时连续缩放 Scene 和 Game、拖出浮动窗口、最小化并恢复主窗口、切换场景、切换 Play、重建材质管线，然后关闭编辑器。观察是否有 Vulkan 对象仍在使用或无效句柄的报告。停止产生新资源并等待 GPU 跟上后，待回收计数和字节数应回落。管线创建失败时旧管线应保持可用。
