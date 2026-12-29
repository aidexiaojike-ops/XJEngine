#include "Render/Resource/XJMaterialFactory.h"

#include "Render/Material/XJMaterialParameterBlockBuilder.h"
#include "Render/Material/XJSurfaceMaterialBindingUtils.h"


#include "Asset/Serialization/XJShaderAssetSerializer.h"
#include <spdlog/spdlog.h>
#include <algorithm>

namespace XJ
{
    namespace
    {
        glm::vec4 ReadVec4Parameter(const XJMaterialAsset& asset, const std::string& name, const glm::vec4& fallback)
        {
            const XJMaterialParameterValue* value = asset.FindParameter(name);
            if (!value)
                return fallback;

            if (std::holds_alternative<glm::vec4>(*value))
                return std::get<glm::vec4>(*value);

            if (std::holds_alternative<glm::vec3>(*value))
            {
                const glm::vec3& v = std::get<glm::vec3>(*value);
                return glm::vec4(v, fallback.w);
            }

            return fallback;
        }

        XJAssetHandle ReadTextureParameter(const XJMaterialAsset& asset, const std::string& name, XJAssetHandle fallback)
        {
            const XJMaterialParameterValue* value = asset.FindParameter(name);
            if (!value)
                return fallback;

            if (std::holds_alternative<XJAssetHandle>(*value))
                return std::get<XJAssetHandle>(*value);

            return fallback;
        }

        bool BuildRuntimeMaterialData(const XJMaterialAsset& asset, XJMaterial& material)
        {
            if (asset.ShaderPath.empty())
            {
                spdlog::warn("Material runtime build failed: shader path is empty.");
                return false;
            }
        
            auto shaderAsset = XJShaderAssetSerializer::LoadFromFile(asset.ShaderPath);
            if (!shaderAsset)
            {
                spdlog::warn("Material runtime build failed: shader asset load failed: {}", asset.ShaderPath.string());
                return false;
            }
        
            if (!shaderAsset->Reflection.Valid)
            {
                spdlog::warn("Material runtime build failed: shader reflection invalid: {}", asset.ShaderPath.string());
                for (const auto& error : shaderAsset->Reflection.Errors)
                    spdlog::warn("  reflection: {}", error);
                return false;
            }
        
            XJMaterialParameterLayout layout;
            XJMaterialParameterLayoutBuildResult layoutResult = layout.Build(shaderAsset->Schema, shaderAsset->Reflection);
            if (!layoutResult.Valid)
            {
                spdlog::warn("Material runtime build failed: layout invalid: {}", asset.ShaderPath.string());
                for (const auto& error : layoutResult.Errors)
                    spdlog::warn("  layout error: {}", error);
                for (const auto& warning : layoutResult.Warnings)
                    spdlog::warn("  layout warning: {}", warning);
                return false;
            }
        
            std::unordered_map<uint64_t, XJMaterialParameterBlock> blocks;
            XJMaterialParameterBlockBuildResult blockResult =
                XJMaterialParameterBlockBuilder::BuildBlocks(asset, layout, blocks);
        
            if (!blockResult.Valid)
            {
                spdlog::warn("Material runtime build failed: block invalid: {}", asset.ShaderPath.string());
                for (const auto& error : blockResult.Errors)
                    spdlog::warn("  block error: {}", error);
                for (const auto& warning : blockResult.Warnings)
                    spdlog::warn("  block warning: {}", warning);
                return false;
            }
        
            material.SetParameterLayout(layout);
            material.SetParameterBlocks(blocks);
            material.SetTextureBindings(layout.GetTextureBindings());
            material.SetShaderPath(asset.ShaderPath);
        
            spdlog::debug(
                "Material runtime build ok: ubo='{}', size={}, params={}, textures={}",
                layout.GetUboName(),
                layout.GetUboSize(),
                layout.GetParameterBindings().size(),
                layout.GetTextureBindings().size());
            
            return true;
        }

        void SetSamplerTextureFallback(XJSurfaceMaterial& material,
            const XJMaterialTextureBinding& binding,
            const std::shared_ptr<XJTexture>& defaultTexture,
            const std::shared_ptr<XJSampler>& defaultSampler)
        {
            if (binding.SamplerName.empty())
                return;
        
            material.SetSamplerTextureView(binding.SamplerName, defaultTexture, defaultSampler);
            material.UpdateSamplerTextureViewEnable(binding.SamplerName, false);
        }

        void ApplyFallbackSurfaceTextureViews(XJSurfaceMaterial& material, const std::shared_ptr<XJTexture>& defaultTexture, const std::shared_ptr<XJSampler>& defaultSampler)
        {
            material.SetTextureView(SURFACE_MAT_BASE_COLOR, defaultTexture, defaultSampler);
            material.UpdateTextureViewEnable(SURFACE_MAT_BASE_COLOR, false);
        }

        void ApplyFallbackSamplerTextureViews(XJSurfaceMaterial& material, const std::shared_ptr<XJTexture>& defaultTexture, const std::shared_ptr<XJSampler>& defaultSampler)
        {
            if (!defaultTexture || !defaultSampler)
                return;

            for (const auto& binding : material.GetTextureBindings())
            {
                SetSamplerTextureFallback(material, binding, defaultTexture, defaultSampler);
            }
        }
        
        bool IsRealTextureLoaded(const std::shared_ptr<XJTexture>& texture,
            const std::shared_ptr<XJTexture>& fallback)
        {
            return texture != nullptr && texture != fallback;
        }

        void SetSurfaceSlotTextureFallback(
            XJSurfaceMaterial& material,
            const XJMaterialTextureBinding& binding,
            const std::shared_ptr<XJTexture>& defaultTexture,
            const std::shared_ptr<XJSampler>& defaultSampler)
        {
            const uint32_t slot = ResolveSurfaceTextureSlot(binding);
        
            material.SetTextureView(slot, defaultTexture, defaultSampler);
            material.UpdateTextureViewEnable(slot, false);
        }

        void SetTextureFallbackForBinding(XJSurfaceMaterial& material,
            const XJMaterialTextureBinding& binding,
            const std::shared_ptr<XJTexture>& defaultTexture,
            const std::shared_ptr<XJSampler>& defaultSampler)
        {
            SetSamplerTextureFallback(material, binding, defaultTexture, defaultSampler);
            SetSurfaceSlotTextureFallback(material, binding, defaultTexture, defaultSampler);
        }

        void SetTextureForBinding(
            XJSurfaceMaterial& material,
            const XJMaterialTextureBinding& binding,
            const std::shared_ptr<XJTexture>& texture,
            const std::shared_ptr<XJSampler>& sampler,
            bool enable)
        {
            if (!binding.SamplerName.empty())
            {
                material.SetSamplerTextureView(binding.SamplerName, texture, sampler);
                material.UpdateSamplerTextureViewEnable(binding.SamplerName, enable);
            }
        
            const uint32_t slot = ResolveSurfaceTextureSlot(binding);
            material.SetTextureView(slot, texture, sampler);
            material.UpdateTextureViewEnable(slot, enable);
        }
    }


    void XJMaterialFactory::ApplyTextureBindings(XJSurfaceMaterial& material, const XJMaterialAsset& asset, const std::shared_ptr<XJTexture>& defaultTexture, const std::shared_ptr<XJSampler>& defaultSampler)
    {
        if (!defaultTexture || !defaultSampler)
        {
            spdlog::warn("ApplyTextureBindings skipped fallback setup: default texture or sampler is null.");
            return;
        }

        // First make every reflected sampler descriptor valid. Some samplers are not schema-exposed
        // but still declared in shader and must receive a descriptor write.
        ApplyFallbackSamplerTextureViews(material, defaultTexture, defaultSampler);
        ApplyFallbackSurfaceTextureViews(material, defaultTexture, defaultSampler);

        
        for (const auto& binding : material.GetTextureBindings())
        {
            // Non-exposed reflected samplers still keep fallback descriptor, but are not controlled by .xjmat.
            if (!binding.ExposedBySchema || binding.ParameterName.empty())
                continue;       

            const XJAssetHandle textureHandle =
                ReadTextureParameter(asset, binding.ParameterName, static_cast<XJAssetHandle>(0));      

            if (textureHandle == 0)
            {
                SetTextureFallbackForBinding(material, binding, defaultTexture, defaultSampler);

                spdlog::debug(
                    "Material texture cleared: material='{}', parameter='{}', sampler='{}', binding={}",
                    asset.mPath.string(),
                    binding.ParameterName,
                    binding.SamplerName,
                    binding.Binding);

                continue;
            }       

            // 由项目的资源管理器解析贴图，失败时仍为反射出的描述符绑定占位纹理。
            auto texture = mTextureResolver ? mTextureResolver(textureHandle) : nullptr;
            const bool loadedRealTexture = texture != nullptr && texture != defaultTexture;     

            if (!loadedRealTexture)
            {
                SetTextureFallbackForBinding(material, binding, defaultTexture, defaultSampler);

                spdlog::warn(
                    "Material texture fallback: material='{}', parameter='{}', sampler='{}', handle={} failed to load real texture.",
                    asset.mPath.string(),
                    binding.ParameterName,
                    binding.SamplerName,
                    textureHandle);

                continue;
            }

            SetTextureForBinding(
                material,
                binding,
                texture,
                defaultSampler,
                true);

            spdlog::debug(
                "Material texture bound: material='{}', parameter='{}', sampler='{}', binding={}, handle={}",
                asset.mPath.string(),
                binding.ParameterName,
                binding.SamplerName,
                binding.Binding,
                textureHandle);
        }

    }


    std::shared_ptr<XJSurfaceMaterial> XJMaterialFactory::CreateFromAsset(
        const XJMaterialAsset& asset,
        const std::shared_ptr<XJTexture>& defaultTexture,
        const std::shared_ptr<XJSampler>& defaultSampler)
    {
        if (!defaultTexture || !defaultSampler)
        {
            spdlog::error("Material creation requires fallback resources.");
            return nullptr;
        }

        // 统一分配上传槽位和实例 ID，失败的材质不会进入场景作用域。
        auto material = CreateMaterial<XJSurfaceMaterial>();
        if (!BuildRuntimeMaterialData(asset, *material) || !material->HasRuntimeParameterBlock())
        {
            spdlog::error("Material runtime build failed: {}", asset.mPath.string());
            return nullptr;
        }

        material->SetParameterValue("BaseColor", ReadVec4Parameter(asset, "BaseColor", asset.BaseColorFactor));
        ApplyTextureBindings(*material, asset, defaultTexture, defaultSampler);
        return material;
    }

    std::shared_ptr<XJSurfaceMaterial> XJMaterialFactory::CreateDefaultMaterial(
        const std::shared_ptr<XJTexture>& defaultTexture,
        const std::shared_ptr<XJSampler>& defaultSampler,
        const std::filesystem::path& shaderPath)
    {
        XJMaterialAsset asset;
        asset.Version = 2;
        asset.ShaderPath = shaderPath;
        asset.Parameters["BaseColor"] = glm::vec4(0.8f, 0.6f, 0.2f, 1.0f);
        asset.Parameters["AlbedoTexture"] = XJAssetHandle{0};
        return CreateFromAsset(asset, defaultTexture, defaultSampler);
    }

    void XJMaterialFactory::ClearExpiredMaterials()
    {
        std::scoped_lock lock(mMutex);
        for (auto& [type, materials] : mMaterials)
        {
            // 只收缩尾部。中间空槽由 CreateMaterial 复用，存活材质的索引不能移动。
            while (!materials.empty() && materials.back().expired())
                materials.pop_back();
        }
    }
}
