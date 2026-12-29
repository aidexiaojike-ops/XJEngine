#include "Graphic/XJVulkanBuffer.h"
#include "Graphic/XJVulkanDevice.h"
#include "Graphic/XJGPUUploadManager.h"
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

    void XJVulkanBuffer::CreateBuffer(VkBufferUsageFlags usage, const void* data)
    {
        const VkMemoryPropertyFlags properties = bHostVisible
            ? VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT
            : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
        usage |= bHostVisible ? VK_BUFFER_USAGE_TRANSFER_SRC_BIT : VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        CreateBufferInternal(mDevice, properties, usage, mSize, &mBuffer, &mBufferMemory, &mAllocationSize);

        if (!data)
            return;

        try
        {
            // 暂存缓冲区可直接映射，只有设备本地缓冲区需要提交复制命令。
            const bool initialized = bHostVisible
                ? WriteData(data) == VK_SUCCESS
                : XJGPUUploadManager::UploadBuffer(*this, data, mSize);
            if (!initialized)
            {
                spdlog::error("Failed to initialize GPU buffer, size={}", mSize);
                throw std::runtime_error("GPU buffer initialization failed");
            }
        }
        catch (...)
        {
            // 构造失败时不会执行析构函数，仍需移交已经分配的句柄。
            mDevice->XJGetLifetimeManager().RetireBuffer(mBuffer, mBufferMemory, mAllocationSize);
            throw;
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
