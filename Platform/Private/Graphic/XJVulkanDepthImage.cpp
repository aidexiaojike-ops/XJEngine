#include "Graphic/XJVulkanDepthImage.h"
#include "Graphic/XJVulkanDevice.h"
#include "Graphic/XJVulkanPhysicalDevices.h"

namespace XJ
{
    XJVulkanDepthImage::XJVulkanDepthImage(XJVulkanDevice* device, XJVulkanPhysicalDevices* physicalDevice, uint32_t width, uint32_t height, VkSampleCountFlagBits samples)
        : mDevice(device), mPhysicalDevices(physicalDevice), mWidth(width), mHeight(height),mSampleCount(samples) 
    {
        if (!mDevice || !mDevice->IsValid())
        {
            spdlog::error("XJVulkanDepthImage create failed: device is invalid");
            return;
        }

        if (!mPhysicalDevices || mPhysicalDevices->XJGetPhysicalDevice() == VK_NULL_HANDLE)
        {
            spdlog::error("XJVulkanDepthImage create failed: physical device is invalid");
            return;
        }

        if (mWidth == 0 || mHeight == 0)
        {
            spdlog::error("XJVulkanDepthImage create failed: invalid extent {}x{}", mWidth, mHeight);
            return;
        }

        mFormat = FindDepthFormat();
        if (mFormat == VK_FORMAT_UNDEFINED)
        {
            spdlog::error("XJVulkanDepthImage create failed: no supported depth format");
            return;
        }

        spdlog::debug("创建深度图像: {}x{}, 格式: {}", width, height, vk_format_string(mFormat));
    }
    
    XJVulkanDepthImage::~XJVulkanDepthImage()
    {
        Destroy();
    }
    
    bool XJVulkanDepthImage::Create()
    {
        Destroy();

        if (!mDevice || !mDevice->IsValid())
        {
            mDepthImage = VK_NULL_HANDLE;
            spdlog::error("创建深度图像失败: device is invalid");
            return false;
        }

        if (!mPhysicalDevices || mPhysicalDevices->XJGetPhysicalDevice() == VK_NULL_HANDLE)
        {
            mDepthImage = VK_NULL_HANDLE;
            spdlog::error("创建深度图像失败: physical device is invalid");
            return false;
        }

        if (mWidth == 0 || mHeight == 0)
        {
            mDepthImage = VK_NULL_HANDLE;
            spdlog::error("创建深度图像失败: invalid extent {}x{}", mWidth, mHeight);
            return false;
        }

        if (mFormat == VK_FORMAT_UNDEFINED)
        {
            mFormat = FindDepthFormat();
            if (mFormat == VK_FORMAT_UNDEFINED)
            {
                mDepthImage = VK_NULL_HANDLE;
            spdlog::error("创建深度图像失败: no supported depth format");
                return false;
            }
        }

        if (!CreateImage())
        {
            mDepthImage = VK_NULL_HANDLE;
            spdlog::error("创建深度图像失败");
            Destroy();
            return false;
        }

        if (!AllocateMemory())
        {
            mDepthImageMemory = VK_NULL_HANDLE;
            spdlog::error("分配深度图像内存失败");
            Destroy();
            return false;
        }

        if (!CreateImageView())
        {
            mDepthImageView = VK_NULL_HANDLE;
            spdlog::error("创建深度图像视图失败");
            Destroy();
            return false;
        }

        spdlog::debug("深度图像创建成功");
        return true;
    }
    // 销毁深度图像资源
    void XJVulkanDepthImage::Destroy()
    {
        if (!mDevice || !mDevice->IsValid())
        {
            return;
        }

        auto& lifetime = mDevice->XJGetLifetimeManager();
        lifetime.Retire<vkDestroyImageView>(XJGPUReleasePhase::ImageView,  mDepthImageView);
        lifetime.Retire<vkDestroyImage>(XJGPUReleasePhase::Image, mDepthImage);
        lifetime.Retire<vkFreeMemory>(XJGPUReleasePhase::DeviceMemory, mDepthImageMemory, mAllocationSize);
        mAllocationSize = 0;
    }
    // 查找支持的深度格式
    VkFormat XJVulkanDepthImage::FindDepthFormat() const
    {
        if (!mPhysicalDevices || mPhysicalDevices->XJGetPhysicalDevice() == VK_NULL_HANDLE)
        {
            spdlog::error("FindDepthFormat failed: physical device is invalid");
            return VK_FORMAT_UNDEFINED;
        }


        std::vector<VkFormat> candidates = {
            VK_FORMAT_D32_SFLOAT,   // 优先使用 D32_SFLOAT
            VK_FORMAT_D32_SFLOAT_S8_UINT,
            VK_FORMAT_D24_UNORM_S8_UINT,
            VK_FORMAT_D16_UNORM_S8_UINT,
            VK_FORMAT_D16_UNORM
        };
        
        for (VkFormat format : candidates) 
        {
            VkFormatProperties props;
            //vkGetPhysicalDeviceFormatProperties(mDevice->XJGetDevice(), format, &props);
            vkGetPhysicalDeviceFormatProperties(mPhysicalDevices->XJGetPhysicalDevice(), format, &props);
            
            
            if (props.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) {
                return format;
            }
        }
        
        spdlog::error("未找到支持的深度格式");
        return VK_FORMAT_UNDEFINED;
    }
    // 创建深度图像
    bool XJVulkanDepthImage::CreateImage()
    {
        if (!mDevice || !mDevice->IsValid())
        {
            spdlog::error("Create depth image failed: device is invalid");
            return false;
        }

        if (mFormat == VK_FORMAT_UNDEFINED)
        {
            spdlog::error("Create depth image failed: format is undefined");
            return false;
        }

        if (mWidth == 0 || mHeight == 0)
        {
            spdlog::error("Create depth image failed: invalid extent {}x{}", mWidth, mHeight);
            return false;
        }
        
        VkImageCreateInfo imageInfo{};
        imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        imageInfo.imageType = VK_IMAGE_TYPE_2D;
        imageInfo.extent.width = mWidth;
        imageInfo.extent.height = mHeight;
        imageInfo.extent.depth = 1;
        imageInfo.mipLevels = 1;
        imageInfo.arrayLayers = 1;
        imageInfo.format = mFormat;
        imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
        imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        imageInfo.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        imageInfo.samples = mSampleCount;
        imageInfo.flags = 0;
        
        VkResult result = vkCreateImage(mDevice->XJGetDevice(), &imageInfo, nullptr, &mDepthImage);
        if (result != VK_SUCCESS) {
            mDepthImage = VK_NULL_HANDLE;
            spdlog::error("创建深度图像失败: {}", vk_result_string(result));
            return false;
        }
        
        return true;
    }
    // 分配深度图像内存并绑定
    bool XJVulkanDepthImage::AllocateMemory()
    {
        VkMemoryRequirements memRequirements;
        vkGetImageMemoryRequirements(mDevice->XJGetDevice(), mDepthImage, &memRequirements);
        
        int32_t memoryTypeIndex = mDevice->XJGetMemoryIndex(VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, memRequirements.memoryTypeBits);
        
        if (memoryTypeIndex < 0) {
            spdlog::error("找不到合适的深度图像内存类型");
            return false;
        }

        VkMemoryAllocateInfo allocInfo{};
        allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocInfo.allocationSize = memRequirements.size;
        allocInfo.memoryTypeIndex = static_cast<uint32_t>(memoryTypeIndex);
        
        VkResult result = vkAllocateMemory(mDevice->XJGetDevice(), &allocInfo, nullptr, &mDepthImageMemory);
        if (result != VK_SUCCESS) {
            mDepthImageMemory = VK_NULL_HANDLE;
            spdlog::error("分配深度图像内存失败: {}", vk_result_string(result));
            return false;
        }
        
        result = vkBindImageMemory(mDevice->XJGetDevice(), mDepthImage, mDepthImageMemory, 0);
        if (result != VK_SUCCESS)
        {
            spdlog::error("绑定深度图像内存失败: {}", vk_result_string(result));
        
            vkFreeMemory(mDevice->XJGetDevice(), mDepthImageMemory, nullptr);
            mDepthImageMemory = VK_NULL_HANDLE;
        
            return false;
        }
        mAllocationSize = allocInfo.allocationSize;
        return true;
    }
    // 创建深度图像视图
    bool XJVulkanDepthImage::CreateImageView()
    {
        VkImageViewCreateInfo viewInfo{};
        viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        viewInfo.image = mDepthImage;
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = mFormat;
        viewInfo.subresourceRange.aspectMask = HasStencilComponent(mFormat) 
            ? (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT)
            : VK_IMAGE_ASPECT_DEPTH_BIT;
        viewInfo.subresourceRange.baseMipLevel = 0;
        viewInfo.subresourceRange.levelCount = 1;
        viewInfo.subresourceRange.baseArrayLayer = 0;
        viewInfo.subresourceRange.layerCount = 1;
        
        VkResult result = vkCreateImageView(mDevice->XJGetDevice(), &viewInfo, nullptr, &mDepthImageView);
        if (result != VK_SUCCESS) {
            mDepthImageView = VK_NULL_HANDLE;
            spdlog::error("创建深度图像视图失败: {}", vk_result_string(result));
            return false;
        }
        
        return true;
    }
    // 检查格式是否包含模板组件
    bool XJVulkanDepthImage::HasStencilComponent(VkFormat format) const
    {
        return format == VK_FORMAT_D32_SFLOAT_S8_UINT || 
               format == VK_FORMAT_D24_UNORM_S8_UINT ||
               format == VK_FORMAT_D16_UNORM_S8_UINT;
    }
}