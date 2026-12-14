#ifndef XJ_VULKAN_BUFFER_H
#define XJ_VULKAN_BUFFER_H

#include "Graphic/VulkanCommon.h"

namespace XJ
{
    class XJVulkanDevice;

    class XJVulkanBuffer
    {
        private:
            /* data */
            XJVulkanDevice* mDevice = nullptr;
            size_t mSize = 0;
            
            VkBuffer mBuffer = VK_NULL_HANDLE;
            VkDeviceMemory mBufferMemory = VK_NULL_HANDLE;
            VkDeviceSize mAllocationSize = 0;

            void CreateBuffer(VkBufferUsageFlags usage, const void* data);
            bool bHostVisible;
        public:
            XJVulkanBuffer(XJVulkanDevice* device, VkBufferUsageFlags usage, size_t size,const void* data = nullptr,bool bHostVisible = false);
            ~XJVulkanBuffer();

            XJVulkanBuffer(const XJVulkanBuffer&) = delete;
            XJVulkanBuffer& operator=(const XJVulkanBuffer&) = delete;
            
            static void CreateBufferInternal(XJVulkanDevice* device, VkMemoryPropertyFlags memoryPropertyFlags, VkBufferUsageFlags usage, size_t size, VkBuffer* outBuffer, VkDeviceMemory* outBufferMemory, VkDeviceSize* allocationSize = nullptr);
            static void CopyToBuffer(XJVulkanDevice* device, VkBuffer srcBuffer, VkBuffer dstBuffer, size_t size);
            
            VkResult WriteData(const void* data);//写入数据到缓冲区

            VkBuffer XJGetBuffer() const { return mBuffer; }

            VkResult WriteDataOffset(const void *data, size_t offset, size_t size);//写入数据到缓冲区的指定偏移位置
        };
    }


#endif 