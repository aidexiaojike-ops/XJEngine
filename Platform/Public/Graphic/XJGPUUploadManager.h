#ifndef XJ_GPU_UPLOAD_MANAGER_H
#define XJ_GPU_UPLOAD_MANAGER_H

#include <cstddef>

namespace XJ
{
    class XJVulkanBuffer;
    class XJVulkanImage;

    // 在渲染线程上传新资源的初始数据。返回成功表示已提交，GPU 可能仍在执行。
    // 提交前已复制 CPU 数据，调用方无需保留原始指针。
    class XJGPUUploadManager
    {
        public:
            static bool UploadBuffer(XJVulkanBuffer& target, const void* data, size_t size);

            // 仅用于首次上传紧密排列的 RGBA8 纹理，初始布局为 UNDEFINED。
            static bool UploadTexture(XJVulkanImage& target, const void* pixels, size_t size);
    };
}

#endif
