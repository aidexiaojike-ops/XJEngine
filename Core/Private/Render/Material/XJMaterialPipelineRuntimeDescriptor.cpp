#include "Render/Material/XJMaterialPipelineRuntimeDescriptor.h"

#include "Graphic/XJVulkanBuffer.h"
#include "Graphic/XJVulkanDescriptorSet.h"
#include "Render/Shader/XJShaderDescriptorLayoutBuilder.h"
#include <limits>

namespace XJ
{
    std::optional<XJMaterialDescriptorAllocationPlan>
    XJMaterialPipelineRuntimeDescriptor::BuildAllocationPlan(//构建分配计划
        uint32_t currentCapacity,
        uint32_t requiredMaterialCount,
        uint32_t frameSlotCount,
        uint32_t materialUboCount)
    {
        if (frameSlotCount == 0 || currentCapacity > MaximumMaterialCapacity)
            return std::nullopt;

        uint32_t capacity = currentCapacity == 0 ? InitialMaterialCapacity : currentCapacity;

        while (capacity < requiredMaterialCount)
        {
            if (capacity >= MaximumMaterialCapacity ||
                capacity > MaximumMaterialCapacity / 2)
            {
                return std::nullopt;
            }

            capacity *= 2;
        }
        const uint64_t descriptorCount = static_cast<uint64_t>(capacity) * frameSlotCount;//计算描述符数量
        const uint64_t maximumCount = std::numeric_limits<uint32_t>::max();
        if (descriptorCount > maximumCount / 2 ||
            (materialUboCount != 0 && descriptorCount > maximumCount / materialUboCount))
        {
            return std::nullopt;
        }
        const uint64_t maxSets = descriptorCount * 2;
        const uint64_t uboBufferCount = descriptorCount * materialUboCount;

        return XJMaterialDescriptorAllocationPlan{
            capacity,
            static_cast<uint32_t>(descriptorCount),
            static_cast<uint32_t>(maxSets),
            static_cast<uint32_t>(uboBufferCount)
        };
    }

    bool XJMaterialPipelineRuntimeDescriptor::ReCreateMaterialDescPool(
        XJVulkanDevice* device,
        XJMaterialPipelineRuntime& runtime,
        uint32_t materialCount)
    {

        const auto plan = BuildAllocationPlan(
            runtime.LastDescriptorSetCount,
            materialCount,
            RENDERER_NUM_BUFFER,
            static_cast<uint32_t>(
                runtime.ShaderLayout.MaterialUboLayouts.size()));

        if (!plan)
        {
            spdlog::error(
                "Descriptor pool capacity exceeded, request={}",
                materialCount);
            return false;
        }
        if (!device)
        {
            spdlog::error("ReCreateMaterialDescPool failed: device is null.");
            return false;
        }

        if (!runtime.IsValid())
        {
            spdlog::error("ReCreateMaterialDescPool failed: pipeline runtime is invalid.");
            return false;
        }
        const uint32_t newDescriptorSetCount = plan->MaterialCapacity;
        // 先构建完整的新版本。失败时原池及各帧的 UBO 保持有效。
        std::vector<VkDescriptorPoolSize> poolSizes;

        const uint32_t totalDescriptorSetCount = plan->DescriptorSetsPerLayout;

        auto paramPoolSizes = BuildDescriptorPoolSizes(
            runtime.ShaderLayout.Reflection,
            runtime.ShaderLayout.MaterialParameterSet,
            totalDescriptorSetCount);

        auto resourcePoolSizes = BuildDescriptorPoolSizes(
            runtime.ShaderLayout.Reflection,
            runtime.ShaderLayout.MaterialResourceSet,
            totalDescriptorSetCount);

        poolSizes.insert(poolSizes.end(), paramPoolSizes.begin(), paramPoolSizes.end());

        for (const auto& poolSize : resourcePoolSizes)
            AddDescriptorPoolSize(poolSizes, poolSize.type, poolSize.descriptorCount);
        //申请材质
        auto pool = std::make_shared<XJVulkanDescriptorPool>(device, plan->MaxSets, poolSizes);
        if (!pool->XJGetDescriptorPool())
            return false;
        auto parameters = pool->AllocateDescriptorSet(
            runtime.MaterialParamDescSetLayout.get(), totalDescriptorSetCount);
        auto resources = pool->AllocateDescriptorSet(
            runtime.MaterialResourceDescSetLayout.get(), totalDescriptorSetCount);
        if (parameters.size() != totalDescriptorSetCount ||
            resources.size() != totalDescriptorSetCount)
        {
            spdlog::error("ReCreateMaterialDescPool failed: descriptor set allocation count mismatch.");
            return false;
        }
        // 扩容后帧槽步长改变，复用旧下标可能覆盖另一帧正在读取的缓冲区。
        decltype(runtime.MaterialUboBuffers) buffers(plan->MaterialUboBufferCount);
        decltype(runtime.MaterialUboBufferSizes) sizes(plan->MaterialUboBufferCount, 0);
        runtime.MaterialDescriptorPool.swap(pool);
        runtime.MaterialParamDescSets.swap(parameters);
        runtime.MaterialResourceDescSets.swap(resources);
        runtime.MaterialUboBuffers.swap(buffers);
        runtime.MaterialUboBufferSizes.swap(sizes);
        runtime.LastDescriptorSetCount = newDescriptorSetCount;

        return true;
    }
}
