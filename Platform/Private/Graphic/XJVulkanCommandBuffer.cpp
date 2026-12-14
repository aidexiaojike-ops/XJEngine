#include "Graphic/XJVulkanCommandBuffer.h"
#include "Graphic/XJVulkanDevice.h"
#include <stdexcept>

namespace
{
    void RequireRecordingSuccess(VkResult result, const char* operation)
    {
        if (result != VK_SUCCESS)
        {
            spdlog::error("{} failed: {}", operation, vk_result_string(result));
            throw std::runtime_error(operation);
        }
    }
}

namespace XJ
{
    XJVulkanCommandPool::XJVulkanCommandPool(XJVulkanDevice* device, uint32_t queueFamilyIndex) : mDevice(device)
    {
        VkCommandPoolCreateInfo commandPoolCreateInfo{};//命令池创建信息
        commandPoolCreateInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        commandPoolCreateInfo.pNext = nullptr;
        commandPoolCreateInfo.queueFamilyIndex = queueFamilyIndex;//命令池关联的队列族索引
        commandPoolCreateInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;//允许单个命令缓冲区重置

        const VkResult result = vkCreateCommandPool(mDevice->XJGetDevice(), &commandPoolCreateInfo, nullptr, &mCommandPool);
        if (result != VK_SUCCESS)
        {
            spdlog::error("Create command pool failed: {}", vk_result_string(result));
            throw std::runtime_error("vkCreateCommandPool failed");
        }
        spdlog::trace("命令池创建成功: {}", (void*)mCommandPool);
        
    }

    XJVulkanCommandPool::~XJVulkanCommandPool()
    {
        if (mCommandPool != VK_NULL_HANDLE)
            vkDestroyCommandPool(mDevice->XJGetDevice(), mCommandPool, nullptr);
    }

    std::vector<VkCommandBuffer> XJVulkanCommandPool::AllocateCommandBuffer(uint32_t count) const//分配命令缓冲区
    {
        if (!mDevice || !mDevice->IsValid() || mCommandPool == VK_NULL_HANDLE || count == 0)
        {
            spdlog::error("AllocateCommandBuffer failed: invalid device, pool, or count");
            return {};
        }

        spdlog::trace("分配了 {} 个命令缓冲区", count);

        std::lock_guard<std::mutex> lock(mCommandPoolMutex);

        VkCommandBufferAllocateInfo commandBufferAllocateInfo{};
        commandBufferAllocateInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        commandBufferAllocateInfo.pNext = nullptr;
        commandBufferAllocateInfo.commandPool = mCommandPool;
        commandBufferAllocateInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        commandBufferAllocateInfo.commandBufferCount = count;
        //避免 vkAllocateCommandBuffers 失败后返回一堆空句柄
        std::vector<VkCommandBuffer> commandBuffers(count, VK_NULL_HANDLE);

        VkResult result = vkAllocateCommandBuffers(
            mDevice->XJGetDevice(),
            &commandBufferAllocateInfo,
            commandBuffers.data());     

        XJDebug_Log(result);        

        if (result != VK_SUCCESS)
        {
            spdlog::error("AllocateCommandBuffer failed, count={}, result={}", count, static_cast<int>(result));
            return {};
        }

       
        return commandBuffers;
    }//申请commandbuffer
    
    VkCommandBuffer XJVulkanCommandPool::AllocateSingleCommandBuffer() const//分配单个命令缓冲区
    {
        std::vector<VkCommandBuffer> buffers = AllocateCommandBuffer(1);
        return buffers.empty() ? VK_NULL_HANDLE : buffers[0];
    
    }

    void XJVulkanCommandPool::BeginCommandBuffer(VkCommandBuffer commandBuffer)//开始记录命令
    {
        RequireRecordingSuccess(vkResetCommandBuffer(commandBuffer, 0), "vkResetCommandBuffer");

        VkCommandBufferBeginInfo commandBufferBeginInfo{};
        commandBufferBeginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        commandBufferBeginInfo.pNext = nullptr;
        commandBufferBeginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        commandBufferBeginInfo.pInheritanceInfo = nullptr;

        RequireRecordingSuccess(vkBeginCommandBuffer(commandBuffer, &commandBufferBeginInfo), "vkBeginCommandBuffer");

    }
    void XJVulkanCommandPool::EndCommandBuffer(VkCommandBuffer commandBuffer)//结束命令记录
    {
        RequireRecordingSuccess(vkEndCommandBuffer(commandBuffer), "vkEndCommandBuffer");
    }
    
    void XJVulkanCommandPool::FreeCommandBuffer(VkCommandBuffer& commandBuffer) const//释放命令缓冲区
    {
        if (commandBuffer == VK_NULL_HANDLE)
        {
            return;
        }

        std::lock_guard<std::mutex> lock(mCommandPoolMutex);

        vkFreeCommandBuffers(
            mDevice->XJGetDevice(),
            mCommandPool,
            1,
            &commandBuffer);

        commandBuffer = VK_NULL_HANDLE;
    }


}