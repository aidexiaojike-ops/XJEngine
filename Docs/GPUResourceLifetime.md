# Vulkan resource retirement

**English** | [简体中文](GPUResourceLifetime_CN.md)

[Documentation](README.md)

## Ownership and completion

The [project render resource manager](RenderResources.md) uses `CollectGarbage()` to prune expired weak references, material slots and unused CPU asset definitions. The device-level `CollectGarbage()` described here checks GPU progress. Previously submitted draws may still use handles after the project cache is empty.

`XJVulkanDevice` owns `XJGPUResourceLifetimeManager`. On the thread that initialized the device, the manager tracks a timeline semaphore on the first graphics queue. Serials are local to the device instance and restart at zero after recreation. Handles, serials and statistics stay out of scenes and project configuration.

1. Vulkan wrappers transfer handles through `Retire` and clear the corresponding members. Custom callbacks capture the required handles by value. Avoid capturing `this` from an object that may already have been destroyed. All allocations use the default Vulkan allocator.
2. The render thread holds pending work until the main window and all ImGui platform windows finish submitting for the current frame. Releasing an object during recording defers its destruction.
3. For a nonempty batch, `SubmitPendingReleases` appends a signal-only submission to the same queue. On success, it moves the tasks into release phases. On failure, the queue of pending tasks and the serial remain unchanged. Empty batches require no submission.
4. On the next pass, `CollectGarbage` queries the timeline. Only batches at or below the completed value are eligible. Within a batch, external descriptors retire before framebuffers, image views, images and memory, in that order. Separate CPU frame-slot fences still govern frame resource reuse.

For example, a viewport resize creates replacement attachments before swapping them into the existing render target. The scene, camera and material systems survive. Suppose the old ImGui descriptor and attachments enter batch 101. At completed value 100, old draw data can still use them. Once the timeline reaches 101, cleanup can proceed. The UI obtains the new descriptor after the first successful submission using the new attachments.

## Add a resource type

```cpp
auto& lifetime = mDevice->XJGetLifetimeManager();
lifetime.RetireBuffer(mBuffer, mBufferMemory, mAllocationSize);
```

- Only owners may transfer handles. Count a dedicated allocation's `VkMemoryAllocateInfo::allocationSize` once, when releasing its VkDeviceMemory. The allocator accounts for shared memory. Swapchain images are borrowed.
- Phase ordering applies within a single batch. Owners must prevent later batches from referencing retired resources. Cached reusable command buffers must retain their dependencies until invalidation. Current frame commands use one-time recording.
- Workers may transfer resources through `RetireBuffer`, `Retire` or `EnqueueRelease`. The render thread alone records, submits, queries snapshots and runs cleanup. Stop and join all workers that transfer resources before device shutdown.
- Synchronize destruction and overwrites separately. When writing a uniform buffer or updating a descriptor set still in use, select a completed frame slot or a fresh version. The offscreen render pass entry dependency covers previous fragment sampling and depth writes. The exit dependency synchronizes color writes and layout transitions with subsequent ImGui fragment sampling. Sampling across windows may access different pixel regions.
- Buffers and textures upload asynchronously on the first graphics queue. After successful submission, the command buffer, staging resources and dedicated allocations share the end-of-frame retirement marker. Barriers make copies visible to later GPU reads. The CPU must still allow for incomplete copies when an upload function returns.
- Material pool growth allocates a new pool, two descriptor sets and per-frame UBO slots before switching versions. The timeline retires the old version. Adding a dedicated transfer or compute queue would require the graphics queue to wait for its completion or separate tracking for every participating queue.

## Windows and shutdown

Present reuses a binary semaphore per swapchain image. Swapchain recreation retains a device-idle wait. The window system keeps old swapchains until old attachments have transferred ownership, all platform windows have submitted and the retirement queue has drained. Ordinary offscreen resize follows a separate path.

If the main submission fails, the application abandons the current commands and enters cleanup to avoid reusing the acquired image's semaphore. Device loss also triggers cleanup without automatic device recreation. Shutdown releases the viewports first and drains callbacks before destroying the ImGui Vulkan backend and descriptor pool. The main render target, swapchain, timeline and device follow.

## Statistics and validation

Open Performance stats in Scene or Game. Both windows share one device snapshot. Lag is the difference between submitted and completed retirement serials. Uploads pending/total counts outstanding upload commands and cumulative successful uploads. A buffer and its dedicated memory count as one cleanup task. MiB includes only dedicated allocations awaiting release. Peaks accumulate from manager initialization.

```powershell
cmake -S . -B build -DXJ_BUILD_TESTS=ON
cmake --build build --target XJEngine XJGPUResourceLifetimeTests XJViewportDisplayTests
$env:VK_LAYER_ENABLES = "VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT"
ctest --test-dir build -R "XJGPUResourceLifetimeTests|XJViewportDisplayTests" --output-on-failure
```

The GPU test uses a separate timeline to stall the graphics queue. It checks retirement during recording, cleanup order across two batches, counters, repeated collection and shutdown. It enables the Khronos validation layer when installed and checks for errors. CTest reports a skip when no compatible Vulkan 1.2 device is available.

Launch the editor from the same PowerShell session for synchronization validation. Check the logs for `SYNC-HAZARD` and `VUID`. Repeatedly resize Scene and Game, detach a floating window, minimize and restore the main window, switch scenes, toggle Play, rebuild material pipelines and exit. Look for reports of objects still in use or invalid handles. Once new allocations stop and the GPU catches up, queued counts and bytes should fall. If pipeline creation fails, the previous pipeline should remain usable.
