#ifndef XJ_GPU_RESOURCE_FACTORY_H
#define XJ_GPU_RESOURCE_FACTORY_H

#include "Graphic/VulkanCommon.h"
#include <cstddef>
#include <memory>
#include <vector>

namespace XJ
{
    struct Attachment;
    class XJVulkanDevice;
    class XJVulkanPhysicalDevices;
    class XJVulkanBuffer;
    class XJVulkanImage;
    class XJVulkanImageView;
    class XJVulkanDepthImage;
    class XJVulkanRenderPass;
    class XJVulkanFrameBuffer;
    class XJVulkanTextureSampler;

    // 只负责创建。调用方持有资源，底层 Vulkan 对象仍由设备的 Timeline 延迟回收。
    class XJGPUResourceFactory
    {
        public:
            // 静态网格提供初始数据，动态顶点和 UBO 由 CPU 按帧写入。
            static std::shared_ptr<XJVulkanBuffer> CreateVertexBuffer(
                XJVulkanDevice* device, size_t size, const void* data);
            static std::shared_ptr<XJVulkanBuffer> CreateIndexBuffer(
                XJVulkanDevice* device, size_t size, const void* data);
            static std::shared_ptr<XJVulkanBuffer> CreateDynamicVertexBuffer(
                XJVulkanDevice* device, size_t size);
            static std::shared_ptr<XJVulkanBuffer> CreateUniformBuffer(
                XJVulkanDevice* device, size_t size, VkBufferUsageFlags extraUsage = 0);
            static std::shared_ptr<XJVulkanBuffer> CreateStagingBuffer(
                XJVulkanDevice* device, size_t size, const void* data);

            static std::shared_ptr<XJVulkanImage> CreateTextureImage(
                XJVulkanDevice* device, VkExtent2D extent, VkFormat format);
            static std::shared_ptr<XJVulkanImageView> CreateColorView(
                XJVulkanDevice* device, const XJVulkanImage& image);
            static std::shared_ptr<XJVulkanTextureSampler> CreateSampler(
                XJVulkanDevice* device, VkFilter filter, VkSamplerAddressMode addressMode);

            static std::shared_ptr<XJVulkanImage> CreateAttachmentImage(
                XJVulkanDevice* device, VkExtent2D extent, const Attachment& attachment);
            // 交换链拥有 VkImage，包装对象不分配显存，也不销毁该句柄。
            static std::shared_ptr<XJVulkanImage> WrapSwapchainImage(
                XJVulkanDevice* device, VkImage image, VkExtent2D extent, const Attachment& attachment);
            static std::shared_ptr<XJVulkanDepthImage> CreateDepthImage(
                XJVulkanDevice* device, XJVulkanPhysicalDevices* physicalDevices,
                VkExtent2D extent, VkSampleCountFlagBits samples);
            static std::shared_ptr<XJVulkanFrameBuffer> CreateFrameBuffer(
                XJVulkanDevice* device, XJVulkanRenderPass* renderPass, VkExtent2D extent,
                const std::vector<std::shared_ptr<XJVulkanImage>>& colorImages,
                const std::shared_ptr<XJVulkanDepthImage>& depthImage,
                const std::shared_ptr<XJVulkanImage>& resolveImage);
    };
}

#endif
