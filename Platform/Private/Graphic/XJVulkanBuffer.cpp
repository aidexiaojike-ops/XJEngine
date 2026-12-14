#include "Graphic/XJVulkanBuffer.h"
#include "Graphic/XJVulkanDevice.h"
#include "Graphic/XJVulkanQueue.h"
#include "Graphic/XJVulkanCommandBuffer.h"
#include <stdexcept>

namespace XJ
{
    
    XJVulkanBuffer::XJVulkanBuffer(XJVulkanDevice* device, VkBufferUsageFlags usage, size_t size,const void* data, bool bHostVisible)
                : mDevice(device), mSize(size), bHostVisible(bHostVisible)
    {
       CreateBuffer(usage, data);
    }
    XJVulkanBuffer::~XJVulkanBuffer()
    {
        if (!mDevice || !mDevice->IsValid())
        {
            return;
        }

        mDevice->XJGetLifetimeManager().RetireBuffer(mBuffer, mBufferMemory, mAllocationSize);
    }
    void XJVulkanBuffer::CreateBufferInternal(XJVulkanDevice* device, VkMemoryPropertyFlags memoryPropertyFlags, VkBufferUsageFlags usage, size_t size, VkBuffer* outBuffer, VkDeviceMemory* outBufferMemory, VkDeviceSize* allocationSize)
    {
        VkBufferCreateInfo bufferInfo{};//缓冲区创建信息
        bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        bufferInfo.pNext = nullptr;
        bufferInfo.flags = 0;
        bufferInfo.size = size; //缓冲区大小
        bufferInfo.usage = usage;//缓冲区使用标志
        bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        bufferInfo.queueFamilyIndexCount = 0;
        bufferInfo.pQueueFamilyIndices = nullptr;

        VkResult result = vkCreateBuffer(device->XJGetDevice(), &bufferInfo, nullptr, outBuffer);
        if (result != VK_SUCCESS)
        {
            *outBuffer = VK_NULL_HANDLE;
            spdlog::error("Create buffer failed: {}", vk_result_string(result));
            throw std::runtime_error("vkCreateBuffer failed");
        }

        VkMemoryRequirements memRequirements;
        vkGetBufferMemoryRequirements(device->XJGetDevice(), *outBuffer, &memRequirements);


        //分配内存
        int32_t memoryTypeIndex = device->XJGetMemoryIndex(memoryPropertyFlags, memRequirements.memoryTypeBits);
        if (memoryTypeIndex < 0)
        {
            spdlog::error(
                "创建 Buffer 失败：找不到合适的内存类型，requiredFlags=0x{:X}, memoryTypeBits=0x{:X}",
                memoryPropertyFlags,
                memRequirements.memoryTypeBits);
            
            vkDestroyBuffer(device->XJGetDevice(), *outBuffer, nullptr);
            *outBuffer = VK_NULL_HANDLE;
            *outBufferMemory = VK_NULL_HANDLE;
            
            throw std::runtime_error("XJVulkanBuffer::CreateBufferInternal failed: no suitable memory type");
        }
        VkMemoryAllocateInfo allocInfo{};
        allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocInfo.pNext = nullptr;
        allocInfo.allocationSize = memRequirements.size;
        allocInfo.memoryTypeIndex = static_cast<uint32_t>(memoryTypeIndex);
    
        VkDeviceMemory memory = VK_NULL_HANDLE;
        result = vkAllocateMemory(device->XJGetDevice(), &allocInfo, nullptr, &memory);
        if (result == VK_SUCCESS)
        {
            result = vkBindBufferMemory(device->XJGetDevice(), *outBuffer, memory, 0);
            if (result != VK_SUCCESS)
                vkFreeMemory(device->XJGetDevice(), memory, nullptr);
        }
        if (result != VK_SUCCESS)
        {
            vkDestroyBuffer(device->XJGetDevice(), *outBuffer, nullptr);
            *outBuffer = VK_NULL_HANDLE;
            *outBufferMemory = VK_NULL_HANDLE;
            spdlog::error("Allocate or bind buffer memory failed: {}", vk_result_string(result));
            throw std::runtime_error("Buffer memory allocation failed");
        }
        *outBufferMemory = memory;
        if (allocationSize)
            *allocationSize = allocInfo.allocationSize;
    }

    void XJVulkanBuffer::CopyToBuffer(XJVulkanDevice* device, VkBuffer srcBuffer, VkBuffer dstBuffer, size_t size)
    {
        if (!device || !device->IsValid())
        {
            spdlog::error("CopyToBuffer failed: device is invalid");
            return;
        }

        if (srcBuffer == VK_NULL_HANDLE || dstBuffer == VK_NULL_HANDLE || size == 0)
        {
            spdlog::error(
                "CopyToBuffer failed: invalid argument, src={}, dst={}, size={}",
                static_cast<void*>(srcBuffer),
                static_cast<void*>(dstBuffer),
                size);
            return;
        }

        VkCommandBuffer commandBuffer = device->CreateAndBeginOneDefaultCommandBuffer();

        if (commandBuffer == VK_NULL_HANDLE)
        {
            spdlog::error("CopyToBuffer failed: command buffer is null");
            throw std::runtime_error("Buffer upload requires a command buffer");
        }

        VkBufferCopy bufferCopy{};
        bufferCopy.srcOffset = 0;
        bufferCopy.dstOffset = 0;
        bufferCopy.size = size;
        
        vkCmdCopyBuffer(commandBuffer, srcBuffer, dstBuffer, 1, &bufferCopy);
        // 同一图形队列上的后续顶点、索引、着色器或复制命令需要看到传输结果。
        VkBufferMemoryBarrier barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.buffer = dstBuffer;
        barrier.size = size;
        vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 1, &barrier, 0, nullptr);
        device->SubmitAndEndOneDefaultCommandBuffer(commandBuffer);

    }
    void XJVulkanBuffer::CreateBuffer(VkBufferUsageFlags usage, const void* data)
    {
        if(bHostVisible)
        {
             //创建临时缓冲区
            CreateBufferInternal(mDevice, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                  usage | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, mSize, &mBuffer, &mBufferMemory, &mAllocationSize);
    
            if (data && WriteData(data) != VK_SUCCESS)
            {
                // A failed constructor has no destructor. This buffer has not been submitted.
                vkDestroyBuffer(mDevice->XJGetDevice(), mBuffer, nullptr);
                vkFreeMemory(mDevice->XJGetDevice(), mBufferMemory, nullptr);
                throw std::runtime_error("Initial buffer mapping failed");
            }
        }
        else
        {
            if(!data)
            {
                CreateBufferInternal(
                    mDevice,
                    VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                    usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                    mSize,
                    &mBuffer,
                    &mBufferMemory, &mAllocationSize);
                return;
            }

            //创建临时缓冲区用于数据传输
            VkBuffer stagingBuffer = VK_NULL_HANDLE;
            VkDeviceMemory stagingBufferMemory = VK_NULL_HANDLE;
            VkDeviceSize stagingBytes = 0;
             //创建临时缓冲区
            try
            {
                //创建临时缓冲区用于数据传输
                CreateBufferInternal(mDevice, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                      VK_BUFFER_USAGE_TRANSFER_SRC_BIT, mSize, &stagingBuffer, &stagingBufferMemory, &stagingBytes);
    
                //将数据复制到临时缓冲区
                void *mapping = nullptr;
                const auto mapped = vkMapMemory(mDevice->XJGetDevice(), stagingBufferMemory, 0, mSize, 0, &mapping);
                if (mapped != VK_SUCCESS)
                {
                    spdlog::error("Map staging memory failed: {}", vk_result_string(mapped));
                    throw std::runtime_error("Staging buffer mapping failed");
                }
                memcpy(mapping, data, mSize);
                vkUnmapMemory(mDevice->XJGetDevice(), stagingBufferMemory);

                //创建实际使用的缓冲区
                CreateBufferInternal(
                    mDevice,
                    VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                    usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                    mSize,
                    &mBuffer,
                    &mBufferMemory, &mAllocationSize);
                
                //只有存在初始数据时，才从 staging 拷贝到 device buffer
                CopyToBuffer(mDevice, stagingBuffer, mBuffer, mSize);
                
                mDevice->XJGetLifetimeManager().RetireBuffer(
                    stagingBuffer, stagingBufferMemory, stagingBytes);
            }
            catch (...)
            {
                // 构造失败时对象本身不会运行析构函数。
                auto& lifetime = mDevice->XJGetLifetimeManager();
                lifetime.RetireBuffer(stagingBuffer, stagingBufferMemory, stagingBytes);
                lifetime.RetireBuffer(mBuffer, mBufferMemory, mAllocationSize);
                throw;
            }

        }

    }
    VkResult XJVulkanBuffer::WriteData(const void *data)
    {
        if (!data)
        {
            spdlog::error("WriteData failed: data is null");
            return VK_ERROR_INITIALIZATION_FAILED;
        }

        if (!bHostVisible)
        {
            spdlog::error("WriteData failed: buffer is not host visible");
            return VK_ERROR_MEMORY_MAP_FAILED;
        }

        if (!mDevice || !mDevice->IsValid() || mBufferMemory == VK_NULL_HANDLE || mSize == 0)
        {
            spdlog::error("WriteData failed: buffer is invalid");
            return VK_ERROR_INITIALIZATION_FAILED;
        }

        void* mapping = nullptr;
        VkResult ret = vkMapMemory(mDevice->XJGetDevice(), mBufferMemory, 0, mSize, 0, &mapping);
        if (ret != VK_SUCCESS)
        {
            spdlog::error("WriteData failed: vkMapMemory result={}", static_cast<int>(ret));
            return ret;
        }

        memcpy(mapping, data, mSize);
        vkUnmapMemory(mDevice->XJGetDevice(), mBufferMemory);

        return VK_SUCCESS;
    }

    VkResult XJVulkanBuffer::WriteDataOffset(const void *data, size_t offset, size_t size)
    {
        if (!data)
        {
            spdlog::error("WriteDataOffset failed: data is null");
            return VK_ERROR_INITIALIZATION_FAILED;
        }

        if (!bHostVisible)
        {
            spdlog::error("WriteDataOffset failed: buffer is not host visible");
            return VK_ERROR_MEMORY_MAP_FAILED;
        }

        if (!mDevice || !mDevice->IsValid() || mBufferMemory == VK_NULL_HANDLE)
        {
            spdlog::error("WriteDataOffset failed: buffer is invalid");
            return VK_ERROR_INITIALIZATION_FAILED;
        }

        if (size == 0 || offset > mSize || size > mSize - offset)//确保写入范围合法
        {
            spdlog::error(
                "WriteDataOffset failed: invalid range, offset={}, size={}, bufferSize={}",
                offset,
                size,
                mSize);
            return VK_ERROR_INITIALIZATION_FAILED;
        }

        void *mapping;//映射内存
        VkResult ret = vkMapMemory(mDevice->XJGetDevice(), mBufferMemory, offset, size, 0, &mapping);//映射内存

        if (ret != VK_SUCCESS)
        {
            spdlog::error("WriteDataOffset failed: vkMapMemory result={}", static_cast<int>(ret));
            return ret;
        }

        memcpy(mapping, data, size);//解除内存映射
        vkUnmapMemory(mDevice->XJGetDevice(), mBufferMemory);//返回结果

        return VK_SUCCESS;
    }
}
