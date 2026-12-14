#include "Graphic/XJVulkanSwapchain.h"
#include "Graphic/XJVulkanDevice.h"
#include "Graphic/XJVulkanPhysicalDevices.h"
#include "Graphic/XJVulkanSurface.h"
#include "Graphic/XJVulkanQueue.h"
#include <algorithm>
/*交换链 内部是几张图片 运行的时候从交换链里面取一张图片  把图片当作画布在里面绘制想要的内容（绘制过场叫渲染） 
**绘制完后（渲染完成）把图片还给交换链    交换链把提交过来的图片给显示（surface window）  这个过场叫呈现 present
**做图像的存储
**还有一种是 离屏渲染  不从交换链里面拿图片 从其他地方拿图片，然后绘制，再还回去，这个过场叫帧缓冲
**帧缓冲前面有render pass 是把一帧的渲染分成很多pass 比如阴影计算  光照计算 点击选中
*/
namespace XJ
{
    XJVulkanSwapchain::XJVulkanSwapchain(XJVulkanPhysicalDevices* physicalDevice, XJVulkanDevice* device, XJVulkanSurface* surface) 
    : mPhysicalDevice(physicalDevice), mDevice(device), mSurface(surface)
    {
        ReCreate();
    }
    
    XJVulkanSwapchain::~XJVulkanSwapchain()
    {
        if (!mDevice || !mDevice->IsValid())
        {
            return;
        }

        const auto result = mDevice->XJGetLifetimeManager().WaitIdleAndFlush();
        if (result != VK_SUCCESS && result != VK_ERROR_DEVICE_LOST)
        {
            spdlog::critical("Cannot safely release swapchain attachments: {}", vk_result_string(result));
            std::terminate();
        }
        for (auto old : mReplacedSwapchains)
            vkDestroySwapchainKHR(mDevice->XJGetDevice(), old, nullptr);

        if (mSwapchain != VK_NULL_HANDLE)
        {
            vkDestroySwapchainKHR(mDevice->XJGetDevice(), mSwapchain, nullptr);
            mSwapchain = VK_NULL_HANDLE;
        }
    }
    void XJVulkanSwapchain::FlushReplacedSwapchains()
    {
        if (mReplacedSwapchains.empty())
            return;

        // Presentation can use a separate queue. Only a completed window frame may flush pending callbacks.
        const auto result = mDevice->XJGetLifetimeManager().WaitIdleAndFlush();
        if (result != VK_SUCCESS)
        {
            spdlog::error("Failed to drain swapchain attachments: {}", vk_result_string(result));
            throw std::runtime_error("Swapchain retirement failed");
        }
        for (auto old : mReplacedSwapchains)
            vkDestroySwapchainKHR(mDevice->XJGetDevice(), old, nullptr);
        mReplacedSwapchains.clear();
    }

    bool XJVulkanSwapchain::ReCreate()
    {
        SetupSurfaceCapabilities();

        VkExtent2D swapchainExtent = mSurfaceInfo.capabilities.currentExtent;

        if (swapchainExtent.width == UINT32_MAX || swapchainExtent.height == UINT32_MAX)
        {
            swapchainExtent = mSurface->XJGetFramebufferExtent();

            swapchainExtent.width = std::clamp(
                swapchainExtent.width,
                mSurfaceInfo.capabilities.minImageExtent.width,
                mSurfaceInfo.capabilities.maxImageExtent.width);

            swapchainExtent.height = std::clamp(
                swapchainExtent.height,
                mSurfaceInfo.capabilities.minImageExtent.height,
                mSurfaceInfo.capabilities.maxImageExtent.height);
        }
        if (swapchainExtent.width == 0 || swapchainExtent.height == 0)
        {
            spdlog::warn("{}: swapchain extent is 0x0, skip recreate", __FUNCTION__);
            return false;
        }

        spdlog::debug("当前范围：{0} x {1}", mSurfaceInfo.capabilities.currentExtent.width, mSurfaceInfo.capabilities.currentExtent.height);
        spdlog::debug("表面格式：{0}", mSurfaceInfo.surfaceFormat.format);
        spdlog::debug("显示模式：{0}", mSurfaceInfo.presentMode);

        uint32_t imageCount = mDevice->XJGetSettings().swapchainImageCount;//图片数量 默认是3
        if(imageCount < mSurfaceInfo.capabilities.minImageCount && mSurfaceInfo.capabilities.minImageCount > 0)
        {
            imageCount = mSurfaceInfo.capabilities.minImageCount;
        }
        if(imageCount > mSurfaceInfo.capabilities.maxImageCount && mSurfaceInfo.capabilities.maxImageCount > 0)
        {
            imageCount = mSurfaceInfo.capabilities.maxImageCount;
        }
        //判断逻辑设备和物理设备是否是一个队列组
        VkSharingMode imageSharingMode;
        uint32_t queueFamilyIndexCount;
        uint32_t pQueueFamilyIndices[2] = {0, 0};
        if(mPhysicalDevice->isSameGraphicAndPresentQueueFamily())
        {
            imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
            queueFamilyIndexCount = 0;
        }
        else
        {//Present 队列族索引
            imageSharingMode = VK_SHARING_MODE_CONCURRENT;
            queueFamilyIndexCount = 2;
            pQueueFamilyIndices[0] = mPhysicalDevice->XJGetGraphicQueueFamilyInfo().queueFamilyIndex;
            pQueueFamilyIndices[1] = mPhysicalDevice->XJGetPresentQueueFamilyInfo().queueFamilyIndex;
        }

        VkDevice device = mDevice->XJGetDevice();
        if (mSwapchain != VK_NULL_HANDLE)
        {
            const auto result = vkDeviceWaitIdle(device);
            if (result != VK_SUCCESS)
            {
                spdlog::error("Cannot rebuild swapchain: {}", vk_result_string(result));
                throw std::runtime_error("Swapchain wait failed");
            }
            mReplacedSwapchains.reserve(mReplacedSwapchains.size() + 1);
        }
        //mDevice->WaitIdle();
        VkSwapchainKHR oldSwapchain = mSwapchain;//存储原来的交换链

        VkSwapchainCreateInfoKHR swapchainInfo{};
        swapchainInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
        swapchainInfo.pNext = nullptr;
        swapchainInfo.flags = 0;
        swapchainInfo.surface = mSurface -> XJGetSurface();
        swapchainInfo.minImageCount = imageCount;
        swapchainInfo.imageFormat = mSurfaceInfo.surfaceFormat.format;
        swapchainInfo.imageColorSpace =  mSurfaceInfo.surfaceFormat.colorSpace;
        swapchainInfo.imageExtent = swapchainExtent;
        swapchainInfo.imageArrayLayers = 1;
        swapchainInfo.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        swapchainInfo.imageSharingMode = imageSharingMode;
        swapchainInfo.queueFamilyIndexCount = queueFamilyIndexCount;
        swapchainInfo.pQueueFamilyIndices = pQueueFamilyIndices;
        //swapchainInfo.preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
        swapchainInfo.preTransform = mSurfaceInfo.capabilities.currentTransform;
        // 使用支持的compositeAlpha值
        //swapchainInfo.compositeAlpha = VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
        swapchainInfo.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        swapchainInfo.presentMode = mSurfaceInfo.presentMode;
        swapchainInfo.clipped = VK_TRUE;
        swapchainInfo.oldSwapchain = oldSwapchain;
  
        VkSwapchainKHR newSwapchain = VK_NULL_HANDLE;
        VkResult ret = vkCreateSwapchainKHR(device, &swapchainInfo, nullptr, &newSwapchain);
        if(ret != VK_SUCCESS)
        {
            spdlog::error("{0},{1}",__FUNCTION__, vk_result_string(ret));
            throw std::runtime_error("Swapchain creation failed");
        }

        // 提交 oldSwapchain 后旧交换链已退役，失败时不能再次 Acquire。
        uint32_t swapchainImageCount = 0;

        ret = vkGetSwapchainImagesKHR(device, newSwapchain, &swapchainImageCount, nullptr);
        if (ret != VK_SUCCESS)
        {
            spdlog::error(
                "{}: 获取交换链图片数量失败: {}",
                __FUNCTION__,
                vk_result_string(ret));
            vkDestroySwapchainKHR(device, newSwapchain, nullptr);
            throw std::runtime_error("Cannot enumerate replacement swapchain images");
        }

        if (swapchainImageCount == 0)
        {
            spdlog::error("{}: 交换链图片数量为 0", __FUNCTION__);
            vkDestroySwapchainKHR(device, newSwapchain, nullptr);
            throw std::runtime_error("Cannot enumerate replacement swapchain images");
        }

        std::vector<VkImage> newImages(swapchainImageCount);

        ret = vkGetSwapchainImagesKHR(device, newSwapchain, &swapchainImageCount, newImages.data());
        if (ret != VK_SUCCESS)
        {
            spdlog::error(
                "{}: 获取交换链图片失败: {}",
                __FUNCTION__,
                vk_result_string(ret));
            vkDestroySwapchainKHR(device, newSwapchain, nullptr);
            throw std::runtime_error("Cannot enumerate replacement swapchain images");
        }

        newImages.resize(swapchainImageCount);

        mSwapchain = newSwapchain;
        mExtent = swapchainExtent;
        mImages = std::move(newImages);
        mCurrentImageIndex = -1;

        if (oldSwapchain != VK_NULL_HANDLE)
            mReplacedSwapchains.push_back(oldSwapchain);

        spdlog::trace("交换链 {0}:old:{1},new:{2},image count:{3}, format:{4}, present mode:{5}",
            __FUNCTION__,(void*)oldSwapchain,(void*)mSwapchain,mImages.size(),
            vk_format_string(mSurfaceInfo.surfaceFormat.format), vk_present_mode_string(mSurfaceInfo.presentMode));

        ++mGeneration;
        return true;
    }
    void XJVulkanSwapchain::SetupSurfaceCapabilities()
    {

        VkSettings settings = mDevice->XJGetSettings();
        //表面性能参数
        vkGetPhysicalDeviceSurfaceCapabilitiesKHR(mPhysicalDevice->XJGetPhysicalDevice(), mSurface->XJGetSurface(), &mSurfaceInfo.capabilities);
        //surface 支持什么格式，选择最好的格式
        uint32_t formatCount;
        XJDebug_Log(vkGetPhysicalDeviceSurfaceFormatsKHR(mPhysicalDevice->XJGetPhysicalDevice(), mSurface->XJGetSurface(), &formatCount, nullptr));
        if(formatCount == 0)
        {
            spdlog::trace("{0}: 表面格式为 0", __FILE__);
        }
        std::vector<VkSurfaceFormatKHR> formats(formatCount);// 获取所有支持的表面格式
        XJDebug_Log(vkGetPhysicalDeviceSurfaceFormatsKHR(mPhysicalDevice->XJGetPhysicalDevice(), mSurface->XJGetSurface(), &formatCount, formats.data()));
        int32_t foundFormatIndex = -1;// 查找与设置中的格式匹配的表面格式
        for(int i = 0; i< formatCount; i++)
        {
            if(formats[i].format == settings.surfaceFormat && formats[i].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
            {
                foundFormatIndex = i;
                break;
            }
        }
        //如果没找到 就用第一个
        if(foundFormatIndex == -1)
        {
            foundFormatIndex = 0;
        }
        mSurfaceInfo.surfaceFormat = formats[foundFormatIndex];

        // present mode 当前格式
        uint32_t presentModeCount;//查询surface 支持presentmode有那些
        XJDebug_Log(vkGetPhysicalDeviceSurfacePresentModesKHR(mPhysicalDevice->XJGetPhysicalDevice(), mSurface->XJGetSurface(), &presentModeCount, nullptr));
        if(presentModeCount == 0)
        {
            spdlog::error("{0}: 显示模式数量为 0", __FILE__);
        }
        std::vector<VkPresentModeKHR> presentModes(presentModeCount);
        XJDebug_Log(vkGetPhysicalDeviceSurfacePresentModesKHR(mPhysicalDevice->XJGetPhysicalDevice(), mSurface->XJGetSurface(), &presentModeCount, presentModes.data()));
        int32_t foundPresentModeIndex = -1;
        for(int i = 0; i < presentModeCount; i++)//判断是否 是我们想要presentmode
        {
            if(presentModes[i] == settings.presentMode)
            {
                foundPresentModeIndex = i;
                break;
            }
        }
        if(foundPresentModeIndex == -1)
        {
            foundPresentModeIndex = 0;
        }
        mSurfaceInfo.presentMode = presentModes[foundPresentModeIndex];

    }
    XJSwapchainAcquireResult XJVulkanSwapchain::AcquireImage(VkSemaphore semaphore, VkFence fence)
    {
        XJSwapchainAcquireResult acquire{};

        if(!mDevice || !mDevice->IsValid() || mSwapchain == VK_NULL_HANDLE)
        {
            acquire.result = VK_ERROR_INITIALIZATION_FAILED;
            acquire.recreateNeeded = true;
            spdlog::error("{}: invalid device or swapchain", __FUNCTION__);
            return acquire;
        }

        uint32_t imageIndex = 0;
        acquire.result = vkAcquireNextImageKHR(
            mDevice->XJGetDevice(),
            mSwapchain,
            UINT64_MAX,
            semaphore,
            fence,
            &imageIndex);

        if(acquire.result == VK_ERROR_OUT_OF_DATE_KHR)
        {
            acquire.recreateNeeded = true;
            return acquire;
        }

        if(acquire.result == VK_SUBOPTIMAL_KHR)
        {
            acquire.acquired = true;
            acquire.recreateNeeded = true;
            acquire.imageIndex = imageIndex;
            mCurrentImageIndex = static_cast<int32_t>(imageIndex);
            return acquire;
        }

        if (acquire.result != VK_SUCCESS)
        {
            spdlog::error("{}: 获取交换链图片失败，错误码：{}", __FUNCTION__, vk_result_string(acquire.result));
            return acquire;
        }

        acquire.acquired = true;
        acquire.imageIndex = imageIndex;
        mCurrentImageIndex = static_cast<int32_t>(imageIndex);
        return acquire;

    }

    XJSwapchainPresentResult XJVulkanSwapchain::Present(uint32_t imageIndex, const std::vector<VkSemaphore>& waitSemaphores)
    {
        XJSwapchainPresentResult present{};

        if (!mDevice || !mDevice->IsValid())
        {
            present.result = VK_ERROR_INITIALIZATION_FAILED;
            spdlog::error("{}: device is invalid", __FUNCTION__);
            return present;
        }

        if (mSwapchain == VK_NULL_HANDLE)
        {
            present.result = VK_ERROR_INITIALIZATION_FAILED;
            present.recreateNeeded = true;
            spdlog::error("{}: swapchain is null", __FUNCTION__);
            return present;
        }

        XJVulkanQueue* presentQueue = mDevice->XJGetFirstPresentQueue();
        if (!presentQueue || presentQueue->XJGetQueue() == VK_NULL_HANDLE)
        {
            present.result = VK_ERROR_INITIALIZATION_FAILED;
            spdlog::error("{}: present queue is null", __FUNCTION__);
            return present;
        }

        VkPresentInfoKHR presentInfo{};
        presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
        presentInfo.waitSemaphoreCount = static_cast<uint32_t>(waitSemaphores.size());
        presentInfo.pWaitSemaphores = waitSemaphores.empty() ? nullptr : waitSemaphores.data();
        presentInfo.swapchainCount = 1;
        presentInfo.pSwapchains = &mSwapchain;
        presentInfo.pImageIndices = &imageIndex;

        present.result = vkQueuePresentKHR(presentQueue->XJGetQueue(), &presentInfo);

        if (present.result == VK_ERROR_OUT_OF_DATE_KHR || present.result == VK_SUBOPTIMAL_KHR)
        {
            present.recreateNeeded = true;
            return present;
        }

        if (present.result != VK_SUCCESS)
        {
            spdlog::error("{}: present failed: {}", __FUNCTION__, vk_result_string(present.result));
            return present;
        }

        present.presented = true;
        return present;
    }

}
