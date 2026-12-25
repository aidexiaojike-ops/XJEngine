#ifndef XJ_TEXTURE_H
#define XJ_TEXTURE_H

#include "Graphic/VulkanCommon.h"

#include <memory>
#include <cstdint>
#include <cstddef>

namespace XJ
{
    class XJVulkanDevice;
    class XJVulkanImage;
    class XJVulkanImageView;

    // class XJVulkanTextureSampler;
    struct RGBAColor//每个像素的信息
    {   
        uint8_t r;
        uint8_t g;
        uint8_t b;
        uint8_t a;
        
    };

    static_assert(sizeof(RGBAColor) == 4);

    class XJTexture
    {
        private:
            void CreateImage(XJVulkanDevice* device, size_t size, const void* data);//图片数据大小 和所有数据

            uint32_t mWidth = 0;
            uint32_t mHeight = 0;
            /* data */
            std::shared_ptr<XJVulkanImage> mImage;
            std::shared_ptr<XJVulkanImageView> mImageView;
            // std::shared_ptr<XJVulkanTextureSampler> mTextureSampler;

            


          
        public:
            XJTexture(XJVulkanDevice* device, uint32_t width, uint32_t height, const void* pixels, VkFormat format =
                    VK_FORMAT_R8G8B8A8_UNORM);//图片的长宽高 和像素信息
            ~XJTexture();

            XJTexture(const XJTexture&) = delete;
            XJTexture& operator=(const XJTexture&) = delete;

            bool IsValid() const;

            uint32_t XJGetWidth() const { return mWidth; }
            uint32_t XJGetHeight() const{return mHeight;}

            VkFormat GetFormat() const
            {
                return mFormat;
            }


            XJVulkanImage *XJGetImage() const {return mImage.get();}
            XJVulkanImageView *XJGetImageView() const {return mImageView.get();}
        
            VkFormat mFormat = VK_FORMAT_UNDEFINED;
            
    };
}



#endif
