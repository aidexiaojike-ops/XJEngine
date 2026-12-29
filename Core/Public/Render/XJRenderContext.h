#ifndef XJ_RENDER_CONTEXT_H
#define XJ_RENDER_CONTEXT_H


#include "Graphic/XJVulkanInstance.h"
#include "Graphic/XJVulkanSurface.h"
#include "Graphic/XJVulkanPhysicalDevices.h"
#include "Graphic/XJVulkanDevice.h"
#include "Graphic/XJVulkanSwapchain.h"

namespace XJ
{
    class XJGlfwWindow;

    class XJRenderContext
    {
        public:
            XJRenderContext(XJGlfwWindow *mWindow);
            ~XJRenderContext();

            XJVulkanSwapchain* XJGetSwapchain() const { return mSwapchain.get(); }
            XJVulkanDevice* XJGetDevice() const { return mDevice.get(); }
            XJVulkanSurface* XJGetSurface() const { return mSurface.get(); }
            XJVulkanPhysicalDevices* XJGetPhysicalDevices() const { return mPhysicalDevices.get(); }
            XJVulkanInstance* XJGetInstance() const { return mInstance.get(); }

            // 同一帧内所有渲染目标共享时间和帧号，缓冲槽位由 Renderer 轮换。
            void SetFrameInfo(uint64_t frameId, float time)
            {
                mFrameId = frameId;
                mTime = time;
            }
            uint64_t GetFrameId() const { return mFrameId; }
            float GetTime() const { return mTime; }
            uint32_t GetFrameSlot() const { return mFrameSlot; }

        private:
            friend class XJRenderer;
            uint64_t mFrameId = 0;
            float mTime = 0.0f;
            uint32_t mFrameSlot = 0;


            std::unique_ptr<XJVulkanInstance>    mInstance;
            std::unique_ptr<XJVulkanSurface>     mSurface;
            std::unique_ptr<XJVulkanPhysicalDevices> mPhysicalDevices;
            std::unique_ptr<XJVulkanDevice>      mDevice;
            std::unique_ptr<XJVulkanSwapchain>   mSwapchain;
    };
}


#endif