#include "Graphic/XJGPUResourceFactory.h"
#include "Graphic/XJVulkanBuffer.h"
#include "Graphic/XJVulkanDepthImage.h"
#include "Graphic/XJVulkanDevice.h"
#include "Graphic/XJVulkanFrameBuffer.h"
#include "Graphic/XJVulkanImage.h"
#include "Graphic/XJVulkanImageView.h"
#include "Graphic/XJVulkanRenderPass.h"
#include "Graphic/XJVulkanTextureSampler.h"

#include <stdexcept>

namespace XJ
{
    namespace
    {
        bool CanCreate(XJVulkanDevice* device)
        {
            return device && device->IsValid() && device->IsOnRenderThread();
        }

        // Buffer 沿用底层构造失败抛异常的约定，调用方拿到后可以直接写入或绑定。
        std::shared_ptr<XJVulkanBuffer> CreateBuffer(
            XJVulkanDevice* device, VkBufferUsageFlags usage, size_t size,
            const void* data, bool hostVisible)
        {
            if (!CanCreate(device) || size == 0)
                throw std::invalid_argument("GPU buffer requires a render-thread device and nonzero size");

            if (!data && !hostVisible)
                throw std::invalid_argument("GPU buffer requires initial data");

            return std::make_shared<XJVulkanBuffer>(device, usage, size, data, hostVisible);
        }
    }

    std::shared_ptr<XJVulkanBuffer> XJGPUResourceFactory::CreateVertexBuffer(
        XJVulkanDevice* device, size_t size, const void* data)
    {
        return CreateBuffer(device, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, size, data, false);
    }

    std::shared_ptr<XJVulkanBuffer> XJGPUResourceFactory::CreateIndexBuffer(
        XJVulkanDevice* device, size_t size, const void* data)
    {
        return CreateBuffer(device, VK_BUFFER_USAGE_INDEX_BUFFER_BIT, size, data, false);
    }

    std::shared_ptr<XJVulkanBuffer> XJGPUResourceFactory::CreateDynamicVertexBuffer(
        XJVulkanDevice* device, size_t size)
    {
        return CreateBuffer(device, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, size, nullptr, true);
    }

    std::shared_ptr<XJVulkanBuffer> XJGPUResourceFactory::CreateUniformBuffer(
        XJVulkanDevice* device, size_t size, VkBufferUsageFlags extraUsage)
    {
        return CreateBuffer(device, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | extraUsage, size, nullptr, true);
    }

    std::shared_ptr<XJVulkanBuffer> XJGPUResourceFactory::CreateStagingBuffer(
        XJVulkanDevice* device, size_t size, const void* data)
    {
        if (!data)
            throw std::invalid_argument("Staging buffer requires initial data");

        return CreateBuffer(device, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, size, data, true);
    }

    std::shared_ptr<XJVulkanImage> XJGPUResourceFactory::CreateTextureImage(
        XJVulkanDevice* device, VkExtent2D extent, VkFormat format)
    {
        if (!CanCreate(device) || !extent.width || !extent.height || format == VK_FORMAT_UNDEFINED)
            return nullptr;

        return std::make_shared<XJVulkanImage>(device, VkExtent3D{extent.width, extent.height, 1},
            format, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
    }

    std::shared_ptr<XJVulkanImageView> XJGPUResourceFactory::CreateColorView(
        XJVulkanDevice* device, const XJVulkanImage& image)
    {
        if (!CanCreate(device) || !image.IsValid())
            return nullptr;

        auto view = std::make_shared<XJVulkanImageView>(
            device, image.XJGetImage(), image.XJGetFormat(), VK_IMAGE_ASPECT_COLOR_BIT);
        return view->XJGetImageView() != VK_NULL_HANDLE ? view : nullptr;
    }

    std::shared_ptr<XJVulkanTextureSampler> XJGPUResourceFactory::CreateSampler(
        XJVulkanDevice* device, VkFilter filter, VkSamplerAddressMode addressMode)
    {
        if (!CanCreate(device))
            return nullptr;

        return std::make_shared<XJVulkanTextureSampler>(device, filter, addressMode);
    }

    std::shared_ptr<XJVulkanImage> XJGPUResourceFactory::CreateAttachmentImage(
        XJVulkanDevice* device, VkExtent2D extent, const Attachment& attachment)
    {
        if (!CanCreate(device) || !extent.width || !extent.height ||
            attachment.format == VK_FORMAT_UNDEFINED || !attachment.usage)
            return nullptr;

        return std::make_shared<XJVulkanImage>(device, VkExtent3D{extent.width, extent.height, 1},
            attachment.format, attachment.usage, attachment.samples);
    }

    std::shared_ptr<XJVulkanImage> XJGPUResourceFactory::WrapSwapchainImage(
        XJVulkanDevice* device, VkImage image, VkExtent2D extent, const Attachment& attachment)
    {
        if (!CanCreate(device) || !image || !extent.width || !extent.height ||
            attachment.format == VK_FORMAT_UNDEFINED || attachment.samples != VK_SAMPLE_COUNT_1_BIT)
            return nullptr;

        return std::make_shared<XJVulkanImage>(device, image, VkExtent3D{extent.width, extent.height, 1},
            attachment.format, attachment.usage, attachment.samples);
    }

    std::shared_ptr<XJVulkanDepthImage> XJGPUResourceFactory::CreateDepthImage(
        XJVulkanDevice* device, XJVulkanPhysicalDevices* physicalDevices,
        VkExtent2D extent, VkSampleCountFlagBits samples)
    {
        if (!CanCreate(device) || !physicalDevices || !extent.width || !extent.height)
            return nullptr;

        // 深度图像还需要显式创建图像和视图，调用方只接收完整的附件。
        auto depth = std::make_shared<XJVulkanDepthImage>(
            device, physicalDevices, extent.width, extent.height, samples);
        return depth->Create() && depth->IsValid() ? depth : nullptr;
    }

    std::shared_ptr<XJVulkanFrameBuffer> XJGPUResourceFactory::CreateFrameBuffer(
        XJVulkanDevice* device, XJVulkanRenderPass* renderPass, VkExtent2D extent,
        const std::vector<std::shared_ptr<XJVulkanImage>>& colorImages,
        const std::shared_ptr<XJVulkanDepthImage>& depthImage,
        const std::shared_ptr<XJVulkanImage>& resolveImage)
    {
        if (!CanCreate(device))
            return nullptr;

        auto framebuffer = std::make_shared<XJVulkanFrameBuffer>(
            device, renderPass, colorImages, depthImage, resolveImage, extent.width, extent.height);
        return framebuffer->IsValid() ? framebuffer : nullptr;
    }
}
