#include "Graphic/XJVulkanRenderPass.h"
#include "Graphic/XJVulkanDevice.h"
#include "Graphic/XJVulkanFrameBuffer.h"
#include "Graphic/XJVulkanPhysicalDevices.h"
#include <algorithm>


namespace XJ
{
    XJVulkanRenderPass::XJVulkanRenderPass(XJVulkanDevice* device, XJVulkanPhysicalDevices* physicalDevices, const std::vector<Attachment> &attachments, const std::vector<RenderSubPass> &subPasses)
                                        : mDevice(device),mPhysicalDevices(physicalDevices), mAttachments(attachments), mSubPasses(subPasses)
    {
        // 如果附件和子通道为空，创建默认配置
        if(mSubPasses.empty())
        {
            bool generatedDefaultAttachments = false;
        
            if(mAttachments.empty())
            {
                Attachment defaultColorAttachment{};
                defaultColorAttachment.flags = 0;
                defaultColorAttachment.format = device->XJGetSettings().surfaceFormat;
                defaultColorAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
                defaultColorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
                defaultColorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                defaultColorAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
                defaultColorAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
                defaultColorAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
                defaultColorAttachment.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
                defaultColorAttachment.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
            
                Attachment defaultDepthAttachment{};
                defaultDepthAttachment.flags = 0;
                defaultDepthAttachment.format = VK_FORMAT_UNDEFINED;
                defaultDepthAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
                defaultDepthAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
                defaultDepthAttachment.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
                defaultDepthAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
                defaultDepthAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
                defaultDepthAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
                defaultDepthAttachment.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
                defaultDepthAttachment.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
            
                mAttachments.push_back(defaultColorAttachment);
                mAttachments.push_back(defaultDepthAttachment);
                generatedDefaultAttachments = true;
            
                spdlog::debug("添加默认颜色/深度附件，颜色格式: {}", vk_format_string(device->XJGetSettings().surfaceFormat));
            }
        
            if (mAttachments.empty())
            {
                spdlog::error("创建默认子通道失败：没有附件");
                throw std::runtime_error("XJVulkanRenderPass failed: no attachments for default subpass");
            }
        
            RenderSubPass defaultSubPass{};
            defaultSubPass.colorAttachments = {0};
            defaultSubPass.sampleCount = VK_SAMPLE_COUNT_1_BIT;
        
            if (generatedDefaultAttachments && mAttachments.size() > 1)
            {
                defaultSubPass.depthStencilAttachments = {1};
                spdlog::debug("创建默认子通道: 颜色附件索引=0, 深度附件索引=1");
            }
            else
            {
                spdlog::debug("创建默认子通道: 颜色附件索引=0，无默认深度附件");
            }
        
            mSubPasses.push_back(defaultSubPass);
        
            for (size_t i = 0; i < mAttachments.size(); ++i)
            {
                spdlog::debug("Attachment {} samples: {}", i, mAttachments[i].samples);
            }
        }

         // 设置深度格式（查询设备支持的最佳深度格式）
        for (auto& attachment : mAttachments)
        {

            if ((attachment.usage & VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT) == 0 ||
                attachment.format != VK_FORMAT_UNDEFINED)
            {
                continue;
            }
            // 查询最佳深度格式
            std::vector<VkFormat> depthFormats = {
                VK_FORMAT_D32_SFLOAT_S8_UINT,
                VK_FORMAT_D24_UNORM_S8_UINT,
                VK_FORMAT_D32_SFLOAT,
                VK_FORMAT_D16_UNORM_S8_UINT,
                VK_FORMAT_D16_UNORM
            };
            
            VkFormat depthFormat = VK_FORMAT_UNDEFINED;
            for (VkFormat format : depthFormats)
            {
                VkFormatProperties props;
                vkGetPhysicalDeviceFormatProperties(mPhysicalDevices->XJGetPhysicalDevice(), format, &props);
                
                if (props.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT)
                {
                    depthFormat = format;
                    break;
                }
            }
            
            if (depthFormat == VK_FORMAT_UNDEFINED)
            {
                spdlog::error("未找到支持的深度格式");
                throw std::runtime_error("未找到支持的深度格式");
            }
            
            attachment.format = depthFormat;
            spdlog::debug("设置深度附件格式为: {}", vk_format_string(depthFormat));
        }

    
        // 创建子通道描述
        if (mSubPasses.empty())
        {
            spdlog::error("创建渲染通道失败：没有子通道");
            throw std::runtime_error("XJVulkanRenderPass failed: no subpasses");
        }

        std::vector<VkSubpassDescription> subpassDescriptions(mSubPasses.size());
        std::vector<std::vector<VkAttachmentReference>> inputAttachmentRefs(mSubPasses.size());
        std::vector<std::vector<VkAttachmentReference>> colorAttachmentRefs(mSubPasses.size());
        std::vector<std::vector<VkAttachmentReference>> depthStencilAttachmentRefs(mSubPasses.size());
        std::vector<std::vector<VkAttachmentReference>> resolveAttachmentRefs(mSubPasses.size());// 解析附件引用数组

        for(uint32_t i = 0; i < mSubPasses.size();i++)
        {
            RenderSubPass subPass = mSubPasses[i];
            //输入通道
            // 输入附件
            for(const auto& inputAttachment : subPass.inputAttachments)
            {
                if (inputAttachment >= mAttachments.size())
                {
                    spdlog::error(
                        "创建渲染通道失败：subpass {} input attachment index {} 越界，attachmentCount={}",
                        i,
                        inputAttachment,
                        mAttachments.size());
                    throw std::runtime_error("XJVulkanRenderPass failed: input attachment index out of range");
                }
            
                inputAttachmentRefs[i].push_back({inputAttachment, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL });
            }
            // 颜色附件引用
            for(const auto& colorAttachment : subPass.colorAttachments)
            {
                if (colorAttachment >= mAttachments.size())
                {
                    spdlog::error(
                        "创建渲染通道失败：subpass {} color attachment index {} 越界，attachmentCount={}",
                        i,
                        colorAttachment,
                        mAttachments.size());
                    throw std::runtime_error("XJVulkanRenderPass failed: color attachment index out of range");
                }
            
                colorAttachmentRefs[i].push_back({colorAttachment, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL});
                mAttachments[colorAttachment].samples = subPass.sampleCount;
            
                if(subPass.sampleCount > VK_SAMPLE_COUNT_1_BIT)
                {
                    mAttachments[colorAttachment].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
                }
                else
                {
                    if (mAttachments[colorAttachment].finalLayout == VK_IMAGE_LAYOUT_UNDEFINED)
                    {
                        mAttachments[colorAttachment].finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
                    }
                }
            }
            //  // 深度/模板附件引用
            for(const auto& depthStencilAttachment : subPass.depthStencilAttachments)
            {
                if (depthStencilAttachment >= mAttachments.size())
                {
                    spdlog::error(
                        "创建渲染通道失败：subpass {} depth attachment index {} 越界，attachmentCount={}",
                        i,
                        depthStencilAttachment,
                        mAttachments.size());
                    throw std::runtime_error("XJVulkanRenderPass failed: depth attachment index out of range");
                }
            
                depthStencilAttachmentRefs[i].push_back({depthStencilAttachment, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL});
                mAttachments[depthStencilAttachment].samples = subPass.sampleCount; // 设置附件的采样数
            }
            //// 多重采样解析附件
            if(subPass.sampleCount > VK_SAMPLE_COUNT_1_BIT)
            {
                if (colorAttachmentRefs[i].empty())
                {
                    spdlog::error("创建渲染通道失败：subpass {} 使用 MSAA 但没有颜色附件", i);
                    throw std::runtime_error("XJVulkanRenderPass failed: MSAA subpass has no color attachments");
                }
            
                resolveAttachmentRefs[i].reserve(colorAttachmentRefs[i].size());

                for (const auto& colorRef : colorAttachmentRefs[i])
                {
                    const Attachment& colorAttachment = mAttachments[colorRef.attachment];

                    Attachment mAttachment{};
                    mAttachment.format = device->XJGetSettings().surfaceFormat; // 使用与颜色附件相同的格式
                    mAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;// 多重采样附件通常不需要加载
                    mAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;// 多重采样附件通常需要存储以供解析使用
                    mAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;// 多重采样附件通常不需要存储
                    mAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;// 多重采样附件通常不需要存储
                    mAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;// 解析附件通常不需要预定义布局
                    mAttachment.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;// 多重采样附件通常不需要存储
                    mAttachment.samples = VK_SAMPLE_COUNT_1_BIT; // 解析附件通常不需要多重采样
                    mAttachment.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
                    
                    mAttachments.push_back(mAttachment); // 添加一个新的附件用于多重采样
                    resolveAttachmentRefs[i].push_back({// 设置解析附件引用
                        static_cast<uint32_t>(mAttachments.size() - 1),
                        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
                    });
                }

                mSubPasses[i].resolveAttachments.clear();
                mSubPasses[i].resolveAttachments.reserve(resolveAttachmentRefs[i].size());
                for (const auto& resolveRef : resolveAttachmentRefs[i])
                {
                    mSubPasses[i].resolveAttachments.push_back(resolveRef.attachment);
                }
            } 
            //subpass 描述
            subpassDescriptions[i].flags = 0;
            subpassDescriptions[i].pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
            subpassDescriptions[i].inputAttachmentCount = static_cast<uint32_t>(inputAttachmentRefs[i].size());
            subpassDescriptions[i].pInputAttachments = inputAttachmentRefs[i].data();
            subpassDescriptions[i].colorAttachmentCount = static_cast<uint32_t>(colorAttachmentRefs[i].size());
            subpassDescriptions[i].pColorAttachments = colorAttachmentRefs[i].data();
            subpassDescriptions[i].pResolveAttachments = resolveAttachmentRefs[i].empty() ? nullptr : resolveAttachmentRefs[i].data(); // 只有在多重采样时才使用解析附件
            subpassDescriptions[i].pDepthStencilAttachment = depthStencilAttachmentRefs[i].empty() ? nullptr : depthStencilAttachmentRefs[i].data();
            subpassDescriptions[i].preserveAttachmentCount = 0;
            subpassDescriptions[i].pPreserveAttachments = nullptr;

        }
        // ImGui can sample an offscreen attachment from any pixel, including in another window.
        const bool sampledOutput = std::any_of(mAttachments.begin(), mAttachments.end(),
            [](const Attachment& attachment)
            {
                return (attachment.usage & VK_IMAGE_USAGE_SAMPLED_BIT) &&
                       attachment.finalLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            });
        std::vector<VkSubpassDependency> dependencies;
        dependencies.reserve(mSubPasses.size() + 1);
        
        // 外部 -> 第一个子通道
        VkSubpassDependency externalToFirst{};
        externalToFirst.srcSubpass = VK_SUBPASS_EXTERNAL;
        externalToFirst.dstSubpass = 0;
        // Include the previous depth store even when the next initialLayout is UNDEFINED.
        externalToFirst.srcStageMask =
            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
            VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
            VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        externalToFirst.dstStageMask = externalToFirst.srcStageMask;
        externalToFirst.srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        externalToFirst.dstAccessMask =
            VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
            VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
            VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        externalToFirst.dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;
        if (sampledOutput)
        {
            externalToFirst.srcStageMask |= VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
            externalToFirst.srcAccessMask |= VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
            externalToFirst.dependencyFlags = 0;
        }
        dependencies.push_back(externalToFirst);
        
        // 相邻子通道依赖：0 -> 1, 1 -> 2, ...
        for (uint32_t subpassIndex = 0; subpassIndex + 1 < static_cast<uint32_t>(mSubPasses.size()); ++subpassIndex)
        {
            VkSubpassDependency dependency{};
            dependency.srcSubpass = subpassIndex;
            dependency.dstSubpass = subpassIndex + 1;
        
            dependency.srcStageMask =
                VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
            dependency.dstStageMask =
                VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
                VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
        
            dependency.srcAccessMask =
                VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
            dependency.dstAccessMask =
                VK_ACCESS_INPUT_ATTACHMENT_READ_BIT |
                VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        
            dependency.dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;
            dependencies.push_back(dependency);
        }
        
        // 最后一个子通道 -> 外部
        VkSubpassDependency lastToExternal{};
        lastToExternal.srcSubpass = static_cast<uint32_t>(mSubPasses.size() - 1);
        lastToExternal.dstSubpass = VK_SUBPASS_EXTERNAL;
        lastToExternal.srcStageMask =
            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
            VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        lastToExternal.dstStageMask =
            VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
        lastToExternal.srcAccessMask =
            VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
            VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        lastToExternal.dstAccessMask = 0;
        lastToExternal.dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;
        if (sampledOutput)
        {
            // Make the color store and final layout transition visible to later ImGui draws.
            lastToExternal.dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
            lastToExternal.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            lastToExternal.dependencyFlags = 0;
        }
        dependencies.push_back(lastToExternal);

        //createinfo 结构体
        std::vector<VkAttachmentDescription> vkAttachments;
        vkAttachments.reserve(mAttachments.size());
        for (const auto& attachment : mAttachments)
        {
            VkAttachmentDescription vkAttachment{};
            vkAttachment.flags = 0;
            vkAttachment.format = attachment.format;
            vkAttachment.samples = attachment.samples;
            vkAttachment.loadOp = attachment.loadOp;
            vkAttachment.storeOp = attachment.storeOp;
            vkAttachment.stencilLoadOp = attachment.stencilLoadOp;
            vkAttachment.stencilStoreOp = attachment.stencilStoreOp;
            vkAttachment.initialLayout = attachment.initialLayout;
            vkAttachment.finalLayout = attachment.finalLayout;
            vkAttachments.push_back(vkAttachment);
        }

        //创建渲染通道
        VkRenderPassCreateInfo renderPassInfo{};
        renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        renderPassInfo.pNext = nullptr;
        renderPassInfo.flags = 0;
        renderPassInfo.attachmentCount = static_cast<uint32_t>(vkAttachments.size());
        renderPassInfo.pAttachments = vkAttachments.data();
        renderPassInfo.subpassCount = static_cast<uint32_t>(mSubPasses.size());
        renderPassInfo.pSubpasses = subpassDescriptions.data();
        renderPassInfo.dependencyCount = static_cast<uint32_t>(dependencies.size());
        renderPassInfo.pDependencies = dependencies.data(); 

        VkResult result = vkCreateRenderPass(mDevice->XJGetDevice(), &renderPassInfo, nullptr, &mRenderPass);
        if (result != VK_SUCCESS)
        {
            spdlog::error("创建渲染通道失败: {}", vk_result_string(result));
            throw std::runtime_error("创建渲染通道失败");
        }
        
        // 检查附件布局设置
        if (!mAttachments.empty())
        {
            spdlog::debug(
                "渲染通道创建成功，附件详细信息：{0}, {1}, {2}",
                __FUNCTION__,
                mAttachments[0].finalLayout,
                mAttachments[0].initialLayout);
        }
        else
        {
            spdlog::debug("渲染通道创建成功，无附件：{0}", __FUNCTION__);
        }
        
        for (size_t i = 0; i < mAttachments.size(); ++i) {
            const auto& attach = mAttachments[i];
            spdlog::debug("附件[{}]: format={}, initialLayout={}, finalLayout={}, samples={}", 
                         i, vk_format_string(attach.format), 
                         attach.initialLayout, attach.finalLayout, attach.samples);
        }
        
        spdlog::trace("渲染通道{0}:{1}, 附件数量:{2}, 子通道数量:{3}, 依赖数量:{4}", 
            __FUNCTION__, (void*)mRenderPass, mAttachments.size(), mSubPasses.size(), dependencies.size());
    }
    
    XJVulkanRenderPass::~XJVulkanRenderPass()
    {
        if (!mDevice || !mDevice->IsValid())
        {
            return;
        }

        auto& lifetime = mDevice->XJGetLifetimeManager();
        lifetime.Retire<vkDestroyRenderPass>(XJGPUReleasePhase::RenderPass, mRenderPass);
    }
    //开启渲染
    bool XJVulkanRenderPass::BeginRenderPass(VkCommandBuffer commandBuffer, XJVulkanFrameBuffer* framebuffer, const std::vector<VkClearValue>& clearValues) const
    {
        if (!framebuffer) 
        {
            spdlog::error("Null framebuffer passed to BeginRenderPass");
            return false;
        }
        if (!framebuffer->IsValid()) {
            spdlog::error("Invalid framebuffer passed to BeginRenderPass");
            return false;
        }
        VkRenderPassBeginInfo renderPassBeginInfo{};//渲染通道开始信息
        renderPassBeginInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        renderPassBeginInfo.pNext = nullptr;
        renderPassBeginInfo.renderPass = mRenderPass;
        renderPassBeginInfo.framebuffer = framebuffer->XJGetFrameBuffer();
        renderPassBeginInfo.renderArea.offset = {0, 0};//渲染区域的偏移量
        renderPassBeginInfo.renderArea.extent = {framebuffer->XJGetWidth(), framebuffer->XJGetHeight()};//渲染区域的宽高
        renderPassBeginInfo.clearValueCount = static_cast<uint32_t>(clearValues.size());//清除值的数量
        renderPassBeginInfo.pClearValues = clearValues.data();//清除值

        vkCmdBeginRenderPass(commandBuffer, &renderPassBeginInfo, VK_SUBPASS_CONTENTS_INLINE);
        return true;   // 执行成功，返回 true
    }
    void XJVulkanRenderPass::EndRenderPass(VkCommandBuffer commandBuffer) const
    {
        vkCmdEndRenderPass(commandBuffer);
    }
}
