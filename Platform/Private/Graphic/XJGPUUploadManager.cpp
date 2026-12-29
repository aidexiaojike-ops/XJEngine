#include "Graphic/XJGPUUploadManager.h"
#include "Graphic/XJGPUResourceFactory.h"
#include "Graphic/XJVulkanBuffer.h"
#include "Graphic/XJVulkanDevice.h"
#include "Graphic/XJVulkanImage.h"

namespace XJ
{
    namespace
    {
        template<typename RecordCopy>
        bool SubmitUpload(XJVulkanDevice* device, const void* data, size_t size, RecordCopy record)
        {
            if (!device || !device->IsValid() || !device->IsOnRenderThread() || !data || !size)
            {
                spdlog::error("GPU upload requires a render-thread device and nonempty data.");
                return false;
            }

            // 暂存缓冲区由 CPU 直接写入。提交后释放引用，底层句柄交给 Timeline 回收。
            auto staging = XJGPUResourceFactory::CreateStagingBuffer(device, size, data);
            VkCommandBuffer command = device->CreateAndBeginOneDefaultCommandBuffer();
            if (!command)
                return false;

            try
            {
                if (!record(command, *staging))
                {
                    device->DiscardDefaultCommandBuffer(command);
                    return false;
                }
            }
            catch (...)
            {
                device->DiscardDefaultCommandBuffer(command);
                throw;
            }

            // Device 接手提交阶段的清理。这里不等待 GPU，也不提前结束当前帧的回收批次。
            device->SubmitAndEndOneDefaultCommandBuffer(command);
            return true;
        }
    }

    bool XJGPUUploadManager::UploadBuffer(XJVulkanBuffer& target, const void* data, size_t size)
    {
        if (!target.mBuffer || target.bHostVisible || size != target.mSize)
        {
            spdlog::error("GPU upload requires a device-local buffer matching the data size.");
            return false;
        }

        return SubmitUpload(target.mDevice, data, size,
            [&](VkCommandBuffer command, XJVulkanBuffer& staging)
            {
                VkBufferCopy copy{};
                copy.size = size;
                vkCmdCopyBuffer(command, staging.XJGetBuffer(), target.mBuffer, 1, &copy);

                // 同一图形队列上的后续绘制或复制命令需要看到传输结果。
                VkBufferMemoryBarrier barrier{};
                barrier.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
                barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
                barrier.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
                barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                barrier.buffer = target.mBuffer;
                barrier.size = size;
                vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT,
                    VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 1, &barrier, 0, nullptr);
                return true;
            });
    }

    bool XJGPUUploadManager::UploadTexture(XJVulkanImage& target, const void* pixels, size_t size)
    {
        const auto extent = target.mExtent;
        const auto format = target.XJGetFormat();
        constexpr VkImageUsageFlags usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        if (!target.IsValid() || !target.bCreateImage || (target.mUsage & usage) != usage ||
            target.mSampleCount != VK_SAMPLE_COUNT_1_BIT || extent.depth != 1 ||
            (format != VK_FORMAT_R8G8B8A8_UNORM && format != VK_FORMAT_R8G8B8A8_SRGB) ||
            size % 4 != 0 || size / 4 != static_cast<uint64_t>(extent.width) * extent.height)
        {
            spdlog::error("GPU upload requires a matching single-sample RGBA8 texture.");
            return false;
        }

        return SubmitUpload(target.mDevice, pixels, size,
            [&](VkCommandBuffer command, XJVulkanBuffer& staging)
            {
                if (!XJVulkanImage::TransitionLayout(command, target.XJGetImage(), format,
                    VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL))
                    return false;

                target.CopyFromBuffer(command, &staging);
                return XJVulkanImage::TransitionLayout(command, target.XJGetImage(), format,
                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            });
    }
}
