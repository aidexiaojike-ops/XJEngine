#ifndef XJ_GPU_RESOURCE_LIFETIME_MANAGER_H
#define XJ_GPU_RESOURCE_LIFETIME_MANAGER_H

#include "Graphic/VulkanCommon.h"

#include "Graphic/XJGPUResourceLifetimeStats.h"
#include <thread>
#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <list>
#include <mutex>
#include <type_traits>
#include <utility>


namespace XJ
{


     // 同一个回收批次内部的销毁顺序。
    enum class XJGPUReleasePhase : uint8_t
    {
        UploadCommand = 0,
        ExternalDescriptor, // ImGui DescriptorSet

        Pipeline,
        FrameBuffer,

        DescriptorPool,

        ImageView,
        Sampler,

        Image,
        Buffer,

        DeviceMemory,

        PipelineLayout,
        DescriptorSetLayout,

        RenderPass,
        ShaderModule,

        Count,
    };


    class XJGPUResourceLifetimeManager
    {
        public:
            XJGPUResourceLifetimeManager() = default;
            ~XJGPUResourceLifetimeManager();

            XJGPUResourceLifetimeManager(const XJGPUResourceLifetimeManager&) = delete;

            XJGPUResourceLifetimeManager& operator=(const XJGPUResourceLifetimeManager&) = delete;
            // 初始化 Timeline Semaphore。
            VkResult Init(VkDevice device, VkQueue graphicsQueue);
            // 只接收已结束录制的上传命令。提交成功后命令缓冲区归管理器所有。
            VkResult SubmitUpload(VkCommandPool pool, VkCommandBuffer& command);
            // 仅用于缓冲区独占一块分配的情况，一次移交两个句柄。
            void RetireBuffer(VkBuffer& buffer, VkDeviceMemory& memory, VkDeviceSize bytes) noexcept;
            // 在本轮所有图形命令提交完成后调用。
            VkResult SubmitPendingReleases();

            // 非阻塞查询 GPU 完成状态并回收资源。
            VkResult CollectGarbage();

            // 仅用于停止提交后的清理。
            VkResult WaitIdleAndFlush();

            // 在 vkDestroyDevice 之前调用。
            void Shutdown() noexcept;

            bool IsInitialized() const noexcept
            {
                return mTimelineSemaphore != VK_NULL_HANDLE;
            }

            XJGPUSubmissionSerial GetSubmittedSerial() const noexcept
            {
                return mSubmittedSerial;
            }

            XJGPUSubmissionSerial GetCompletedSerial() const noexcept
            {
                return mCompletedSerial;
            }

            XJGPUResourceLifetimeStats GetStatistics() const noexcept;
            // 自定义销毁操作。
            // 要求回调无异常，并且不能依赖已经析构的 C++ 对象。
            template<typename F>
            void EnqueueRelease(XJGPUReleasePhase phase, F&& destroy, uint64_t bytes = 0) noexcept
            {
                using Callback = std::decay_t<F>;

                static_assert(std::is_nothrow_invocable_v<Callback&>, "GPU release callback must be noexcept.");
                const size_t index = static_cast<size_t>(phase);

                if(!IsInitialized() || index >= PhaseCount)
                {
                    spdlog::critical("GPU release failed: invalid lifetime manager or phase.");
                    std::terminate();
                }

                try
                {
                    // 工作线程只移交所有权。队列提交和回调执行始终留在渲染线程。
                    std::lock_guard lock(mPendingMutex);
                    auto& queue = mPendingReleases[index];
                    queue.emplace_back(phase, std::function<void()>(std::forward<F>(destroy)), bytes);

                    ++mPendingCount;
                    if (phase == XJGPUReleasePhase::UploadCommand)
                        ++mStats.PendingUploadCount;
                    mStats.PendingMemoryBytes += bytes;
                    const auto totalBytes = mStats.PendingMemoryBytes + mStats.InFlightMemoryBytes;
                    if (totalBytes > mStats.PeakMemoryBytes)
                        mStats.PeakMemoryBytes = totalBytes;

                    const uint64_t totalCount = mPendingCount + mInFlightCount;
                    if(totalCount > mStats.PeakQueuedCount)
                    {
                        mStats.PeakQueuedCount = totalCount;
                    }
                }
                catch(...)
                {
                    // 析构函数不能传播异常。
                    // 队列分配失败时也不能直接销毁仍可能被 GPU 使用的资源。
                    spdlog::critical(
                        "GPU release queue allocation failed.");

                    std::terminate();
                }
            }

            // 通用 Vulkan 资源销毁接口。
            // 适用于 vkDestroyBuffer、vkDestroyImage、vkFreeMemory 等。
            //
            // 调用后原 handle 自动置空。
            template<auto DestroyFunction, typename THandle>
            void Retire( XJGPUReleasePhase phase, THandle& handle, uint64_t allocationBytes = 0) noexcept
            {
                if (handle == VK_NULL_HANDLE)
                    return;

                const VkDevice device = mDevice;
                const THandle oldHandle = handle;

                EnqueueRelease(
                    phase,
                    [device, oldHandle]() noexcept
                    {
                        DestroyFunction(
                            device,
                            oldHandle,
                            nullptr);
                    }, allocationBytes);

                handle = VK_NULL_HANDLE;
            }

        private:

            static constexpr size_t PhaseCount = static_cast<size_t>(XJGPUReleasePhase::Count);


            struct DeferredRelease
            {
                XJGPUSubmissionSerial RetireSerial = 0;
                XJGPUReleasePhase Phase;
                std::function<void()> Destroy;
                uint64_t Bytes;

                DeferredRelease(
                    XJGPUReleasePhase phase,
                    std::function<void()> destroy, uint64_t bytes)
                    : Phase(phase),
                      Destroy(std::move(destroy)), Bytes(bytes)
                {
                }
            };


            using ReleaseList = std::list<DeferredRelease>;
            void CheckThread() const noexcept;
            void FlushAll() noexcept;
            void ExecuteRelease(DeferredRelease& release) noexcept;
            void ReleaseCompletedBatch(XJGPUSubmissionSerial completed) noexcept;

            std::thread::id mOwnerThread{};
            mutable std::mutex mPendingMutex;

            VkDevice mDevice = VK_NULL_HANDLE;

            VkQueue mGraphicsQueue = VK_NULL_HANDLE;

            VkSemaphore mTimelineSemaphore = VK_NULL_HANDLE;


            XJGPUSubmissionSerial mSubmittedSerial = 0;

            XJGPUSubmissionSerial mCompletedSerial = 0;


            // 未关联提交序号的资源。
            std::array<ReleaseList, PhaseCount> mPendingReleases;


            // 已关联提交序号的资源。
            // 按提交序号从小到大排列。
            ReleaseList mInFlightReleases;


            uint64_t mPendingCount = 0;

            uint64_t mInFlightCount = 0;


            XJGPUResourceLifetimeStats mStats{};

    };
}

#endif
