#include "Renderer/DeferredRenderer.h"
#include "Renderer/AssetRegistry.h"
#include "Renderer/Mesh.h"
#include "Renderer/MeshLibrary.h"
#include "Renderer/InstanceBuffer.h"
#include "Renderer/ReflectionProbeLibrary.h"
#include "Renderer/BonePaletteBuffer.h"
#include "Utils/Log.h"
#include "Utils/Paths.h"
#include "Utils/Frustum.h"

#include <glad/glad.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <random>

namespace {

glm::vec2 HaltonJitter(uint32_t frame, uint32_t width, uint32_t height)
{
    auto halton = [](uint32_t index, uint32_t base)
    {
        float f = 1.0f;
        float r = 0.0f;
        while (index > 0u)
        {
            f /= static_cast<float>(base);
            r += f * static_cast<float>(index % base);
            index /= base;
        }
        return r;
    };

    const uint32_t index = (frame % 16u) + 1u;
    const float jx = halton(index, 2u) - 0.5f;
    const float jy = halton(index, 3u) - 0.5f;

    constexpr float kAmplitude = 0.7f;
    return glm::vec2(jx * kAmplitude * 2.0f / static_cast<float>(width > 0 ? width : 1),
                     jy * kAmplitude * 2.0f / static_cast<float>(height > 0 ? height : 1));
}

struct LightUniformNames
{
    std::string Position, Range, Direction, Intensity, Color, LightType, InnerCutoff, OuterCutoff;
    std::string ShadowMode, ShadowStrength, BiasMultiplier, ShadowSlot;
};

const std::array<LightUniformNames, Binax::kMaxLights>& GetLightUniformNames()
{
    static const auto names = []() {
        std::array<LightUniformNames, Binax::kMaxLights> arr;
        for (int i = 0; i < Binax::kMaxLights; ++i)
        {
            const std::string base = "u_Lights[" + std::to_string(i) + "].";
            auto& n = arr[i];
            n.Position = base + "Position";       n.Range = base + "Range";
            n.Direction = base + "Direction";     n.Intensity = base + "Intensity";
            n.Color = base + "Color";             n.LightType = base + "LightType";
            n.InnerCutoff = base + "InnerCutoff"; n.OuterCutoff = base + "OuterCutoff";
            n.ShadowMode     = base + "ShadowMode";
            n.ShadowStrength = base + "ShadowStrength";
            n.BiasMultiplier = base + "BiasMultiplier";
            n.ShadowSlot     = base + "ShadowSlot";
        }
        return arr;
    }();
    return names;
}

} 

namespace Binax {

DeferredRenderer::DeferredRenderer(uint32_t width, uint32_t height)
{
    m_GBuffer = std::make_unique<GBuffer>(width, height);
    InitShaders();
    InitCullResources();
    EnsureQuad();
    EnsurePostTargets(width, height);
    GenerateSSAOKernel();
}

DeferredRenderer::~DeferredRenderer()
{
    if (m_CullFence)        glDeleteSync(m_CullFence);
    if (m_DrawIndirectSSBO) glDeleteBuffers(1, &m_DrawIndirectSSBO);
    if (m_BonesDummySSBO)   glDeleteBuffers(1, &m_BonesDummySSBO);
    if (m_DrawStateSSBO)    glDeleteBuffers(1, &m_DrawStateSSBO);
    if (m_GroupDataSSBO)    glDeleteBuffers(1, &m_GroupDataSSBO);   
    if (m_VisibleInstanceSSBO) glDeleteBuffers(1, &m_VisibleInstanceSSBO);
    if (m_InstanceLodSSBO)  glDeleteBuffers(1, &m_InstanceLodSSBO);
    if (m_LodChainSSBO)     glDeleteBuffers(1, &m_LodChainSSBO);
    if (m_ShadowIndirectSSBO) glDeleteBuffers(1, &m_ShadowIndirectSSBO);
    if (m_ShaftEBO)         glDeleteBuffers(1, &m_ShaftEBO);
    if (m_ShaftVBO)         glDeleteBuffers(1, &m_ShaftVBO);
    if (m_ShaftVAO)         glDeleteVertexArrays(1, &m_ShaftVAO);
    if (m_ParticleSSBO)          glDeleteBuffers(1, &m_ParticleSSBO);
    if (m_ParticleEmitterSSBO)   glDeleteBuffers(1, &m_ParticleEmitterSSBO);
    if (m_ParticleVisibleSSBO)   glDeleteBuffers(1, &m_ParticleVisibleSSBO);
    if (m_ParticleIndirectSSBO)  glDeleteBuffers(1, &m_ParticleIndirectSSBO);
    if (m_ParticleVAO)           glDeleteVertexArrays(1, &m_ParticleVAO);
    if (m_ParticleDepthCopyTex)  glDeleteTextures(1, &m_ParticleDepthCopyTex);
    if (m_ParticleDepthCopyFBO)  glDeleteFramebuffers(1, &m_ParticleDepthCopyFBO);
}

void DeferredRenderer::InitCullResources()
{
    glGenBuffers(1, &m_DrawStateSSBO);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_DrawStateSSBO);
    glBufferData(GL_SHADER_STORAGE_BUFFER, 8 * sizeof(uint32_t), nullptr, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

    
    if (m_BonesDummySSBO == 0)
    {
        glGenBuffers(1, &m_BonesDummySSBO);
        glm::mat4 dummy(1.0f);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_BonesDummySSBO);
        glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(glm::mat4), &dummy, GL_STATIC_DRAW);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    }
}

void DeferredRenderer::EnsureQuad()
{
    m_QuadHandle = MeshLibrary::Get().Find("FullscreenQuad");
    if (m_QuadHandle == kInvalidMesh)
    {
        auto data = Mesh::CreateFullscreenQuad();
        m_QuadHandle = MeshLibrary::Get().Add("FullscreenQuad", data.Vertices, data.Indices);
        MeshLibrary::Get().Flush();
    }
}

void DeferredRenderer::BindBonePalette()
{
    const GLuint ssbo = BonePaletteBuffer::Get().GetSSBO();
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3,
                     ssbo != 0 ? ssbo : m_BonesDummySSBO);
}

void DeferredRenderer::Resize(uint32_t width, uint32_t height)
{
    if (width == m_GBuffer->GetWidth() && height == m_GBuffer->GetHeight())
        return;

    m_GBuffer->Resize(width, height);

    if (m_HDRFBO)          m_HDRFBO->Resize(width, height);
    if (m_LDRFBO)          m_LDRFBO->Resize(width, height);
    if (m_TAAHistory[0])   m_TAAHistory[0]->Resize(width, height);
    if (m_TAAHistory[1])   m_TAAHistory[1]->Resize(width, height);

    m_TAAHistoryValid = false;
    m_HasPrevViewProj = false;
    m_TaaFrameIndex   = 0;
    m_PrevJitter      = glm::vec2(0.0f);   
    m_ShaftHistoryValid = false;
    m_HasPrevDepth      = false;
    m_HzbValid          = false;
}

void DeferredRenderer::ClearGBuffer()
{
    m_FrameStats = {};
    m_HasGeometryProjection = false;

    UpdateJitter(m_GBuffer->GetWidth(), m_GBuffer->GetHeight());

    // The G-Buffer still holds the previous frame's opaque depth here: build
    // the occlusion-culling HZB from it before the depth buffer is cleared.
    if (m_OcclusionCullingEnabled && m_HasPrevDepth && m_HzbShader)
        BuildHzb();
    else
        m_HzbValid = false;

    m_GBuffer->Bind();
    glViewport(0, 0, (GLsizei)m_GBuffer->GetWidth(), (GLsizei)m_GBuffer->GetHeight());

    GLfloat prev[4]; glGetFloatv(GL_COLOR_CLEAR_VALUE, prev);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glClearColor(prev[0], prev[1], prev[2], prev[3]);

    m_GBuffer->Unbind();

    // From now on the depth attachment is a well-defined (cleared or rendered)
    // buffer that can seed the next frame's HZB.
    m_HasPrevDepth = true;
}

void DeferredRenderer::UpdateJitter(uint32_t width, uint32_t height)
{
    m_Jitter = m_TAAEnabled ? HaltonJitter(m_TaaFrameIndex, width, height)
                            : glm::vec2(0.0f);
    m_TaaFrameIndex++;
}

glm::mat4 DeferredRenderer::JitteredProjection(const glm::mat4& projection) const
{
    glm::mat4 jitter(1.0f);
    jitter[3][0] = m_Jitter.x;
    jitter[3][1] = m_Jitter.y;
    return jitter * projection;
}

void DeferredRenderer::EnsurePostTargets(uint32_t width, uint32_t height)
{
    if (width == 0 || height == 0)
        return;

    const bool sizeChanged =
        !m_HDRFBO || m_HDRFBO->GetWidth() != width || m_HDRFBO->GetHeight() != height;

    if (!m_HDRFBO)
    {
        m_HDRFBO = std::make_unique<Framebuffer>(width, height);
        m_HDRFBO->Bind();
        m_HDRFBO->AttachColorTexture(GL_RGBA16F, GL_RGBA, GL_FLOAT, 0);
        m_HDRFBO->CheckStatus();
        m_HDRFBO->Unbind();
    }
    else m_HDRFBO->Resize(width, height);

    if (!m_LDRFBO)
    {
        m_LDRFBO = std::make_unique<Framebuffer>(width, height);
        m_LDRFBO->Bind();
        m_LDRFBO->AttachColorTexture(GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 0);
        m_LDRFBO->CheckStatus();
        m_LDRFBO->Unbind();
    }
    else m_LDRFBO->Resize(width, height);

    
    
    
    glBindTexture(GL_TEXTURE_2D, m_LDRFBO->GetColorAttachment(0));
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glBindTexture(GL_TEXTURE_2D, 0);

    if (!m_PostFBO)
    {
        m_PostFBO = std::make_unique<Framebuffer>(width, height);
        m_PostFBO->Bind();
        m_PostFBO->AttachColorTexture(GL_RGBA16F, GL_RGBA, GL_FLOAT, 0);
        m_PostFBO->CheckStatus();
        m_PostFBO->Unbind();
    }
    else m_PostFBO->Resize(width, height);

    for (uint32_t i = 0; i < kBloomMipCount; ++i)
    {
        const uint32_t mipW = std::max(1u, width  >> (i + 1));
        const uint32_t mipH = std::max(1u, height >> (i + 1));

        if (!m_BloomMips[i])
        {
            m_BloomMips[i] = std::make_unique<Framebuffer>(mipW, mipH);
            m_BloomMips[i]->Bind();
            m_BloomMips[i]->AttachColorTexture(GL_RGBA16F, GL_RGBA, GL_FLOAT, 0);
            m_BloomMips[i]->CheckStatus();
            m_BloomMips[i]->Unbind();

            glBindTexture(GL_TEXTURE_2D, m_BloomMips[i]->GetColorAttachment(0));
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glBindTexture(GL_TEXTURE_2D, 0);
        }
        else m_BloomMips[i]->Resize(mipW, mipH);
    }

    for (int i = 0; i < 2; ++i)
    {
        if (!m_TAAHistory[i])
        {
            m_TAAHistory[i] = std::make_unique<Framebuffer>(width, height);
            m_TAAHistory[i]->Bind();
            m_TAAHistory[i]->AttachColorTexture(GL_RGBA16F, GL_RGBA, GL_FLOAT, 0);
            m_TAAHistory[i]->CheckStatus();
            m_TAAHistory[i]->Unbind();

            glBindTexture(GL_TEXTURE_2D, m_TAAHistory[i]->GetColorAttachment(0));
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glBindTexture(GL_TEXTURE_2D, 0);
        }
        else m_TAAHistory[i]->Resize(width, height);
    }

    if (sizeChanged)
    {
        m_TAAHistoryValid = false;
        m_HasPrevViewProj = false;
        m_TaaFrameIndex   = 0;
    }

    if (!m_OutlineFBO)
    {
        m_OutlineFBO = std::make_unique<Framebuffer>(width, height);
        m_OutlineFBO->Bind();
        m_OutlineFBO->AttachColorTexture(GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 0);
        m_OutlineFBO->CheckStatus();
        m_OutlineFBO->Unbind();

        glBindTexture(GL_TEXTURE_2D, m_OutlineFBO->GetColorAttachment(0));
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    else
    {
        m_OutlineFBO->Resize(width, height);
    }
}

void DeferredRenderer::InitShaders()
{
    const std::string dir = "shaders/";

    const std::string geometryVert = Paths::Resolve(dir + "geometry.vert");
    const std::string geometryFrag = Paths::Resolve(dir + "geometry.frag");
    const std::string lightingVert = Paths::Resolve(dir + "lighting.vert");
    const std::string lightingFrag = Paths::Resolve(dir + "lighting.frag");
    const std::string fxaaVert     = Paths::Resolve(dir + "fxaa.vert");
    const std::string fxaaFrag     = Paths::Resolve(dir + "fxaa.frag");

    m_GeometryShader = Shader::FromFiles(geometryVert, geometryFrag);
    m_LightingShader = Shader::FromFiles(lightingVert, lightingFrag);
    m_FXAAShader     = Shader::FromFiles(fxaaVert, fxaaFrag);

    m_TAAShader     = Shader::FromFiles(lightingVert, Paths::Resolve(dir + "taa.frag"));
    m_TonemapShader = Shader::FromFiles(lightingVert, Paths::Resolve(dir + "tonemap.frag"));
    m_MotionBlurShader = Shader::FromFiles(lightingVert, Paths::Resolve(dir + "motion_blur.frag"));
    m_LensFlareShader = Shader::FromFiles(lightingVert, Paths::Resolve(dir + "lens_flare.frag"));
    m_BloomDownShader  = Shader::FromFiles(lightingVert, Paths::Resolve(dir + "bloom_down.frag"));
    m_BloomUpShader    = Shader::FromFiles(lightingVert, Paths::Resolve(dir + "bloom_up.frag"));
     m_OutlineShader = Shader::FromFiles(
    Paths::Resolve(dir + "outline.vert"),
    Paths::Resolve(dir + "outline.frag"));
    m_ShadowDepthShader = Shader::FromFiles(
    Paths::Resolve(dir + "shadow_depth.vert"),
    Paths::Resolve(dir + "shadow_depth.frag"));
    m_ShadowDepthPointShader = Shader::FromFiles(
    Paths::Resolve(dir + "shadow_depth_point.vert"),
    Paths::Resolve(dir + "shadow_depth_point.frag"));
        m_ForwardShader = Shader::FromFiles(
        Paths::Resolve(dir + "forward.vert"),
        Paths::Resolve(dir + "forward.frag"));
            m_SSAOShader     = Shader::FromFiles(lightingVert, Paths::Resolve(dir + "ssao.frag"));
    m_SSAOBlurShader = Shader::FromFiles(lightingVert, Paths::Resolve(dir + "ssao_blur.frag"));
    m_VolumetricFogShader = Shader::FromFiles(lightingVert, Paths::Resolve(dir + "volumetric_fog.frag"));
    m_VolumetricFogBlurShader = Shader::FromFiles(lightingVert, Paths::Resolve(dir + "volumetric_fog_blur.frag"));
    m_VolumetricFogCompositeShader = Shader::FromFiles(lightingVert, Paths::Resolve(dir + "volumetric_fog_composite.frag"));
    m_ProbeSkyboxShader = Shader::FromFiles(
        Paths::Resolve(dir + "lighting.vert"),
        Paths::Resolve(dir + "probe_skybox.frag"));
    m_SSRShader = Shader::FromFiles(
        Paths::Resolve(dir + "lighting.vert"),
        Paths::Resolve(dir + "ssr.frag"));
    m_DecalShader = Shader::FromFiles(
        Paths::Resolve(dir + "lighting.vert"),
        Paths::Resolve(dir + "decal.frag"));
        try
        {
            m_WireframeShader = Shader::FromFiles(
                Paths::Resolve(dir + "wireframe.vert"),
                Paths::Resolve(dir + "wireframe.frag"));
            BINAX_LOG_INFO("Wireframe shader loaded");
        }
        catch (const std::exception &e)
        {
            m_WireframeShader.reset();
            BINAX_LOG_ERROR("Wireframe shader failed to load: {0}", e.what());
        }

        try
        {
            m_ShaftShader = Shader::FromFiles(
                Paths::Resolve(dir + "volumetric_light_shaft.vert"),
                Paths::Resolve(dir + "volumetric_light_shaft.frag"));
            m_ShaftTemporalShader = Shader::FromFiles(
                Paths::Resolve(dir + "lighting.vert"),
                Paths::Resolve(dir + "volumetric_light_shaft_temporal.frag"));
            m_ShaftCompositeShader = Shader::FromFiles(
                Paths::Resolve(dir + "lighting.vert"),
                Paths::Resolve(dir + "volumetric_light_shaft_composite.frag"));
        }
        catch (const std::exception &e)
        {
            m_ShaftShader.reset();
            m_ShaftTemporalShader.reset();
            m_ShaftCompositeShader.reset();
            BINAX_LOG_ERROR("Volumetric light shaft shaders failed to load: {0}", e.what());
        }

        try
        {
            m_HzbShader = Shader::FromFiles(
                Paths::Resolve(dir + "lighting.vert"),
                Paths::Resolve(dir + "hzb_build.frag"));
        }
        catch (const std::exception &e)
        {
            m_HzbShader.reset();
            BINAX_LOG_ERROR("HZB build shader failed to load: {0}", e.what());
        }

    const std::string cullPath = Paths::Resolve(dir + "frustum_cull.comp");
    try
    {
        m_CullShader = Shader::FromFiles(cullPath, cullPath, Shader::Stage::Compute);
        BINAX_LOG_INFO("Frustum culling: compute shader loaded");
    }
    catch (const std::exception& e)
    {
        m_CullShader.reset();
        m_FrustumCullingEnabled = false;
        BINAX_LOG_WARN("Frustum culling disabled — compute shader failed: {0}", e.what());
    }

    try
    {
        m_ParticleEmitShader = Shader::FromFiles(
            Paths::Resolve(dir + "particle_emit.comp"),
            Paths::Resolve(dir + "particle_emit.comp"), Shader::Stage::Compute);
        m_ParticleSimShader = Shader::FromFiles(
            Paths::Resolve(dir + "particle_sim.comp"),
            Paths::Resolve(dir + "particle_sim.comp"), Shader::Stage::Compute);
        m_ParticleShader = Shader::FromFiles(
            Paths::Resolve(dir + "particle.vert"),
            Paths::Resolve(dir + "particle.frag"));
        BINAX_LOG_INFO("GPU particles: emit, simulate/cull and billboard shaders loaded");
    }
    catch (const std::exception& e)
    {
        m_ParticleEmitShader.reset();
        m_ParticleSimShader.reset();
        m_ParticleShader.reset();
        BINAX_LOG_ERROR("GPU particles disabled — shader failed: {0}", e.what());
    }
}

void DeferredRenderer::EnsureDrawBuffers(uint32_t drawCount)
{
    if (m_DrawCapacity >= drawCount && m_DrawIndirectSSBO != 0)
        return;

    uint32_t cap = (m_DrawCapacity == 0) ? 256u : m_DrawCapacity;
    while (cap < drawCount) cap *= 2;
    m_DrawCapacity = cap;

    if (m_DrawIndirectSSBO == 0) glGenBuffers(1, &m_DrawIndirectSSBO);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, m_DrawIndirectSSBO);
    glBufferData(GL_DRAW_INDIRECT_BUFFER,
                 (GLsizeiptr)(cap * sizeof(DrawElementsIndirect)),
                 nullptr, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);

    
    if (m_GroupDataSSBO == 0) glGenBuffers(1, &m_GroupDataSSBO);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_GroupDataSSBO);
    glBufferData(GL_SHADER_STORAGE_BUFFER,
                 (GLsizeiptr)(cap * sizeof(DrawElementsIndirect)),
                 nullptr, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

    if (m_BonesDummySSBO == 0)
    {
        glGenBuffers(1, &m_BonesDummySSBO);
        glm::mat4 dummy(1.0f);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_BonesDummySSBO);
        glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(glm::mat4), &dummy, GL_STATIC_DRAW);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    }
}

void DeferredRenderer::EnsureLodBuffers(const FrameRenderData& frame)
{
    const uint32_t instanceCount = static_cast<uint32_t>(frame.Instances.size());
    const uint32_t chainCount = static_cast<uint32_t>(frame.LodChains.size());

    auto ensureCapacity = [](uint32_t& buffer, uint32_t& capacity,
                             uint32_t needed, GLsizeiptr bytesPerElement)
    {
        if (capacity >= needed && buffer != 0)
            return;
        uint32_t cap = capacity == 0 ? 256u : capacity;
        while (cap < needed)
            cap *= 2u;
        capacity = cap;
        if (buffer == 0)
            glGenBuffers(1, &buffer);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, buffer);
        glBufferData(GL_SHADER_STORAGE_BUFFER, cap * bytesPerElement,
                     nullptr, GL_DYNAMIC_DRAW);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    };

    ensureCapacity(m_VisibleInstanceSSBO, m_VisibleInstanceCapacity,
                   std::max(1u, instanceCount), sizeof(uint32_t));
    ensureCapacity(m_InstanceLodSSBO, m_InstanceLodCapacity,
                   std::max(1u, instanceCount), sizeof(InstanceLodGPU));
    ensureCapacity(m_LodChainSSBO, m_LodChainCapacity,
                   std::max(1u, chainCount), sizeof(LodChainGPU));

    if (instanceCount > 0)
    {
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_InstanceLodSSBO);
        if (frame.InstanceLods.size() == frame.Instances.size())
        {
            glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0,
                            static_cast<GLsizeiptr>(instanceCount * sizeof(InstanceLodGPU)),
                            frame.InstanceLods.data());
        }
        else
        {
            std::vector<InstanceLodGPU> fallback(instanceCount);
            glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0,
                            static_cast<GLsizeiptr>(instanceCount * sizeof(InstanceLodGPU)),
                            fallback.data());
        }
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    }

    glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_LodChainSSBO);
    if (chainCount > 0)
    {
        glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0,
                        static_cast<GLsizeiptr>(chainCount * sizeof(LodChainGPU)),
                        frame.LodChains.data());
    }
    else
    {
        LodChainGPU dummy{};
        glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof(LodChainGPU), &dummy);
    }
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
}

void DeferredRenderer::EnsureParticleResources(uint32_t emitterCount,
                                                uint32_t totalParticles)
{
    if (totalParticles > m_ParticleCapacity)
    {
        uint32_t cap = m_ParticleCapacity == 0 ? 4096u : m_ParticleCapacity;
        while (cap < totalParticles)
            cap *= 2u;
        m_ParticleCapacity = cap;

        if (m_ParticleSSBO == 0)
            glGenBuffers(1, &m_ParticleSSBO);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_ParticleSSBO);
        glBufferData(GL_SHADER_STORAGE_BUFFER,
                     static_cast<GLsizeiptr>(cap * sizeof(ParticleGPU)),
                     nullptr, GL_DYNAMIC_DRAW);

        if (m_ParticleVisibleSSBO == 0)
            glGenBuffers(1, &m_ParticleVisibleSSBO);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_ParticleVisibleSSBO);
        glBufferData(GL_SHADER_STORAGE_BUFFER,
                     static_cast<GLsizeiptr>(cap * sizeof(uint32_t)),
                     nullptr, GL_DYNAMIC_DRAW);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
        m_ParticleLayoutValid = false;
    }

    if (emitterCount > m_ParticleEmitterCapacity)
    {
        uint32_t cap = m_ParticleEmitterCapacity == 0 ? 16u : m_ParticleEmitterCapacity;
        while (cap < emitterCount)
            cap *= 2u;
        m_ParticleEmitterCapacity = cap;

        if (m_ParticleEmitterSSBO == 0)
            glGenBuffers(1, &m_ParticleEmitterSSBO);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_ParticleEmitterSSBO);
        glBufferData(GL_SHADER_STORAGE_BUFFER,
                     static_cast<GLsizeiptr>(cap * sizeof(ParticleEmitterGPU)),
                     nullptr, GL_DYNAMIC_DRAW);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    }

    if (m_ParticleIndirectSSBO == 0)
    {
        glGenBuffers(1, &m_ParticleIndirectSSBO);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_ParticleIndirectSSBO);
        glBufferData(GL_SHADER_STORAGE_BUFFER, 4 * sizeof(uint32_t),
                     nullptr, GL_DYNAMIC_DRAW);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    }

    if (m_ParticleVAO == 0)
        glGenVertexArrays(1, &m_ParticleVAO);
}

void DeferredRenderer::EnsureParticleDepthCopy(uint32_t width, uint32_t height)
{
    if (m_ParticleDepthCopyTex != 0 &&
        m_ParticleDepthCopyWidth == width &&
        m_ParticleDepthCopyHeight == height)
        return;

    if (m_ParticleDepthCopyTex == 0)
        glGenTextures(1, &m_ParticleDepthCopyTex);
    glBindTexture(GL_TEXTURE_2D, m_ParticleDepthCopyTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH24_STENCIL8,
                 static_cast<GLsizei>(width), static_cast<GLsizei>(height),
                 0, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    if (m_ParticleDepthCopyFBO == 0)
        glGenFramebuffers(1, &m_ParticleDepthCopyFBO);
    glBindFramebuffer(GL_FRAMEBUFFER, m_ParticleDepthCopyFBO);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                           GL_TEXTURE_2D, m_ParticleDepthCopyTex, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
    if (status != GL_FRAMEBUFFER_COMPLETE)
        BINAX_LOG_ERROR("Particle depth-copy framebuffer incomplete: {0:x}", status);

    m_ParticleDepthCopyWidth = width;
    m_ParticleDepthCopyHeight = height;
}

void DeferredRenderer::GeometryPass(FrameRenderData& frame,
                                    const glm::mat4& viewMatrix,
                                    const glm::mat4& projectionMatrix)
{
    if (frame.Draws.empty()) return;

    MaterialLibrary::Get().Flush();
    MeshLibrary::Get().Flush();
    

    const uint32_t groupCount = (uint32_t)frame.Draws.size();   
    const bool gpuCull = m_FrustumCullingEnabled && m_CullShader != nullptr &&
                         !frame.Instances.empty();
    const uint32_t maxDraws =
        gpuCull ? groupCount * static_cast<uint32_t>(kMaxLodLevels) : groupCount;

    EnsureDrawBuffers(maxDraws);
    EnsureLodBuffers(frame);

    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, m_DrawIndirectSSBO);

    if (!gpuCull)
    {
        glBufferSubData(GL_DRAW_INDIRECT_BUFFER, 0,
                        (GLsizeiptr)(groupCount * sizeof(DrawElementsIndirect)),
                        frame.Draws.data());
    }
    else
    {
        
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_GroupDataSSBO);
        glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0,
                        (GLsizeiptr)(groupCount * sizeof(DrawElementsIndirect)),
                        frame.Draws.data());
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    }

    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, InstanceBuffer::Get().GetSSBO());
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, MaterialLibrary::Get().GetMaterialSSBO());
    BindBonePalette();
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 4, m_InstanceLodSSBO);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 9, m_LodChainSSBO);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 10, m_VisibleInstanceSSBO);

    m_GBuffer->Bind();
    glViewport(0, 0, (GLsizei)m_GBuffer->GetWidth(), (GLsizei)m_GBuffer->GetHeight());

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glFrontFace(GL_CCW);

    if (gpuCull)
        PrepareCullPass(viewMatrix, projectionMatrix, groupCount,
                        static_cast<uint32_t>(frame.LodChains.size()), maxDraws);

    const glm::mat4 projectionJittered = JitteredProjection(projectionMatrix);
    m_GeometryProjection = projectionJittered;
    m_HasGeometryProjection = true;

    if (!m_HasPrevViewProj)
    {
        m_PrevViewProj    = projectionJittered * viewMatrix;
        
        
        
        
        m_PrevJitter      = m_Jitter;
        m_HasPrevViewProj = true;
    }

    m_GeometryShader->Bind();
    m_GeometryShader->SetMat4("u_View",          viewMatrix);
    m_GeometryShader->SetMat4("u_Projection",    projectionJittered);
    m_GeometryShader->SetMat4("u_PrevViewProj",  m_PrevViewProj);
    m_GeometryShader->SetInt("u_UseVisibleInstanceMap", gpuCull ? 1 : 0);

    MeshLibrary::Get().BindVAO();
    if (gpuCull)
    {
        glBindBuffer(GL_PARAMETER_BUFFER, m_DrawStateSSBO);
        glMultiDrawElementsIndirectCount(GL_TRIANGLES, GL_UNSIGNED_INT,
                                         (void*)0,
                                          0,
                                         (GLsizei)maxDraws,
                                         0);
        glBindBuffer(GL_PARAMETER_BUFFER, 0);
    }
    else
    {
        glMultiDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_INT,
                                    (void*)0,
                                    (GLsizei)groupCount,
                                    0);
    }
    glBindVertexArray(0);

    if (gpuCull)
    {
        m_FrameStats.GpuCulling       = true;
        m_FrameStats.DrawCalls        = m_LastCullStats.Draws;
        
        
        m_FrameStats.VisibleInstances = m_LastCullStats.VisibleInstances;
        m_FrameStats.Vertices         = m_LastCullStats.Vertices;
        m_FrameStats.Triangles        = m_LastCullStats.Indices / 3;

        if (m_CullFence == nullptr)
            m_CullFence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    }
    else
    {
        m_FrameStats.GpuCulling = false;
        m_FrameStats.DrawCalls += groupCount;
        for (size_t i = 0; i < frame.Draws.size(); ++i)
        {
            const auto& d = frame.Draws[i];
            m_FrameStats.Triangles += (d.Count / 3) * d.InstanceCount;
            const uint32_t verts = (i < frame.DrawVertexCounts.size())
                                       ? frame.DrawVertexCounts[i]
                                       : 0u;
            m_FrameStats.Vertices += verts * d.InstanceCount;
        }
    }

    m_GeometryShader->Unbind();

    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    m_GBuffer->Unbind();
}

void DeferredRenderer::PrepareCullPass(const glm::mat4& viewMatrix,
                                       const glm::mat4& projectionMatrix,
                                       uint32_t groupCount,
                                       uint32_t lodChainCount,
                                       uint32_t maxDraws)
{
    PollCullStats();

    
    static const GLuint kZeroState[8] = { 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u };
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_DrawStateSSBO);
    glClearBufferSubData(GL_SHADER_STORAGE_BUFFER, GL_R32UI, 0,
                         sizeof(kZeroState), GL_RED_INTEGER, GL_UNSIGNED_INT,
                         kZeroState);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);

    if (MeshLibrary::Get().GetMeshSSBO() == 0)
        MeshLibrary::Get().Flush();

    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 5, MeshLibrary::Get().GetMeshSSBO());
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 6, m_DrawIndirectSSBO);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 7, m_DrawStateSSBO);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 8, m_GroupDataSSBO);   

    const glm::mat4 viewProj  = projectionMatrix * viewMatrix;
    const Frustum   frustum   = Frustum::FromViewProjection(viewProj);

    m_CullShader->Bind();
    for (int i = 0; i < 6; ++i)
    {
        const std::string name = "u_Frustum[" + std::to_string(i) + "]";
        m_CullShader->SetVec4(name, frustum.Planes[i]);
    }
    
m_CullShader->SetUInt("u_GroupCount", groupCount);
m_CullShader->SetUInt("u_MaxDraws",   maxDraws);
m_CullShader->SetUInt("u_MeshCount",  MeshLibrary::Get().GetMeshCount());
m_CullShader->SetUInt("u_LodChainCount", lodChainCount);
m_CullShader->SetVec3("u_CameraPosition", glm::vec3(glm::inverse(viewMatrix)[3]));

    // ---- GPU occlusion culling against the previous-frame HZB ---------------
    const bool hzbActive = m_OcclusionCullingEnabled && m_HzbValid &&
                           !m_HzbMips.empty() && m_HzbMips.size() <= 16u;
    m_CullShader->SetInt("u_HzbEnabled", hzbActive ? 1 : 0);
    if (hzbActive)
    {
        const int levelCount = (int)m_HzbMips.size();
        int units[16];
        for (int i = 0; i < levelCount; ++i)
        {
            units[i] = i;
            glActiveTexture(GL_TEXTURE0 + i);
            glBindTexture(GL_TEXTURE_2D, m_HzbMips[i]->GetColorAttachment(0));
        }
        glActiveTexture(GL_TEXTURE0);
        m_CullShader->SetIntArray("u_HzbMips", units, levelCount);
        m_CullShader->SetInt("u_HzbMipCount", levelCount);
        // m_PrevViewProj is the jittered view-projection the previous depth
        // buffer was rendered with, so object bounds match that HZB exactly.
        m_CullShader->SetMat4("u_PrevViewProj", m_PrevViewProj);
        m_CullShader->SetVec2("u_HzbResolution",
                              glm::vec2((float)m_HzbWidth, (float)m_HzbHeight));
    }

    glDispatchCompute(groupCount, 1, 1);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT | GL_COMMAND_BARRIER_BIT);

    m_CullShader->Unbind();
}

void DeferredRenderer::PollCullStats()
{
    if (m_CullFence == nullptr)
        return;

    const GLenum status = glClientWaitSync(m_CullFence, GL_SYNC_FLUSH_COMMANDS_BIT, 0);

    if (status == GL_ALREADY_SIGNALED || status == GL_CONDITION_SATISFIED)
    {
        uint32_t values[4] = { 0u, 0u, 0u, 0u };   
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_DrawStateSSBO);
        glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof(values), values);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

        m_LastCullStats.Draws            = values[0];
        m_LastCullStats.Vertices         = values[1];
        m_LastCullStats.Indices          = values[2];
        m_LastCullStats.VisibleInstances = values[3];   

        glDeleteSync(m_CullFence);
        m_CullFence = nullptr;
    }
    else if (status == GL_WAIT_FAILED)
    {
        glDeleteSync(m_CullFence);
        m_CullFence = nullptr;
    }
}

void DeferredRenderer::DrawFullscreenQuad()
{
    if (!MeshLibrary::Get().IsValid(m_QuadHandle))
        return;

    const MeshGPU& q = MeshLibrary::Get().Get(m_QuadHandle);
    MeshLibrary::Get().BindVAO();

    glDrawElementsBaseVertex(
        GL_TRIANGLES,
        q.IndexCount,
        GL_UNSIGNED_INT,
        (void*)(uintptr_t)(q.BaseIndex * sizeof(uint32_t)),
        (GLint)q.BaseVertex);

    glBindVertexArray(0);
}

void DeferredRenderer::EnsureShadowMap(uint32_t size, uint32_t layers)
{
    if (m_ShadowMap.GetSize() == size && m_ShadowMap.GetLayers() == layers)
        return;
    m_ShadowMap.Create(size, layers);
    BINAX_LOG_INFO("ShadowMap: recreated {}×{}×{} layers",
                   size, size, layers);
}

void DeferredRenderer::EnsureSpotShadowMap(uint32_t size)
{
    if (m_SpotShadowMap.GetSize() == size &&
        m_SpotShadowMap.GetLayers() == (uint32_t)kMaxSpotShadows)
        return;
    m_SpotShadowMap.Create(size, (uint32_t)kMaxSpotShadows);
    BINAX_LOG_INFO("SpotShadowMap: recreated {}×{}×{} layers",
                   size, size, kMaxSpotShadows);
}

void DeferredRenderer::EnsurePointShadowMap(uint32_t size)
{
    if (m_PointShadowMap.GetSize() == size &&
        m_PointShadowMap.GetCubes() == (uint32_t)kMaxPointShadows)
        return;
    m_PointShadowMap.Create(size, (uint32_t)kMaxPointShadows);
    BINAX_LOG_INFO("PointShadowMap: recreated {}×{}×{} cubes",
                   size, size, kMaxPointShadows);
}

void DeferredRenderer::RenderSpotShadow(const GPULight& light, int slot,
                                        FrameRenderData& frame,
                                        const ShadowSettings& settings)
{
    if (slot < 0 || slot >= kMaxSpotShadows) return;

    const float range   = glm::max(light.Range, 0.1f);
    const float nearP   = 0.1f;
    const float outerCos = glm::clamp(light.OuterCutoff, -0.9999f, 0.9999f);
    const float outerAng = std::acos(outerCos);
    const float fovDeg   = glm::degrees(outerAng * 2.0f);

    glm::vec3 pos = light.Position;
    glm::vec3 dir = glm::normalize(light.Direction);
    glm::vec3 up  = (std::abs(dir.y) < 0.99f) ? glm::vec3(0,1,0) : glm::vec3(1,0,0);

    glm::mat4 view = glm::lookAt(pos, pos + dir, up);
    glm::mat4 proj = glm::perspective(glm::radians(fovDeg), 1.0f, nearP, range);
    glm::mat4 lightSpace = proj * view;

    m_SpotLightSpaceMatrix[slot] = lightSpace;

    m_SpotShadowMap.BindLayer((uint32_t)slot);
    glClear(GL_DEPTH_BUFFER_BIT);

    m_ShadowDepthShader->Bind();
    m_ShadowDepthShader->SetUInt("u_ShadowLayerMask", settings.ShadowLayerMask);
    m_ShadowDepthShader->SetMat4("u_LightViewProj", lightSpace);

    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, m_ShadowIndirectSSBO);
    glMultiDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_INT,
                                (void*)0, (GLsizei)frame.Draws.size(), 0);
    m_ShadowDepthShader->Unbind();
}

void DeferredRenderer::RenderPointShadow(const GPULight& light, int slot,
                                         FrameRenderData& frame,
                                         const ShadowSettings& settings)
{
    if (slot < 0 || slot >= kMaxPointShadows) return;

    const float range = glm::max(light.Range, 0.1f);
    const float nearP = 0.1f;

    m_PointShadowNear[slot] = nearP;
    m_PointShadowFar [slot] = range;

    const glm::vec3 pos = light.Position;
    const glm::mat4 proj = glm::perspective(glm::radians(90.0f),
                                            1.0f, nearP, range);

    static const glm::vec3 kDirs[6] = {
        { 1, 0, 0}, {-1, 0, 0},
        { 0, 1, 0}, { 0,-1, 0},
        { 0, 0, 1}, { 0, 0,-1}
    };
    static const glm::vec3 kUps[6] = {
        {0,-1, 0}, {0,-1, 0},
        {0, 0, 1}, {0, 0,-1},
        {0,-1, 0}, {0,-1, 0}
    };

    m_ShadowDepthPointShader->Bind();
    m_ShadowDepthPointShader->SetUInt("u_ShadowLayerMask", settings.ShadowLayerMask);
    m_ShadowDepthPointShader->SetVec3("u_LightPos", pos);
    m_ShadowDepthPointShader->SetFloat("u_Far", range);

    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, m_ShadowIndirectSSBO);

    for (int f = 0; f < 6; ++f)
    {
        glm::mat4 view = glm::lookAt(pos, pos + kDirs[f], kUps[f]);
        glm::mat4 lightSpace = proj * view;

        m_PointShadowMap.BindCubeFace((uint32_t)slot, (uint32_t)f);
        glClear(GL_DEPTH_BUFFER_BIT);

        m_ShadowDepthPointShader->SetMat4("u_LightViewProj", lightSpace);

        glMultiDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_INT,
                                    (void*)0, (GLsizei)frame.Draws.size(), 0);
    }

    m_ShadowDepthPointShader->Unbind();
}

void DeferredRenderer::EnsureShadowDrawBuffers(uint32_t drawCount)
{
    if (m_ShadowIndirectCapacity >= drawCount && m_ShadowIndirectSSBO != 0)
        return;
    uint32_t cap = (m_ShadowIndirectCapacity == 0) ? 256u : m_ShadowIndirectCapacity;
    while (cap < drawCount) cap *= 2;
    m_ShadowIndirectCapacity = cap;

    if (m_ShadowIndirectSSBO == 0)
        glGenBuffers(1, &m_ShadowIndirectSSBO);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, m_ShadowIndirectSSBO);
    glBufferData(GL_DRAW_INDIRECT_BUFFER,
                 (GLsizeiptr)(cap * sizeof(DrawElementsIndirect)),
                 nullptr, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
}

void DeferredRenderer::ComputeCascades(
    const glm::mat4& camView,
    float nearPlane, float farPlane,
    float fovY, float aspect,
    const glm::vec3& lightDir,
    const ShadowSettings& settings,
    int cascadeCount,
    float* splits,
    glm::mat4* outMatrices)
{
    
    for (int i = 1; i <= cascadeCount; ++i)
    {
        float p = float(i) / float(cascadeCount);
        float logSplit = nearPlane * std::pow(farPlane / nearPlane, p);
        float uniSplit = nearPlane + (farPlane - nearPlane) * p;
        splits[i - 1] = settings.CascadeSplitLambda * logSplit
                      + (1.0f - settings.CascadeSplitLambda) * uniSplit;
    }

    
    const float tanHalfFovY = std::tan(fovY * 0.5f);
    const float tanHalfFovX = tanHalfFovY * aspect;
    const float ndcX[4] = { -1.0f,  1.0f,  1.0f, -1.0f };
    const float ndcY[4] = {  1.0f,  1.0f, -1.0f, -1.0f };

    const glm::mat4 invView = glm::inverse(camView);
    const glm::vec3 lightDirN = glm::normalize(lightDir);

    for (int c = 0; c < cascadeCount; ++c)
    {
        const float zNear = (c == 0) ? nearPlane : splits[c - 1];
        const float zFar  = splits[c];

        glm::vec3 nearC[4], farC[4];
        for (int i = 0; i < 4; ++i)
        {
            const glm::vec3 nv(ndcX[i] * tanHalfFovX * zNear,
                               ndcY[i] * tanHalfFovY * zNear,
                               -zNear);
            const glm::vec3 fv(ndcX[i] * tanHalfFovX * zFar,
                               ndcY[i] * tanHalfFovY * zFar,
                               -zFar);
            nearC[i] = glm::vec3(invView * glm::vec4(nv, 1.0f));
            farC[i]  = glm::vec3(invView * glm::vec4(fv, 1.0f));
        }

        
        glm::vec3 center(0.0f);
        for (int i = 0; i < 4; ++i) center += nearC[i] + farC[i];
        center *= 0.125f;

        float radius = 0.0f;
        for (int i = 0; i < 4; ++i)
        {
            radius = std::max(radius, glm::length(nearC[i] - center));
            radius = std::max(radius, glm::length(farC[i]  - center));
        }

        
        const uint32_t res = (settings.GlobalResolution > 0)
                             ? (uint32_t)settings.GlobalResolution : 2048u;
        float texelWorld = (2.0f * radius) / float(res);
        radius = std::ceil(radius / texelWorld) * texelWorld;

        
        glm::vec3 up = glm::vec3(0.0f, 1.0f, 0.0f);
        if (std::abs(glm::dot(lightDirN, up)) > 0.99f)
            up = glm::vec3(0.0f, 0.0f, 1.0f);

        glm::mat4 lightView = glm::lookAt(center - lightDirN * radius, center, up);

        
        glm::vec4 cLS = lightView * glm::vec4(center, 1.0f);
        cLS.x = std::floor(cLS.x / texelWorld) * texelWorld;
        cLS.y = std::floor(cLS.y / texelWorld) * texelWorld;
        glm::vec3 snappedCenter = glm::vec3(glm::inverse(lightView) * cLS);

        lightView = glm::lookAt(snappedCenter - lightDirN * radius, snappedCenter, up);

        
        glm::mat4 lightProj = glm::ortho(-radius, radius,
                                         -radius, radius,
                                          0.0f, 2.0f * radius);

        outMatrices[c] = lightProj * lightView;
    }
}

void DeferredRenderer::RenderShadowPass(
    FrameRenderData& frame,
    const glm::mat4& camView,
    const glm::mat4& camProj,
    std::vector<GPULight>& lights,
    const ShadowSettings& settings)
{
    m_ShadowCaster   = {};
    m_SpotShadowCount  = 0;
    m_PointShadowCount = 0;

    for (auto& L : lights) L.ShadowSlot = -1;

    if (!settings.Enabled || frame.Draws.empty())
        return;

    
    int directionalIdx = -1;
    std::vector<int> spotIdxs, pointIdxs;

    for (size_t i = 0; i < lights.size(); ++i)
    {
        if (lights[i].ShadowMode == 0) continue;
        if (lights[i].LightType == GPULight::Directional && directionalIdx < 0)
            directionalIdx = (int)i;
        else if (lights[i].LightType == GPULight::Spot &&
                 (int)spotIdxs.size() < kMaxSpotShadows)
            spotIdxs.push_back((int)i);
        else if (lights[i].LightType == GPULight::Point &&
                 (int)pointIdxs.size() < kMaxPointShadows)
            pointIdxs.push_back((int)i);
    }

    if (directionalIdx < 0 && spotIdxs.empty() && pointIdxs.empty())
        return;
    EnsureShadowDrawBuffers((uint32_t)frame.Draws.size());
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, m_ShadowIndirectSSBO);
    glBufferSubData(GL_DRAW_INDIRECT_BUFFER, 0,
                    (GLsizeiptr)(frame.Draws.size() * sizeof(DrawElementsIndirect)),
                    frame.Draws.data());
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);

    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, InstanceBuffer::Get().GetSSBO());
    BindBonePalette();

    
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.5f, 2.0f);

    MeshLibrary::Get().BindVAO();

    
    if (directionalIdx >= 0)
    {
        const GPULight& light = lights[directionalIdx];
        const int cascadeCount = std::clamp(settings.CascadeCount, 1, 4);

        const float nearPlane = camProj[3][2] / (camProj[2][2] - 1.0f);
        const float farPlane  = camProj[3][2] / (camProj[2][2] + 1.0f);
        const float fovY      = 2.0f * std::atan(1.0f / camProj[1][1]);
        const float aspect    = camProj[1][1] / camProj[0][0];
        const float effFar    = std::min(farPlane, settings.MaxShadowDistance);

        if (effFar > nearPlane && fovY > 0.0f)
        {
            EnsureShadowMap((uint32_t)settings.GlobalResolution,
                            (uint32_t)cascadeCount);

            float splits[4] = {};
            glm::mat4 lightSpace[4]{};
            ComputeCascades(camView, nearPlane, effFar, fovY, aspect,
                            light.Direction, settings, cascadeCount,
                            splits, lightSpace);

            m_ShadowDepthShader->Bind();
            m_ShadowDepthShader->SetUInt("u_ShadowLayerMask", settings.ShadowLayerMask);
            glBindBuffer(GL_DRAW_INDIRECT_BUFFER, m_ShadowIndirectSSBO);

            for (int c = 0; c < cascadeCount; ++c)
            {
                m_ShadowMap.BindLayer((uint32_t)c);
                glClear(GL_DEPTH_BUFFER_BIT);
                m_ShadowDepthShader->SetMat4("u_LightViewProj", lightSpace[c]);
                glMultiDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_INT,
                                            (void*)0,
                                            (GLsizei)frame.Draws.size(), 0);
            }
            m_ShadowDepthShader->Unbind();

            m_ShadowCaster.LightIndex        = directionalIdx;
            m_ShadowCaster.ShadowMode        = light.ShadowMode;
            m_ShadowCaster.CascadeCount      = cascadeCount;
            m_ShadowCaster.ShadowStrength    = light.ShadowStrength;
            m_ShadowCaster.BiasMultiplier    = light.BiasMultiplier;
            m_ShadowCaster.MaxShadowDistance = settings.MaxShadowDistance;
            m_ShadowCaster.FadeOutDistance   = settings.FadeOutDistance;
            m_ShadowCaster.DepthBias         = settings.DepthBias;
            m_ShadowCaster.NormalBias        = settings.NormalBias;
            m_ShadowCaster.ShadowSoftness    = settings.ShadowSoftness;
            for (int i = 0; i < 4; ++i)
            {
                m_ShadowCaster.LightSpaceMatrices[i] = lightSpace[i];
                m_ShadowCaster.CascadeSplits[i] =
                    (i < cascadeCount) ? splits[i] : 0.0f;
            }
        }
    }

    
    if (!spotIdxs.empty())
    {
        EnsureSpotShadowMap((uint32_t)settings.GlobalResolution);

        for (size_t i = 0; i < spotIdxs.size(); ++i)
        {
            const int li = spotIdxs[i];
            lights[li].ShadowSlot = (int)i;
            RenderSpotShadow(lights[li], (int)i, frame, settings);
        }
        m_SpotShadowCount = (uint32_t)spotIdxs.size();
    }

    
    if (!pointIdxs.empty())
    {
        const uint32_t pointRes = std::max<uint32_t>(256u,
            (uint32_t)settings.GlobalResolution / 2u);
        EnsurePointShadowMap(pointRes);

        for (size_t i = 0; i < pointIdxs.size(); ++i)
        {
            const int li = pointIdxs[i];
            lights[li].ShadowSlot = (int)i;
            RenderPointShadow(lights[li], (int)i, frame, settings);
        }
        m_PointShadowCount = (uint32_t)pointIdxs.size();
    }

    
    glDisable(GL_POLYGON_OFFSET_FILL);
    glBindVertexArray(0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
}

void DeferredRenderer::LightingPass(
    const std::vector<GPULight>& lights,
    const glm::vec3& cameraPosition,
    const glm::mat4& viewMatrix,
    const glm::mat4& projectionMatrix,
    const SkyboxParams& skybox,
    uint32_t targetFBO,
    uint32_t width,
    uint32_t height,
    const FXAAParams& fxaa,
    const TAAParams& taa,
    const PostProcessSettings& post,
    float timeSeconds,
    const FrameRenderData& frameData,
    const ParticleFrameData& particles)
{
    const uint32_t targetW = width  ? width  : m_GBuffer->GetWidth();
    const uint32_t targetH = height ? height : m_GBuffer->GetHeight();

    EnsurePostTargets(targetW, targetH);

    const glm::mat4 projJittered = JitteredProjection(projectionMatrix);
    const glm::mat4 viewProj     = projJittered * viewMatrix;
    const glm::mat4 invViewProj  = glm::inverse(viewProj);

        
    if (post.Enabled && post.SSAOEnabled)
        SSAOPass(viewMatrix, projectionMatrix, post);
    else
        m_HasSSAO = false;

    if (!m_HasPrevViewProj)
    {
        m_PrevViewProj    = viewProj;
        m_HasPrevViewProj = true;
    }

    m_HDRFBO->Bind();
    glViewport(0, 0, (GLsizei)targetW, (GLsizei)targetH);
    glClear(GL_COLOR_BUFFER_BIT);

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);

    m_GBuffer->BindTextures(0);

    m_LightingShader->Bind();
    m_LightingShader->SetInt("u_PositionTexture", 0);
    m_LightingShader->SetInt("u_NormalTexture",   1);
    m_LightingShader->SetInt("u_AlbedoTexture",   2);
    m_LightingShader->SetInt("u_MaterialTexture", 3);

    if (m_HasSSAO && m_SSAOFBO)
    {
        glActiveTexture(GL_TEXTURE0 + 9);
        glBindTexture(GL_TEXTURE_2D, m_SSAOFBO->GetColorAttachment(0));
        m_LightingShader->SetInt  ("u_SSAOTexture",   9);
        m_LightingShader->SetInt  ("u_HasSSAO",       1);
        m_LightingShader->SetFloat("u_SSAOIntensity", glm::clamp(post.SSAOIntensity, 0.0f, 3.0f));
    }
    else
    {
        m_LightingShader->SetInt("u_HasSSAO", 0);
    }

    if (m_HasOutline && m_OutlineFBO)
    {
        glActiveTexture(GL_TEXTURE0 + 5);
        glBindTexture(GL_TEXTURE_2D, m_OutlineFBO->GetColorAttachment(0));
        m_LightingShader->SetInt("u_OutlineTexture", 5);
        m_LightingShader->SetInt("u_HasOutline",     1);
    }
    else
    {
        m_LightingShader->SetInt("u_HasOutline", 0);
    }
    m_LastAmbientColor = glm::max(post.AmbientColor, glm::vec3(0.0f));
    m_LastAmbientIntensity = glm::max(post.AmbientIntensity, 0.0f);
    m_LightingShader->SetVec3("u_AmbientColor", m_LastAmbientColor);
    m_LightingShader->SetFloat("u_AmbientIntensity", m_LastAmbientIntensity);

    m_LightingShader->SetVec3("u_CameraPosition", cameraPosition);
    m_LightingShader->SetMat4("u_InvViewProj", invViewProj);

    const bool hasCubemap = skybox.CubemapPtr && skybox.CubemapPtr->GetID() != 0;
    if (hasCubemap)
        skybox.CubemapPtr->Bind(4);
    m_LightingShader->SetInt("u_EnvironmentMap", 4);
    ApplySkyUniforms(*m_LightingShader, skybox, timeSeconds);

    const int count = (int)std::min<size_t>(lights.size(), (size_t)kMaxLights);
    m_LightingShader->SetInt("u_LightCount", count);

    m_LightingShader->SetInt  ("u_FogEnabled", post.FogEnabled ? 1 : 0);
    m_LightingShader->SetInt  ("u_FogMode",    post.FogMode);
    m_LightingShader->SetVec3 ("u_FogColor",   post.FogColor);
    m_LightingShader->SetFloat("u_FogDensity", post.FogDensity);
    m_LightingShader->SetFloat("u_FogStart",   post.FogStart);
    m_LightingShader->SetFloat("u_FogEnd",     post.FogEnd);

    const auto& N = GetLightUniformNames();
    for (int i = 0; i < count; ++i)
    {
        const auto& L = lights[i];
        const auto& n = N[i];
        m_LightingShader->SetVec3 (n.Position, L.Position);
        m_LightingShader->SetFloat(n.Range, L.Range);
        m_LightingShader->SetVec3 (n.Direction, L.Direction);
        m_LightingShader->SetFloat(n.Intensity, L.Intensity);
        m_LightingShader->SetVec3 (n.Color, L.Color);
        m_LightingShader->SetInt  (n.LightType, L.LightType);
        m_LightingShader->SetFloat(n.InnerCutoff, L.InnerCutoff);
        m_LightingShader->SetFloat(n.OuterCutoff, L.OuterCutoff);
        m_LightingShader->SetInt  (n.ShadowMode,      L.ShadowMode);
        m_LightingShader->SetFloat(n.ShadowStrength,  L.ShadowStrength);
        m_LightingShader->SetFloat(n.BiasMultiplier,  L.BiasMultiplier);
        m_LightingShader->SetInt  (n.ShadowSlot,      L.ShadowSlot);
    }

    
    {
        const bool shadowsActive = m_ShadowCaster.LightIndex >= 0 &&
                                   m_ShadowCaster.ShadowMode > 0;

        if (shadowsActive)
            m_ShadowMap.Bind(6);

        m_LightingShader->SetInt("u_ShadowMap",  6);
        m_LightingShader->SetInt("u_ShadowMode",
            shadowsActive ? m_ShadowCaster.ShadowMode : 0);
        m_LightingShader->SetInt("u_ShadowLightIndex",
            shadowsActive ? m_ShadowCaster.LightIndex : -1);
        m_LightingShader->SetInt("u_CascadeCount",
            shadowsActive ? m_ShadowCaster.CascadeCount : 0);
        m_LightingShader->SetMat4("u_ViewMatrix", viewMatrix);

        if (shadowsActive)
        {
            m_LightingShader->SetMat4Array("u_LightSpaceMatrices",
                m_ShadowCaster.LightSpaceMatrices, m_ShadowCaster.CascadeCount);
            m_LightingShader->SetFloatArray("u_CascadeSplits",
                m_ShadowCaster.CascadeSplits, m_ShadowCaster.CascadeCount);
            m_LightingShader->SetFloat("u_DepthBias",        m_ShadowCaster.DepthBias);
            m_LightingShader->SetFloat("u_NormalBias",       m_ShadowCaster.NormalBias);
            m_LightingShader->SetFloat("u_ShadowSoftness",   m_ShadowCaster.ShadowSoftness);
            m_LightingShader->SetFloat("u_MaxShadowDistance",m_ShadowCaster.MaxShadowDistance);
            m_LightingShader->SetFloat("u_FadeOutDistance",  m_ShadowCaster.FadeOutDistance);
            m_LightingShader->SetFloat("u_ShadowStrength",   m_ShadowCaster.ShadowStrength);
            m_LightingShader->SetFloat("u_BiasMultiplier",   m_ShadowCaster.BiasMultiplier);
        }
    }

    
    if (m_SpotShadowCount > 0)
    {
        m_SpotShadowMap.Bind(7);
        m_LightingShader->SetInt("u_SpotShadowMap", 7);
        m_LightingShader->SetMat4Array("u_SpotLightSpaceMatrix",
                                       m_SpotLightSpaceMatrix,
                                       (int)m_SpotShadowCount);
    }
    else
    {
        m_LightingShader->SetInt("u_SpotShadowMap", 7);
    }

    
    if (m_PointShadowCount > 0)
    {
        m_PointShadowMap.Bind(8);
        m_LightingShader->SetInt("u_PointShadowMap", 8);
        m_LightingShader->SetFloatArray("u_PointShadowNear",
                                        m_PointShadowNear,
                                        (int)m_PointShadowCount);
        m_LightingShader->SetFloatArray("u_PointShadowFar",
                                        m_PointShadowFar,
                                        (int)m_PointShadowCount);
    }
    else
    {
        m_LightingShader->SetInt("u_PointShadowMap", 8);
    }

    
    {
        auto& lib = ReflectionProbeLibrary::Get();
        if (lib.GetCount() > 0)
        {
            lib.BindTextureArray(10);
            m_LightingShader->SetInt("u_ProbeCubeArray", 10);
            m_LightingShader->SetInt("u_ProbeCount", (int)lib.GetCount());

            int pIdx = 0;
            for (const auto& p : frameData.ReflectionProbes)
            {
                if (pIdx >= 4) break;
                std::string pn = "u_ProbePos["         + std::to_string(pIdx) + "]";
                std::string en = "u_ProbeExtents["     + std::to_string(pIdx) + "]";
                std::string bn = "u_ProbeBoxProjection[" + std::to_string(pIdx) + "]";
                m_LightingShader->SetVec3(pn, p.Position);
                m_LightingShader->SetVec3(en, p.Extents);
                m_LightingShader->SetInt (bn, p.BoxProjection ? 1 : 0);
                ++pIdx;
            }
        }
        else
        {
            m_LightingShader->SetInt("u_ProbeCount", 0);
        }
    }

    
    // Screen-space contact shadows (directional lights only).
    m_LightingShader->SetInt  ("u_ContactShadowEnabled",
        (post.Enabled && post.ContactShadowsEnabled) ? 1 : 0);
    m_LightingShader->SetFloat("u_ContactShadowDistance",
        post.ContactShadowsDistance);
    m_LightingShader->SetFloat("u_ContactShadowThickness",
        post.ContactShadowsThickness);
    m_LightingShader->SetInt  ("u_ContactShadowSteps",
        post.ContactShadowsSteps);
    m_LightingShader->SetFloat("u_ContactShadowStrength",
        post.ContactShadowsStrength);
    m_LightingShader->SetMat4 ("u_ViewProj", viewProj);


    DrawFullscreenQuad();

    if (hasCubemap)
        skybox.CubemapPtr->Unbind(4);

    m_LightingShader->Unbind();
    m_HDRFBO->Unbind();

    if (post.Enabled && post.SSREnabled && m_SSRShader)
        SSRPass(cameraPosition, viewMatrix, projJittered, viewProj,
                targetW, targetH, post);

    
    ForwardTransparentPass(frameData, cameraPosition,
                           viewMatrix, projectionMatrix,
                           lights, skybox, timeSeconds);
    RenderParticles(particles, cameraPosition, viewMatrix, projectionMatrix,
                    timeSeconds);

    
    if (post.Enabled && post.VolumetricFogEnabled)
        VolumetricFogPass(viewMatrix, projectionMatrix, cameraPosition,
                          lights, post, timeSeconds);

    // Cone-mesh spot light shafts were rendered before LightingPass; blend them
    // into HDR before TAA/tonemapping so they participate in post-processing.
    if (m_ShaftsReady)
        CompositeVolumetricLightShafts(viewMatrix);

    const bool useTAA  = taa.Enabled && m_TAAEnabled &&
                         m_TAAShader != nullptr && m_TonemapShader != nullptr;
    const bool useFXAA = !useTAA && fxaa.Enabled && m_FXAAShader != nullptr;

    uint32_t source = m_HDRFBO->GetColorAttachment(0);
    uint32_t sourceFBO = m_HDRFBO->GetFramebufferID();

    const float projC = projectionMatrix[2][2];
    const float projD = projectionMatrix[3][2];
    const float nearPlane = (projC != 1.0f) ? projD / (projC - 1.0f) : 0.1f;
    const float farPlane  = (projC != -1.0f) ? projD / (projC + 1.0f) : 100.0f;

    if (useTAA)
    {
        ApplyTAA(targetW, targetH, cameraPosition, viewProj, invViewProj,
                 taa, source);
        sourceFBO = m_TAAHistory[m_TAAHistoryIndex]->GetFramebufferID();
    }

    if (post.Enabled && post.MotionBlurEnabled &&
        m_MotionBlurShader && m_PostFBO)
    {
        source = ApplyMotionBlur(source, targetW, targetH, post,
                                 nearPlane, farPlane);
        sourceFBO = m_PostFBO->GetFramebufferID();
    }

    // Optical flares are camera artifacts: add them after temporal/motion
    // resolve but before bloom and tonemapping so they stay HDR and sharp.
    if (m_LensFlareShader)
        RenderLensFlares(sourceFBO, targetW, targetH, lights, cameraPosition,
                         viewMatrix, projectionMatrix);

    uint32_t bloomTexture = 0;
    if (post.Enabled && post.BloomEnabled &&
        m_BloomDownShader && m_BloomUpShader && m_BloomMips[0])
    {
        BuildBloom(source, targetW, targetH, post);
        bloomTexture = m_BloomMips[0]->GetColorAttachment(0);
    }

    if (useFXAA && m_LDRFBO)
    {
        ApplyTonemap(source, m_LDRFBO->GetFramebufferID(), targetW, targetH,
                     post, bloomTexture, timeSeconds);
        ApplyFXAA(m_LDRFBO->GetColorAttachment(0), targetFBO,
                  targetW, targetH, fxaa);
    }
    else
    {
        ApplyTonemap(source, targetFBO, targetW, targetH,
                     post, bloomTexture, timeSeconds);
    }

    m_FrameStats.TaaActive     = useTAA;
    m_FrameStats.TaaFrameIndex = m_TaaFrameIndex;
    m_FrameStats.PostFXActive  = post.Enabled;

    m_PrevViewProj = viewProj;
    m_PrevJitter   = m_Jitter;

    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
}

void DeferredRenderer::ApplyTAA(uint32_t width, uint32_t height,
                                const glm::vec3& cameraPosition,
                                const glm::mat4& viewProj,
                                const glm::mat4& invViewProj,
                                const TAAParams& params,
                                uint32_t& outSourceTexture)
{
    const int readIndex  = m_TAAHistoryIndex;
    const int writeIndex = 1 - readIndex;

    m_TAAHistory[writeIndex]->Bind();
    glViewport(0, 0, (GLsizei)width, (GLsizei)height);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_BLEND);
    glClear(GL_COLOR_BUFFER_BIT);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_HDRFBO->GetColorAttachment(0));
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, m_GBuffer->GetTexture(GBuffer::VELOCITY));
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, m_GBuffer->GetDepthAttachment());
    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D, m_TAAHistory[readIndex]->GetColorAttachment(0));

    m_TAAShader->Bind();
    m_TAAShader->SetInt  ("u_CurrentTexture",  0);
    m_TAAShader->SetInt  ("u_VelocityTexture", 1);
    m_TAAShader->SetInt  ("u_DepthTexture",    2);
    m_TAAShader->SetInt  ("u_HistoryTexture",  3);
    m_TAAShader->SetVec2 ("u_TexelSize",
                          glm::vec2(1.0f / (float)width, 1.0f / (float)height));
    m_TAAShader->SetVec2 ("u_Resolution",
                          glm::vec2((float)width, (float)height));
    m_TAAShader->SetFloat("u_HistoryWeight",
                          glm::clamp(params.HistoryWeight, 0.0f, 0.98f));
    m_TAAShader->SetInt  ("u_HistoryValid", m_TAAHistoryValid ? 1 : 0);
        
    
    
    
    m_TAAShader->SetFloat("u_ClampGamma", 1.5f);
    m_TAAShader->SetMat4 ("u_ViewProj",     viewProj);
    m_TAAShader->SetMat4 ("u_PrevViewProj", m_PrevViewProj);
    m_TAAShader->SetMat4 ("u_InvViewProj",  invViewProj);
    m_TAAShader->SetVec3 ("u_CameraPosition", cameraPosition);

    DrawFullscreenQuad();
    m_TAAShader->Unbind();

    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);

    m_TAAHistoryIndex = writeIndex;
    m_TAAHistoryValid = true;

    outSourceTexture = m_TAAHistory[writeIndex]->GetColorAttachment(0);
}

uint32_t DeferredRenderer::ApplyMotionBlur(uint32_t sourceTexture,
                                           uint32_t width, uint32_t height,
                                           const PostProcessSettings& params,
                                           float nearPlane, float farPlane)
{
    m_PostFBO->Bind();
    glViewport(0, 0, (GLsizei)width, (GLsizei)height);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_BLEND);
    glClear(GL_COLOR_BUFFER_BIT);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, sourceTexture);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, m_GBuffer->GetTexture(GBuffer::VELOCITY));
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, m_GBuffer->GetDepthAttachment());

    m_MotionBlurShader->Bind();
    m_MotionBlurShader->SetInt  ("u_HDRTexture",      0);
    m_MotionBlurShader->SetInt  ("u_VelocityTexture", 1);
    m_MotionBlurShader->SetInt  ("u_DepthTexture",    2);
    m_MotionBlurShader->SetVec2 ("u_JitterDelta",
                                 (m_PrevJitter - m_Jitter) * 0.5f);
    m_MotionBlurShader->SetFloat("u_Strength",
                                 glm::clamp(params.MotionBlurStrength, 0.0f, 2.0f));
    m_MotionBlurShader->SetInt  ("u_Samples",
                                 std::clamp(params.MotionBlurSamples, 2, 16));
    m_MotionBlurShader->SetFloat("u_NearPlane", nearPlane);
    m_MotionBlurShader->SetFloat("u_FarPlane",  farPlane);

    DrawFullscreenQuad();
    m_MotionBlurShader->Unbind();

    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);

    return m_PostFBO->GetColorAttachment(0);
}

void DeferredRenderer::RenderLensFlares(uint32_t targetFBO,
                                        uint32_t width, uint32_t height,
                                        const std::vector<GPULight>& lights,
                                        const glm::vec3& cameraPosition,
                                        const glm::mat4& viewMatrix,
                                        const glm::mat4& projectionMatrix)
{
    if (width == 0 || height == 0 || lights.empty())
        return;

    std::array<glm::vec4, kMaxLensFlares> posSize{};
    std::array<glm::vec4, kMaxLensFlares> color{};
    std::array<glm::vec4, kMaxLensFlares> params{};
    int flareCount = 0;
    const glm::mat4 viewProj = projectionMatrix * viewMatrix;

    for (const GPULight& light : lights)
    {
        if (flareCount >= kMaxLensFlares)
            break;
        if (!light.FlareEnabled || light.FlareIntensity <= 0.0001f)
            continue;

        const bool directional = light.LightType == GPULight::Directional;
        glm::vec4 clip;
        if (directional)
        {
            const float dirLength = glm::length(light.Direction);
            if (dirLength < 1e-5f)
                continue;
            const glm::vec3 toSun = -light.Direction / dirLength;
            clip = viewProj * glm::vec4(cameraPosition + toSun * 10000.0f, 1.0f);
        }
        else
        {
            clip = viewProj * glm::vec4(light.Position, 1.0f);
        }
        if (clip.w <= 1e-4f)
            continue;

        const glm::vec3 ndc = glm::vec3(clip) / clip.w;
        if (ndc.x < -1.0f || ndc.x > 1.0f || ndc.y < -1.0f || ndc.y > 1.0f)
            continue;
        if (!directional && (ndc.z < -1.0f || ndc.z > 1.0f))
            continue;

        const glm::vec3 tint =
            glm::max(light.FlareTint, glm::vec3(0.0f)) *
            glm::max(light.Color, glm::vec3(0.0f)) * light.FlareIntensity;
        if (tint.x + tint.y + tint.z <= 1e-5f)
            continue;

        // Directional lights are infinitely far away: use depth 1.0 so only
        // sky pixels (or geometry that does not cover the sun) stay visible.
        const float lightDepth = directional ? 1.0f : ndc.z * 0.5f + 0.5f;
        posSize[flareCount] = glm::vec4(ndc.x * 0.5f + 0.5f,
                                         ndc.y * 0.5f + 0.5f,
                                         lightDepth,
                                         glm::clamp(light.FlareSize, 0.1f, 8.0f));
        color[flareCount] = glm::vec4(tint, glm::clamp(light.FlareOcclusion, 0.0f, 1.0f));
        params[flareCount] = glm::vec4(light.FlareGhostIntensity,
                                        light.FlareHaloIntensity,
                                        static_cast<float>(light.FlareGhostCount),
                                        directional ? 1.0f : 0.0f);
        ++flareCount;
    }

    if (flareCount == 0)
        return;

    glBindFramebuffer(GL_FRAMEBUFFER, targetFBO);
    glViewport(0, 0, static_cast<GLsizei>(width), static_cast<GLsizei>(height));
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_ONE, GL_ONE);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_GBuffer->GetDepthAttachment());

    m_LensFlareShader->Bind();
    m_LensFlareShader->SetInt("u_SceneDepth", 0);
    m_LensFlareShader->SetVec2("u_Resolution",
                               glm::vec2(static_cast<float>(width),
                                         static_cast<float>(height)));
    m_LensFlareShader->SetFloat("u_Aspect",
                                static_cast<float>(width) / static_cast<float>(height));
    m_LensFlareShader->SetInt("u_FlareCount", flareCount);
    m_LensFlareShader->SetVec4Array("u_FlarePosSize", posSize.data(), kMaxLensFlares);
    m_LensFlareShader->SetVec4Array("u_FlareColor", color.data(), kMaxLensFlares);
    m_LensFlareShader->SetVec4Array("u_FlareParams", params.data(), kMaxLensFlares);
    DrawFullscreenQuad();
    m_LensFlareShader->Unbind();

    glDisable(GL_BLEND);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
}

void DeferredRenderer::BuildBloom(uint32_t sourceTexture,
                                  uint32_t width, uint32_t height,
                                  const PostProcessSettings& params)
{
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_BLEND);

    const uint32_t mip0W = std::max(1u, width  >> 1);
    const uint32_t mip0H = std::max(1u, height >> 1);

    m_BloomMips[0]->Bind();
    glViewport(0, 0, (GLsizei)mip0W, (GLsizei)mip0H);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, sourceTexture);

    m_BloomDownShader->Bind();
    m_BloomDownShader->SetInt  ("u_Source",    0);
    m_BloomDownShader->SetVec2 ("u_TexelSize",
                                glm::vec2(1.0f / (float)width, 1.0f / (float)height));
    m_BloomDownShader->SetInt  ("u_FirstPass", 1);
    m_BloomDownShader->SetFloat("u_Threshold", glm::max(params.BloomThreshold, 0.0f));
    DrawFullscreenQuad();
    m_BloomDownShader->Unbind();

    for (uint32_t i = 1; i < kBloomMipCount; ++i)
    {
        const uint32_t srcW = std::max(1u, width  >> i);
        const uint32_t srcH = std::max(1u, height >> i);

        m_BloomMips[i]->Bind();
        glViewport(0, 0, (GLsizei)std::max(1u, width >> (i + 1)),
                         (GLsizei)std::max(1u, height >> (i + 1)));
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, m_BloomMips[i - 1]->GetColorAttachment(0));

        m_BloomDownShader->Bind();
        m_BloomDownShader->SetInt  ("u_Source",    0);
        m_BloomDownShader->SetVec2 ("u_TexelSize",
                                    glm::vec2(1.0f / (float)srcW, 1.0f / (float)srcH));
        m_BloomDownShader->SetInt  ("u_FirstPass", 0);
        m_BloomDownShader->SetFloat("u_Threshold", 0.0f);
        DrawFullscreenQuad();
        m_BloomDownShader->Unbind();
    }

    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);

    for (uint32_t i = kBloomMipCount - 1; i > 0; --i)
    {
        const uint32_t dstW = std::max(1u, width  >> i);
        const uint32_t dstH = std::max(1u, height >> i);
        const uint32_t srcW = std::max(1u, width  >> (i + 1));
        const uint32_t srcH = std::max(1u, height >> (i + 1));

        m_BloomMips[i - 1]->Bind();
        glViewport(0, 0, (GLsizei)dstW, (GLsizei)dstH);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, m_BloomMips[i]->GetColorAttachment(0));

        m_BloomUpShader->Bind();
        m_BloomUpShader->SetInt ("u_Source", 0);
        m_BloomUpShader->SetVec2("u_TexelSize",
                                 glm::vec2(1.0f / (float)srcW, 1.0f / (float)srcH));
        DrawFullscreenQuad();
        m_BloomUpShader->Unbind();
    }

    glDisable(GL_BLEND);
    glBindTexture(GL_TEXTURE_2D, 0);
}

void DeferredRenderer::ApplyTonemap(uint32_t sourceTexture, uint32_t targetFBO,
                                    uint32_t width, uint32_t height,
                                    const PostProcessSettings& params,
                                    uint32_t bloomTexture,
                                    float timeSeconds)
{
    glBindFramebuffer(GL_FRAMEBUFFER, targetFBO);
    glViewport(0, 0, (GLsizei)width, (GLsizei)height);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_BLEND);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, sourceTexture);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, bloomTexture);

    m_TonemapShader->Bind();
    m_TonemapShader->SetInt  ("u_HDRTexture",   0);
    m_TonemapShader->SetInt  ("u_BloomTexture", 1);
    m_TonemapShader->SetFloat("u_Exposure", glm::max(params.Exposure, 0.01f));

    m_TonemapShader->SetInt  ("u_TonemapMode", params.TonemapMode);
    m_TonemapShader->SetFloat("u_Contrast",    params.Contrast);
    m_TonemapShader->SetFloat("u_Saturation",  params.Saturation);
    m_TonemapShader->SetFloat("u_Temperature", params.Temperature);
    m_TonemapShader->SetFloat("u_Tint",        params.Tint);
    m_TonemapShader->SetVec3 ("u_Lift",  params.Lift);
    m_TonemapShader->SetVec3 ("u_Gamma", params.Gamma);
    m_TonemapShader->SetVec3 ("u_Gain",  params.Gain);
    m_TonemapShader->SetVec2 ("u_Resolution",
                              glm::vec2((float)width, (float)height));
    m_TonemapShader->SetFloat("u_Time", timeSeconds);

    m_TonemapShader->SetInt  ("u_BloomEnabled",
                              (params.Enabled && params.BloomEnabled && bloomTexture != 0) ? 1 : 0);
    m_TonemapShader->SetFloat("u_BloomIntensity",
                              glm::max(params.BloomIntensity, 0.0f));

    m_TonemapShader->SetInt  ("u_LensEnabled",
                              (params.Enabled && params.LensDistortionEnabled) ? 1 : 0);
    m_TonemapShader->SetFloat("u_LensDistortion", params.LensDistortion);

    m_TonemapShader->SetInt  ("u_CAEnabled",
                              (params.Enabled && params.ChromaticAberrationEnabled) ? 1 : 0);
    m_TonemapShader->SetFloat("u_CAStrength",
                              glm::clamp(params.ChromaticAberration, 0.0f, 1.0f));

    m_TonemapShader->SetInt  ("u_VignetteEnabled",
                              (params.Enabled && params.VignetteEnabled) ? 1 : 0);
    m_TonemapShader->SetFloat("u_VignetteIntensity",
                              glm::clamp(params.VignetteIntensity, 0.0f, 1.0f));
    m_TonemapShader->SetFloat("u_VignetteSmoothness",
                              glm::clamp(params.VignetteSmoothness, 0.0f, 1.0f));

    m_TonemapShader->SetInt  ("u_GrainEnabled",
                              (params.Enabled && params.FilmGrainEnabled) ? 1 : 0);
    m_TonemapShader->SetFloat("u_GrainIntensity",
                              glm::max(params.FilmGrainIntensity, 0.0f));

    DrawFullscreenQuad();
    m_TonemapShader->Unbind();

    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);
}

void DeferredRenderer::BakeReflectionProbe(
    uint32_t probeIdx,
    const glm::vec3& probePos,
    const glm::vec3& probeExtents,
    const FrameRenderData& frame,
    const std::vector<GPULight>& lights,
    const SkyboxParams& skybox,
    bool reflectSkybox)
{
    auto& lib = ReflectionProbeLibrary::Get();
    if (probeIdx == 0 || probeIdx > lib.GetCount())
    {
        BINAX_LOG_WARN("BakeReflectionProbe: invalid slot {} (max {})",
                       probeIdx, lib.GetCount());
        return;
    }
    if (!m_ForwardShader || !m_ProbeSkyboxShader)
    {
        BINAX_LOG_ERROR("BakeReflectionProbe: shader missing");
        return;
    }

    BINAX_LOG_INFO("BakeReflectionProbe: slot {} at ({:.2f}, {:.2f}, {:.2f}) "
                   "extents ({:.2f}, {:.2f}, {:.2f}), {} instances, skybox={}",
                   probeIdx,
                   probePos.x, probePos.y, probePos.z,
                   probeExtents.x, probeExtents.y, probeExtents.z,
                   frame.Instances.size(), reflectSkybox);

    
    MaterialLibrary::Get().Flush();

    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, InstanceBuffer::Get().GetSSBO());
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, MaterialLibrary::Get().GetMaterialSSBO());
    BindBonePalette();

    
    GLfloat prevClear[4]; glGetFloatv(GL_COLOR_CLEAR_VALUE, prevClear);

    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);

    
    
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);

    static const glm::vec3 kDirs[6] = {
        { 1, 0, 0}, {-1, 0, 0},
        { 0, 1, 0}, { 0,-1, 0},
        { 0, 0, 1}, { 0, 0,-1}
    };
    static const glm::vec3 kUps[6] = {
        {0,-1, 0}, {0,-1, 0},
        {0, 0, 1}, {0, 0,-1},
        {0,-1, 0}, {0,-1, 0}
    };

    const float farPlane = glm::length(probeExtents) * 4.0f + 100.0f;
    const glm::mat4 proj = glm::perspective(glm::radians(90.0f), 1.0f, 0.1f, farPlane);

    const int lightCount = (int)std::min<size_t>(lights.size(), (size_t)kMaxLights);
    const auto& N = GetLightUniformNames();

    for (int f = 0; f < 6; ++f)
    {
        if (!lib.BindCubeFace(probeIdx, (uint32_t)f))
        {
            BINAX_LOG_WARN("BakeReflectionProbe: bind face {} failed", f);
            break;
        }

        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        const glm::mat4 view = glm::lookAt(probePos, probePos + kDirs[f], kUps[f]);

        
        const bool hasCubemap = skybox.CubemapPtr &&
                                skybox.CubemapPtr->GetID() != 0;
        if (reflectSkybox && (skybox.Procedural || hasCubemap))
        {
            glDisable(GL_DEPTH_TEST);
            glDepthMask(GL_FALSE);

            if (hasCubemap)
                skybox.CubemapPtr->Bind(0);
            m_ProbeSkyboxShader->Bind();
            m_ProbeSkyboxShader->SetInt  ("u_EnvironmentMap", 0);
            m_ProbeSkyboxShader->SetMat4 ("u_InvViewProj", glm::inverse(proj * view));
            m_ProbeSkyboxShader->SetVec3 ("u_ProbePos", probePos);
            ApplySkyUniforms(*m_ProbeSkyboxShader, skybox, 0.0f);
            DrawFullscreenQuad();
            m_ProbeSkyboxShader->Unbind();
            if (hasCubemap)
                skybox.CubemapPtr->Unbind(0);

            glEnable(GL_DEPTH_TEST);
            glDepthMask(GL_TRUE);
        }

        
        m_ForwardShader->Bind();
        m_ForwardShader->SetMat4("u_View",          view);
        m_ForwardShader->SetMat4("u_Projection",    proj);
        m_ForwardShader->SetVec3("u_CameraPosition", probePos);

        if (hasCubemap)
            skybox.CubemapPtr->Bind(4);
        m_ForwardShader->SetInt("u_EnvironmentMap", 4);
        ApplySkyUniforms(*m_ForwardShader, skybox, 0.0f);
        m_ForwardShader->SetVec3("u_AmbientColor", m_LastAmbientColor);
        m_ForwardShader->SetFloat("u_AmbientIntensity", m_LastAmbientIntensity);

        m_ForwardShader->SetInt("u_LightCount", lightCount);
        for (int i = 0; i < lightCount; ++i)
        {
            const auto& L = lights[i];
            const auto& n = N[i];
            m_ForwardShader->SetVec3 (n.Position, L.Position);
            m_ForwardShader->SetFloat(n.Range, L.Range);
            m_ForwardShader->SetVec3 (n.Direction, L.Direction);
            m_ForwardShader->SetFloat(n.Intensity, L.Intensity);
            m_ForwardShader->SetVec3 (n.Color, L.Color);
            m_ForwardShader->SetInt  (n.LightType, L.LightType);
            m_ForwardShader->SetFloat(n.InnerCutoff, L.InnerCutoff);
            m_ForwardShader->SetFloat(n.OuterCutoff, L.OuterCutoff);
            m_ForwardShader->SetInt  (n.ShadowMode,      L.ShadowMode);
            m_ForwardShader->SetFloat(n.ShadowStrength,  L.ShadowStrength);
            m_ForwardShader->SetFloat(n.BiasMultiplier,  L.BiasMultiplier);
            m_ForwardShader->SetInt  (n.ShadowSlot,      L.ShadowSlot);
        }

        MeshLibrary::Get().BindVAO();
        for (size_t i = 0; i < frame.Instances.size(); ++i)
        {
            const InstanceGPU& inst = frame.Instances[i];
            if (!MeshLibrary::Get().IsValid(inst.MeshId)) continue;
            const MeshGPU& mesh = MeshLibrary::Get().Get(inst.MeshId);
            if (mesh.IndexCount == 0) continue;

            m_ForwardShader->SetUInt("u_InstanceIndex", (uint32_t)i);
            const void* indexOffset =
                (const void*)(uintptr_t)(mesh.BaseIndex * sizeof(uint32_t));
            glDrawElementsBaseVertex(GL_TRIANGLES,
                                     (GLsizei)mesh.IndexCount,
                                     GL_UNSIGNED_INT,
                                     indexOffset,
                                     (GLint)mesh.BaseVertex);
        }
        glBindVertexArray(0);

        if (hasCubemap)
            skybox.CubemapPtr->Unbind(4);

        m_ForwardShader->Unbind();
    }

    lib.Unbind();
    lib.GenerateMipmaps();
    BINAX_LOG_INFO("BakeReflectionProbe: slot {} baked OK", probeIdx);

    glClearColor(prevClear[0], prevClear[1], prevClear[2], prevClear[3]);
}

void DeferredRenderer::EnsureVolumetricFogTargets(uint32_t width, uint32_t height)
{
    if (width == 0 || height == 0) return;
    const uint32_t halfW = std::max(1u, width / 2u);
    const uint32_t halfH = std::max(1u, height / 2u);

    for (int i = 0; i < 2; ++i)
    {
        if (!m_VolumetricFogFBO[i])
        {
            m_VolumetricFogFBO[i] = std::make_unique<Framebuffer>(halfW, halfH);
            m_VolumetricFogFBO[i]->Bind();
            m_VolumetricFogFBO[i]->AttachColorTexture(GL_RGBA16F, GL_RGBA, GL_FLOAT, 0);
            m_VolumetricFogFBO[i]->CheckStatus();
            m_VolumetricFogFBO[i]->Unbind();

            glBindTexture(GL_TEXTURE_2D, m_VolumetricFogFBO[i]->GetColorAttachment(0));
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glBindTexture(GL_TEXTURE_2D, 0);
        }
        else m_VolumetricFogFBO[i]->Resize(halfW, halfH);
    }
}

void DeferredRenderer::VolumetricFogPass(
    const glm::mat4& viewMatrix,
    const glm::mat4& projectionMatrix,
    const glm::vec3& cameraPosition,
    const std::vector<GPULight>& lights,
    const PostProcessSettings& post,
    float timeSeconds)
{
    if (!post.VolumetricFogEnabled) return;
    if (!m_VolumetricFogShader || !m_VolumetricFogBlurShader ||
        !m_VolumetricFogCompositeShader) return;

    
    int sunIdx = -1;
    for (size_t i = 0; i < lights.size(); ++i)
    {
        if (lights[i].LightType == GPULight::Directional &&
            lights[i].ShadowMode != 0)
        {
            sunIdx = (int)i;
            break;
        }
    }
    if (sunIdx < 0)
    {
        for (size_t i = 0; i < lights.size(); ++i)
        {
            if (lights[i].LightType == GPULight::Directional)
            {
                sunIdx = (int)i;
                break;
            }
        }
    }
    if (sunIdx < 0) return;

    const GPULight& sun = lights[sunIdx];

    const uint32_t fullW = m_GBuffer->GetWidth();
    const uint32_t fullH = m_GBuffer->GetHeight();
    if (fullW == 0 || fullH == 0) return;

    EnsureVolumetricFogTargets(fullW, fullH);

    const uint32_t halfW = std::max(1u, fullW / 2u);
    const uint32_t halfH = std::max(1u, fullH / 2u);

    
    const glm::mat4 invViewProj = glm::inverse(projectionMatrix * viewMatrix);

    
    m_VolumetricFogFBO[0]->Bind();
    glViewport(0, 0, (GLsizei)halfW, (GLsizei)halfH);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_BLEND);

    GLfloat prevClear[4]; glGetFloatv(GL_COLOR_CLEAR_VALUE, prevClear);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_GBuffer->GetDepthAttachment());

    
    if (m_ShadowCaster.LightIndex >= 0 && m_ShadowCaster.ShadowMode > 0)
        m_ShadowMap.Bind(1);

    m_VolumetricFogShader->Bind();
    m_VolumetricFogShader->SetInt  ("u_DepthTexture", 0);
    m_VolumetricFogShader->SetInt  ("u_ShadowMap",    1);
    m_VolumetricFogShader->SetMat4 ("u_InvViewProj",  invViewProj);
    m_VolumetricFogShader->SetMat4 ("u_ViewMatrix",   viewMatrix);
    m_VolumetricFogShader->SetVec3 ("u_CameraPosition", cameraPosition);

    
    const bool shadowsActive = m_ShadowCaster.LightIndex >= 0 &&
                               m_ShadowCaster.ShadowMode > 0;
    m_VolumetricFogShader->SetInt  ("u_ShadowMode",
        shadowsActive ? m_ShadowCaster.ShadowMode : 0);
    m_VolumetricFogShader->SetInt  ("u_CascadeCount",
        shadowsActive ? m_ShadowCaster.CascadeCount : 0);
    if (shadowsActive)
    {
        m_VolumetricFogShader->SetMat4Array("u_LightSpaceMatrices",
            m_ShadowCaster.LightSpaceMatrices, m_ShadowCaster.CascadeCount);
        m_VolumetricFogShader->SetFloatArray("u_CascadeSplits",
            m_ShadowCaster.CascadeSplits, m_ShadowCaster.CascadeCount);
        m_VolumetricFogShader->SetFloat("u_MaxShadowDistance",
            m_ShadowCaster.MaxShadowDistance);
    }

    
    m_VolumetricFogShader->SetVec3 ("u_SunDirection",  glm::normalize(sun.Direction));
    m_VolumetricFogShader->SetVec3 ("u_SunColor",      sun.Color);
    m_VolumetricFogShader->SetFloat("u_SunIntensity",  sun.Intensity);

    
    m_VolumetricFogShader->SetVec3 ("u_FogColor",     post.VolumetricFogColor);
    m_VolumetricFogShader->SetFloat("u_FogIntensity", post.VolumetricFogIntensity);
    m_VolumetricFogShader->SetFloat("u_FogDensity",   post.VolumetricFogDensity);
    m_VolumetricFogShader->SetFloat("u_FogMinHeight", post.VolumetricFogMinHeight);
    m_VolumetricFogShader->SetFloat("u_FogMaxHeight", post.VolumetricFogMaxHeight);
    m_VolumetricFogShader->SetFloat("u_FogDistance",  post.VolumetricFogDistance);
    m_VolumetricFogShader->SetInt  ("u_FogSteps",     std::clamp(post.VolumetricFogSteps, 8, 128));
    m_VolumetricFogShader->SetFloat("u_Scattering",   glm::clamp(post.VolumetricFogScattering, 0.0f, 0.95f));
    m_VolumetricFogShader->SetInt  ("u_NoiseEnabled",   post.VolumetricFogNoiseEnabled ? 1 : 0);
    m_VolumetricFogShader->SetFloat("u_NoiseSpeed",     post.VolumetricFogNoiseSpeed);
    m_VolumetricFogShader->SetFloat("u_NoiseScale",     glm::max(post.VolumetricFogNoiseScale, 0.001f));
    m_VolumetricFogShader->SetFloat("u_NoiseIntensity", glm::clamp(post.VolumetricFogNoiseIntensity, 0.0f, 1.0f));
    m_VolumetricFogShader->SetFloat("u_Time",           timeSeconds);

    DrawFullscreenQuad();
    m_VolumetricFogShader->Unbind();

    
    const glm::vec2 halfTexel(1.0f / (float)halfW, 1.0f / (float)halfH);
    const int iterations = std::clamp(post.VolumetricFogBlurIterations, 0, 8);

    m_VolumetricFogBlurShader->Bind();
    m_VolumetricFogBlurShader->SetVec2("u_TexelSize", halfTexel);

    for (int iter = 0; iter < iterations; ++iter)
    {
        
        m_VolumetricFogFBO[1]->Bind();
        glViewport(0, 0, (GLsizei)halfW, (GLsizei)halfH);
        glClear(GL_COLOR_BUFFER_BIT);

        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, m_VolumetricFogFBO[0]->GetColorAttachment(0));
        m_VolumetricFogBlurShader->SetInt ("u_Texture",  0);
        m_VolumetricFogBlurShader->SetVec2("u_Direction", glm::vec2(1.0f, 0.0f));
        DrawFullscreenQuad();

        
        m_VolumetricFogFBO[0]->Bind();
        glClear(GL_COLOR_BUFFER_BIT);

        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, m_VolumetricFogFBO[1]->GetColorAttachment(0));
        m_VolumetricFogBlurShader->SetInt ("u_Texture",  0);
        m_VolumetricFogBlurShader->SetVec2("u_Direction", glm::vec2(0.0f, 1.0f));
        DrawFullscreenQuad();
    }

    m_VolumetricFogBlurShader->Unbind();

    
    m_HDRFBO->Bind();
    glViewport(0, 0, (GLsizei)fullW, (GLsizei)fullH);

    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);   
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_VolumetricFogFBO[0]->GetColorAttachment(0));

    m_VolumetricFogCompositeShader->Bind();
    m_VolumetricFogCompositeShader->SetInt("u_FogTexture", 0);
    DrawFullscreenQuad();
    m_VolumetricFogCompositeShader->Unbind();

    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDisable(GL_BLEND);
    m_HDRFBO->Unbind();

    glClearColor(prevClear[0], prevClear[1], prevClear[2], prevClear[3]);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
}

void DeferredRenderer::ApplyFXAA(uint32_t sourceTexture,
                                 uint32_t targetFBO,
                                 uint32_t width, uint32_t height,
                                 const FXAAParams& params)
{
    glBindFramebuffer(GL_FRAMEBUFFER, targetFBO);
    glViewport(0, 0, (GLsizei)width, (GLsizei)height);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_BLEND);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, sourceTexture);
    
    
    

    m_FXAAShader->Bind();
    m_FXAAShader->SetInt  ("u_ColorTexture",     0);
    m_FXAAShader->SetVec2 ("u_TexelSize",
                           glm::vec2(1.0f / (float)width, 1.0f / (float)height));
    m_FXAAShader->SetFloat("u_EdgeThreshold",    params.EdgeThreshold);
    m_FXAAShader->SetFloat("u_EdgeThresholdMin", params.EdgeThresholdMin);
    m_FXAAShader->SetFloat("u_SubpixelBlending", params.SubpixelBlending);

    DrawFullscreenQuad();
    m_FXAAShader->Unbind();
    glBindTexture(GL_TEXTURE_2D, 0);
}

void DeferredRenderer::GenerateSSAOKernel()
{
    std::mt19937 rng(1337);
    std::uniform_real_distribution<float> randN(-1.0f, 1.0f);
    std::uniform_real_distribution<float> rand01(0.0f, 1.0f);

    for (int i = 0; i < 32; ++i)
    {
        glm::vec3 s(randN(rng), randN(rng), rand01(rng));
        s = glm::normalize(s);
        s *= rand01(rng);

        
        float scale = static_cast<float>(i) / 32.0f;
        scale = glm::mix(0.1f, 1.0f, scale * scale);
        s *= scale;

        m_SSAOKernel[i] = s;
    }
}

void DeferredRenderer::EnsureSSAOTargets(uint32_t width, uint32_t height)
{
    if (width == 0 || height == 0)
        return;

    const uint32_t halfW = std::max(1u, width  / 2u);
    const uint32_t halfH = std::max(1u, height / 2u);

    
    if (!m_SSAOFBO)
    {
        m_SSAOFBO = std::make_unique<Framebuffer>(halfW, halfH);
        m_SSAOFBO->Bind();
        m_SSAOFBO->AttachColorTexture(GL_R8, GL_RED, GL_UNSIGNED_BYTE, 0);
        m_SSAOFBO->CheckStatus();
        m_SSAOFBO->Unbind();

        glBindTexture(GL_TEXTURE_2D, m_SSAOFBO->GetColorAttachment(0));
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    else m_SSAOFBO->Resize(halfW, halfH);

    
    if (!m_SSAOBlurFBO)
    {
        m_SSAOBlurFBO = std::make_unique<Framebuffer>(halfW, halfH);
        m_SSAOBlurFBO->Bind();
        m_SSAOBlurFBO->AttachColorTexture(GL_R8, GL_RED, GL_UNSIGNED_BYTE, 0);
        m_SSAOBlurFBO->CheckStatus();
        m_SSAOBlurFBO->Unbind();

        glBindTexture(GL_TEXTURE_2D, m_SSAOBlurFBO->GetColorAttachment(0));
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    else m_SSAOBlurFBO->Resize(halfW, halfH);
}

void DeferredRenderer::SSAOPass(const glm::mat4& viewMatrix,
                                const glm::mat4& projectionMatrix,
                                const PostProcessSettings& post)
{
    m_HasSSAO = false;
    if (!m_SSAOShader || !m_SSAOBlurShader) return;

    const uint32_t fullW = m_GBuffer->GetWidth();
    const uint32_t fullH = m_GBuffer->GetHeight();
    if (fullW == 0 || fullH == 0) return;

    EnsureSSAOTargets(fullW, fullH);

    const uint32_t halfW = std::max(1u, fullW / 2u);
    const uint32_t halfH = std::max(1u, fullH / 2u);

    const float projC = projectionMatrix[2][2];
    const float projD = projectionMatrix[3][2];
    const float nearPlane = (projC != 1.0f) ? projD / (projC - 1.0f) : 0.1f;
    const float farPlane  = (projC != -1.0f) ? projD / (projC + 1.0f) : 100.0f;

    GLfloat prev[4]; glGetFloatv(GL_COLOR_CLEAR_VALUE, prev);

    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_BLEND);

    
    m_SSAOFBO->Bind();
    glViewport(0, 0, (GLsizei)halfW, (GLsizei)halfH);
    glClearColor(1.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_GBuffer->GetDepthAttachment());
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, m_GBuffer->GetTexture(GBuffer::NORMAL));

    m_SSAOShader->Bind();
    m_SSAOShader->SetInt  ("u_DepthTexture",  0);
    m_SSAOShader->SetInt  ("u_NormalTexture", 1);
    m_SSAOShader->SetMat4 ("u_View",          viewMatrix);
    m_SSAOShader->SetMat4 ("u_Projection",    projectionMatrix);
    m_SSAOShader->SetMat4 ("u_InvProjection", glm::inverse(projectionMatrix));
    m_SSAOShader->SetFloat("u_Radius",        glm::max(post.SSAORadius, 0.01f));
    m_SSAOShader->SetFloat("u_Bias",          glm::max(post.SSAOBias,   0.0f));
    m_SSAOShader->SetFloat("u_Power",         glm::max(post.SSAOPower,  0.1f));
    m_SSAOShader->SetInt  ("u_Samples",       std::clamp(post.SSAOSamples, 4, 32));

    for (int i = 0; i < 32; ++i)
    {
        const std::string n = "u_Kernel[" + std::to_string(i) + "]";
        m_SSAOShader->SetVec3(n, m_SSAOKernel[i]);
    }

    DrawFullscreenQuad();
    m_SSAOShader->Unbind();

    
    const glm::vec2 halfTexel(1.0f / (float)halfW, 1.0f / (float)halfH);

    
    m_SSAOBlurFBO->Bind();
    glViewport(0, 0, (GLsizei)halfW, (GLsizei)halfH);
    glClear(GL_COLOR_BUFFER_BIT);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_SSAOFBO->GetColorAttachment(0));
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, m_GBuffer->GetDepthAttachment());

    m_SSAOBlurShader->Bind();
    m_SSAOBlurShader->SetInt  ("u_AOTexture",    0);
    m_SSAOBlurShader->SetInt  ("u_DepthTexture", 1);
    m_SSAOBlurShader->SetVec2 ("u_TexelSize",    halfTexel);
    m_SSAOBlurShader->SetVec2 ("u_BlurAxis",     glm::vec2(1.0f, 0.0f));
    m_SSAOBlurShader->SetFloat("u_NearPlane",    nearPlane);
    m_SSAOBlurShader->SetFloat("u_FarPlane",     farPlane);

    DrawFullscreenQuad();
    m_SSAOBlurShader->Unbind();

    
    m_SSAOFBO->Bind();
    glViewport(0, 0, (GLsizei)halfW, (GLsizei)halfH);
    glClear(GL_COLOR_BUFFER_BIT);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_SSAOBlurFBO->GetColorAttachment(0));
    

    m_SSAOBlurShader->Bind();
    m_SSAOBlurShader->SetInt  ("u_AOTexture",    0);
    m_SSAOBlurShader->SetInt  ("u_DepthTexture", 1);
    m_SSAOBlurShader->SetVec2 ("u_TexelSize",    halfTexel);
    m_SSAOBlurShader->SetVec2 ("u_BlurAxis",     glm::vec2(0.0f, 1.0f));
    m_SSAOBlurShader->SetFloat("u_NearPlane",    nearPlane);
    m_SSAOBlurShader->SetFloat("u_FarPlane",     farPlane);

    DrawFullscreenQuad();
    m_SSAOBlurShader->Unbind();

    glBindTexture(GL_TEXTURE_2D, 0);
    m_SSAOFBO->Unbind();

    glClearColor(prev[0], prev[1], prev[2], prev[3]);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);

    m_HasSSAO = true;
}

void DeferredRenderer::ForwardTransparentPass(
    const FrameRenderData& frame,
    const glm::vec3& cameraPosition,
    const glm::mat4& viewMatrix,
    const glm::mat4& projectionMatrix,
    const std::vector<GPULight>& lights,
    const SkyboxParams& skybox,
    float timeSeconds)
{
    if (frame.TransparentInstances.empty())
        return;

    
    std::vector<size_t> order(frame.TransparentInstances.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;

    const glm::vec3 camPos = cameraPosition;
    std::sort(order.begin(), order.end(),
        [&](size_t a, size_t b)
        {
            const glm::vec3 pa(frame.TransparentInstances[a].GPU.Model[3]);
            const glm::vec3 pb(frame.TransparentInstances[b].GPU.Model[3]);
            const float da = glm::dot(pa - camPos, pa - camPos);
            const float db = glm::dot(pb - camPos, pb - camPos);
            return da > db;   
        });

    
    std::vector<InstanceGPU> sortedGPU;
    sortedGPU.reserve(order.size());
    for (size_t idx : order)
        sortedGPU.push_back(frame.TransparentInstances[idx].GPU);
    InstanceBuffer::GetTransparent().Upload(sortedGPU);
    m_HDRFBO->Bind();
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                           GL_TEXTURE_2D, m_GBuffer->GetDepthAttachment(), 0);
    glViewport(0, 0, (GLsizei)m_GBuffer->GetWidth(), (GLsizei)m_GBuffer->GetHeight());

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_FALSE);                        
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_CULL_FACE);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, InstanceBuffer::GetTransparent().GetSSBO());
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, MaterialLibrary::Get().GetMaterialSSBO());
    BindBonePalette();
    m_ForwardShader->Bind();
    m_ForwardShader->SetMat4("u_View",       viewMatrix);
    m_ForwardShader->SetMat4("u_Projection", projectionMatrix);
    m_ForwardShader->SetVec3("u_CameraPosition", cameraPosition);

    const bool hasCubemap = skybox.CubemapPtr && skybox.CubemapPtr->GetID() != 0;
    if (hasCubemap)
        skybox.CubemapPtr->Bind(4);
    m_ForwardShader->SetInt("u_EnvironmentMap", 4);
    ApplySkyUniforms(*m_ForwardShader, skybox, timeSeconds);
    m_ForwardShader->SetVec3("u_AmbientColor", m_LastAmbientColor);
    m_ForwardShader->SetFloat("u_AmbientIntensity", m_LastAmbientIntensity);

    const int lightCount = (int)std::min<size_t>(lights.size(), (size_t)kMaxLights);
    m_ForwardShader->SetInt("u_LightCount", lightCount);
    const auto& N = GetLightUniformNames();
    for (int i = 0; i < lightCount; ++i)
    {
        const auto& L = lights[i];
        const auto& n = N[i];
        m_ForwardShader->SetVec3 (n.Position, L.Position);
        m_ForwardShader->SetFloat(n.Range, L.Range);
        m_ForwardShader->SetVec3 (n.Direction, L.Direction);
        m_ForwardShader->SetFloat(n.Intensity, L.Intensity);
        m_ForwardShader->SetVec3 (n.Color, L.Color);
        m_ForwardShader->SetInt  (n.LightType, L.LightType);
        m_ForwardShader->SetFloat(n.InnerCutoff, L.InnerCutoff);
        m_ForwardShader->SetFloat(n.OuterCutoff, L.OuterCutoff);
        m_ForwardShader->SetInt  (n.ShadowMode,      L.ShadowMode);
        m_ForwardShader->SetFloat(n.ShadowStrength,  L.ShadowStrength);
        m_ForwardShader->SetFloat(n.BiasMultiplier,  L.BiasMultiplier);
        m_ForwardShader->SetInt  (n.ShadowSlot,      L.ShadowSlot);
    }

    MeshLibrary::Get().BindVAO();

    
    for (size_t i = 0; i < sortedGPU.size(); ++i)
    {
        const InstanceGPU& inst = sortedGPU[i];
        if (!MeshLibrary::Get().IsValid(inst.MeshId))
            continue;
        const MeshGPU& mesh = MeshLibrary::Get().Get(inst.MeshId);
        if (mesh.IndexCount == 0)
            continue;

        m_ForwardShader->SetUInt("u_InstanceIndex", (uint32_t)i);

        const void* indexOffset =
            (const void*)(uintptr_t)(mesh.BaseIndex * sizeof(uint32_t));

        glDrawElementsBaseVertex(GL_TRIANGLES,
                                 (GLsizei)mesh.IndexCount,
                                 GL_UNSIGNED_INT,
                                 indexOffset,
                                 (GLint)mesh.BaseVertex);
    }

    glBindVertexArray(0);
    m_ForwardShader->Unbind();

    if (hasCubemap)
        skybox.CubemapPtr->Unbind(4);

    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                           GL_TEXTURE_2D, 0, 0);
    m_HDRFBO->Unbind();
}

void DeferredRenderer::RenderParticles(const ParticleFrameData& particles,
                                       const glm::vec3& cameraPosition,
                                       const glm::mat4& viewMatrix,
                                       const glm::mat4& projectionMatrix,
                                       float timeSeconds)
{
    m_FrameStats.ParticleEmitters =
        static_cast<uint32_t>(particles.Emitters.size());
    m_FrameStats.ParticleCapacity = 0;
    m_FrameStats.ParticlesSpawned = particles.SpawnedThisFrame;

    if (particles.Emitters.empty() || !m_ParticleEmitShader ||
        !m_ParticleSimShader || !m_ParticleShader)
    {
        m_ParticleLayoutValid = false;
        return;
    }

    const ParticleEmitterGPU& last = particles.Emitters.back();
    const uint32_t totalParticles = last.Range.x + last.Range.y;
    if (totalParticles == 0)
    {
        m_ParticleLayoutValid = false;
        return;
    }
    m_FrameStats.ParticleCapacity = totalParticles;

    EnsureParticleResources(static_cast<uint32_t>(particles.Emitters.size()),
                            totalParticles);

    uint64_t layoutHash = 1469598103934665603ull;
    auto mixLayout = [&layoutHash](uint32_t value)
    {
        layoutHash ^= value;
        layoutHash *= 1099511628211ull;
    };
    for (const ParticleEmitterGPU& emitter : particles.Emitters)
    {
        mixLayout(emitter.Identity.x);
        mixLayout(emitter.Identity.y);
        mixLayout(emitter.Range.x);
        mixLayout(emitter.Range.y);
    }
    mixLayout(static_cast<uint32_t>(particles.Emitters.size()));

    glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_ParticleEmitterSSBO);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0,
                    static_cast<GLsizeiptr>(
                        particles.Emitters.size() * sizeof(ParticleEmitterGPU)),
                    particles.Emitters.data());

    const bool layoutChanged =
        !m_ParticleLayoutValid || layoutHash != m_ParticleLayoutHash;
    if (layoutChanged)
    {
        // Entity order/capacities changed. The GPU buffer is partitioned by
        // emitter, so drop all old particle state and let the new layout start
        // with dead particles.
        const GLuint zero = 0u;
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_ParticleSSBO);
        glClearBufferSubData(GL_SHADER_STORAGE_BUFFER, GL_R32UI, 0,
                             static_cast<GLsizeiptr>(totalParticles *
                                                     sizeof(ParticleGPU)),
                             GL_RED_INTEGER, GL_UNSIGNED_INT, &zero);
        glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
        m_ParticleLayoutHash = layoutHash;
        m_ParticleLayoutValid = true;
    }
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

    const uint32_t drawArgs[4] = { 6u, 0u, 0u, 0u };
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, m_ParticleIndirectSSBO);
    glBufferSubData(GL_DRAW_INDIRECT_BUFFER, 0, sizeof(drawArgs), drawArgs);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);

    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 10, m_ParticleEmitterSSBO);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 11, m_ParticleSSBO);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 12, m_ParticleVisibleSSBO);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 13, m_ParticleIndirectSSBO);

    // Pass 1: emit. Each particle's random seed only depends on emitter/slot/
    // cursor/time, so the CPU never has to know individual particle data.
    m_ParticleEmitShader->Bind();
    m_ParticleEmitShader->SetFloat("u_Time", timeSeconds);
    for (std::size_t i = 0; i < particles.Emitters.size(); ++i)
    {
        const uint32_t spawnCount = particles.Emitters[i].Range.z;
        if (spawnCount == 0)
            continue;
        m_ParticleEmitShader->SetUInt("u_EmitterIndex",
                                      static_cast<uint32_t>(i));
        const uint32_t groups =
            (spawnCount + kParticleWorkGroupSize - 1u) /
            kParticleWorkGroupSize;
        glDispatchCompute(groups, 1, 1);
    }
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
    m_ParticleEmitShader->Unbind();

    // Pass 2: simulate, simulate-space collision, frustum/distance cull and
    // compact visible particle indices atomically into one indirect draw.
    const Frustum frustum =
        Frustum::FromViewProjection(projectionMatrix * viewMatrix);
    m_ParticleSimShader->Bind();
    m_ParticleSimShader->SetFloat("u_Dt", particles.DeltaTime);
    m_ParticleSimShader->SetFloat("u_Time", timeSeconds);
    m_ParticleSimShader->SetVec3("u_CameraPosition", cameraPosition);
    for (int i = 0; i < 6; ++i)
        m_ParticleSimShader->SetVec4("u_Frustum[" + std::to_string(i) + "]",
                                     frustum.Planes[i]);
    for (std::size_t i = 0; i < particles.Emitters.size(); ++i)
    {
        const uint32_t capacity = particles.Emitters[i].Range.y;
        if (capacity == 0)
            continue;
        m_ParticleSimShader->SetUInt("u_EmitterIndex",
                                     static_cast<uint32_t>(i));
        const uint32_t groups =
            (capacity + kParticleWorkGroupSize - 1u) /
            kParticleWorkGroupSize;
        glDispatchCompute(groups, 1, 1);
    }
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT | GL_COMMAND_BARRIER_BIT);
    m_ParticleSimShader->Unbind();

    const uint32_t width = m_GBuffer->GetWidth();
    const uint32_t height = m_GBuffer->GetHeight();

    // Copy opaque depth before HDR samples it. Sampling the G-Buffer depth
    // texture while it is attached to the particle target would be a feedback
    // loop on strict drivers.
    EnsureParticleDepthCopy(width, height);
    const GLboolean scissorWasEnabled = glIsEnabled(GL_SCISSOR_TEST);
    if (scissorWasEnabled)
        glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, m_GBuffer->GetFramebufferID());
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_ParticleDepthCopyFBO);
    glBlitFramebuffer(0, 0, static_cast<GLint>(width),
                      static_cast<GLint>(height),
                      0, 0, static_cast<GLint>(width),
                      static_cast<GLint>(height),
                      GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (scissorWasEnabled)
        glEnable(GL_SCISSOR_TEST);

    m_HDRFBO->Bind();
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                           GL_TEXTURE_2D, m_GBuffer->GetDepthAttachment(), 0);
    glViewport(0, 0, static_cast<GLsizei>(width),
               static_cast<GLsizei>(height));
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_CULL_FACE);

    glActiveTexture(GL_TEXTURE0 + 11);
    glBindTexture(GL_TEXTURE_2D, m_ParticleDepthCopyTex);
    glActiveTexture(GL_TEXTURE0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 10, m_ParticleEmitterSSBO);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 11, m_ParticleSSBO);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 12, m_ParticleVisibleSSBO);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, m_ParticleIndirectSSBO);

    const float projC = projectionMatrix[2][2];
    const float projD = projectionMatrix[3][2];
    const float nearPlane = (projC != 1.0f) ? projD / (projC - 1.0f) : 0.1f;
    const float farPlane = (projC != -1.0f) ? projD / (projC + 1.0f) : 100.0f;

    m_ParticleShader->Bind();
    m_ParticleShader->SetMat4("u_View", viewMatrix);
    m_ParticleShader->SetMat4("u_Projection", projectionMatrix);
    m_ParticleShader->SetInt("u_SceneDepth", 11);
    m_ParticleShader->SetVec2(
        "u_Resolution", glm::vec2(static_cast<float>(width),
                                  static_cast<float>(height)));
    m_ParticleShader->SetFloat("u_Near", nearPlane);
    m_ParticleShader->SetFloat("u_Far", farPlane);

    glBindVertexArray(m_ParticleVAO);
    glDrawArraysIndirect(GL_TRIANGLES, nullptr);
    glBindVertexArray(0);
    m_ParticleShader->Unbind();

    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
    glActiveTexture(GL_TEXTURE0 + 11);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                           GL_TEXTURE_2D, 0, 0);
    m_HDRFBO->Unbind();
}

void DeferredRenderer::RenderOutlinePass(const FrameRenderData &frame,
                                         const std::vector<entt::entity> &selectedEntities,
                                         const glm::mat4 &viewMatrix,
                                         const glm::mat4 &projectionMatrix,
                                         uint32_t width, uint32_t height)
{
    m_HasOutline = false;

    if (!m_OutlineShader || !m_OutlineFBO)
        return;
    if (!m_HasGeometryProjection)
        return;

    if (selectedEntities.empty())
        return;

    
    const uint32_t targetW = width  ? width  : m_GBuffer->GetWidth();
    const uint32_t targetH = height ? height : m_GBuffer->GetHeight();
    if (targetW == 0 || targetH == 0)
        return;

    EnsurePostTargets(targetW, targetH);

    
    GLfloat prevClearColor[4];
    glGetFloatv(GL_COLOR_CLEAR_VALUE, prevClearColor);

    const GLuint sceneDepth = m_GBuffer->GetDepthAttachment();
    if (sceneDepth == 0)
    {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glClearColor(prevClearColor[0], prevClearColor[1],
                     prevClearColor[2], prevClearColor[3]);
        return;
    }
    m_OutlineFBO->Bind();
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                           GL_TEXTURE_2D, sceneDepth, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
    {
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                               GL_TEXTURE_2D, 0, 0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glClearColor(prevClearColor[0], prevClearColor[1],
                     prevClearColor[2], prevClearColor[3]);
        return;
    }
    glViewport(0, 0, (GLsizei)targetW, (GLsizei)targetH);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    // This pass writes a screen-space protection mask, not an expanded shell.
    // It must see exactly the depth the G-Buffer already holds: GL_LEQUAL
    // passes for the selected object's own visible surface (identical
    // projection and vertex transform) and fails for anything occluded.
    // Polygon offset here biases grazing triangles toward the camera and
    // leaks the mask through a nearer object, producing the false outline.
    // Depth clamp would do the same for geometry behind the near plane, so
    // both are deliberately off.
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDisable(GL_DEPTH_CLAMP);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, InstanceBuffer::Get().GetSSBO());
    BindBonePalette();
    m_OutlineShader->Bind();
    m_OutlineShader->SetMat4("u_View", viewMatrix);
    // Reuse the projection that produced the G-Buffer depth we are testing
    // against.  Rebuilding it here would desync the mask when TAA jitter
    // changes between passes.
    m_OutlineShader->SetMat4("u_Projection", m_GeometryProjection);

    MeshLibrary::Get().BindVAO();

    bool anyDrawn = false;
    for (entt::entity sel : selectedEntities)
    {
        if (sel == entt::null) continue;

        int selectedIdx = -1;
        for (size_t i = 0; i < frame.InstanceEntities.size(); ++i)
        {
            if (frame.InstanceEntities[i] == sel)
            {
                selectedIdx = (int)i;
                break;
            }
        }
        if (selectedIdx < 0) continue;

        const InstanceGPU& inst = frame.Instances[selectedIdx];
        if (!MeshLibrary::Get().IsValid(inst.MeshId))
            continue;
        const MeshGPU& mesh = MeshLibrary::Get().Get(inst.MeshId);
        if (mesh.IndexCount == 0) continue;

        m_OutlineShader->SetUInt("u_InstanceIndex", (uint32_t)selectedIdx);

        const void* indexOffset =
            (const void*)(uintptr_t)(mesh.BaseIndex * sizeof(uint32_t));

        glDrawElementsBaseVertex(GL_TRIANGLES,
                                 (GLsizei)mesh.IndexCount,
                                 GL_UNSIGNED_INT,
                                 indexOffset,
                                 (GLint)mesh.BaseVertex);
        anyDrawn = true;
    }

    glBindVertexArray(0);
    m_OutlineShader->Unbind();
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                           GL_TEXTURE_2D, 0, 0);
    m_OutlineFBO->Unbind();
    glDisable(GL_CULL_FACE);
    glClearColor(prevClearColor[0], prevClearColor[1],
                 prevClearColor[2], prevClearColor[3]);

    m_HasOutline = anyDrawn;
}

void DeferredRenderer::ReloadShaders()
{
    auto reloadSafe = [](std::unique_ptr<Shader>& shader)
    {
        if (shader)
        {
            try { shader->Reload(); }
            catch (const std::exception& e)
            {
                BINAX_LOG_ERROR("Shader reload failed: {0}", e.what());
            }
        }
    };

    reloadSafe(m_GeometryShader);
    reloadSafe(m_LightingShader);
    reloadSafe(m_FXAAShader);
    reloadSafe(m_TAAShader);
    reloadSafe(m_TonemapShader);
    reloadSafe(m_CullShader);
    reloadSafe(m_ParticleEmitShader);
    reloadSafe(m_ParticleSimShader);
    reloadSafe(m_ParticleShader);
    reloadSafe(m_MotionBlurShader);
    reloadSafe(m_LensFlareShader);
    reloadSafe(m_BloomDownShader);
    reloadSafe(m_BloomUpShader);
    reloadSafe(m_OutlineShader);
    reloadSafe(m_ShadowDepthShader);
    reloadSafe(m_ShadowDepthPointShader);
    reloadSafe(m_SSAOShader);
    reloadSafe(m_SSAOBlurShader);
    reloadSafe(m_VolumetricFogShader);
    reloadSafe(m_VolumetricFogBlurShader);
    reloadSafe(m_VolumetricFogCompositeShader);
    reloadSafe(m_ForwardShader);
    reloadSafe(m_ProbeSkyboxShader);
    reloadSafe(m_WireframeShader);
    reloadSafe(m_ShaftShader);
    reloadSafe(m_ShaftTemporalShader);
    reloadSafe(m_ShaftCompositeShader);
    reloadSafe(m_HzbShader);
    reloadSafe(m_SSRShader);
    reloadSafe(m_DecalShader);

    BINAX_LOG_INFO("Shaders reloaded from disk");
}
 

void DeferredRenderer::RenderWireframeOverlay(const FrameRenderData &frame,
                                              const glm::mat4 &viewMatrix,
                                              const glm::mat4 &projectionMatrix,
                                              uint32_t targetFBO,
                                              uint32_t width,
                                              uint32_t height,
                                              const glm::vec3 &wireColor,
                                              float opacity)
{
    if (!m_WireframeShader)
        return;
    if (!m_HasGeometryProjection)
        return;
    if (frame.Instances.empty())
        return;

    const uint32_t w = width ? width : m_GBuffer->GetWidth();
    const uint32_t h = height ? height : m_GBuffer->GetHeight();
    if (w == 0 || h == 0)
        return;

    glBindFramebuffer(GL_FRAMEBUFFER, targetFBO);
    glViewport(0, 0, (GLsizei)w, (GLsizei)h);

    
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);

    glEnable(GL_POLYGON_OFFSET_LINE);
    glPolygonOffset(0.0f, -1.0f);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);

    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, InstanceBuffer::Get().GetSSBO());
    BindBonePalette();

    m_WireframeShader->Bind();
    m_WireframeShader->SetMat4("u_View", viewMatrix);
    m_WireframeShader->SetMat4("u_Projection", m_GeometryProjection);
    m_WireframeShader->SetVec3("u_WireColor", glm::max(wireColor, glm::vec3(0.0f)));
    m_WireframeShader->SetFloat("u_Opacity", glm::clamp(opacity, 0.0f, 1.0f));

    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    glLineWidth(1.0f);

    MeshLibrary::Get().BindVAO();
    for (size_t i = 0; i < frame.Instances.size(); ++i)
    {
        const InstanceGPU &inst = frame.Instances[i];
        if (!MeshLibrary::Get().IsValid(inst.MeshId))
            continue;
        const MeshGPU &mesh = MeshLibrary::Get().Get(inst.MeshId);
        if (mesh.IndexCount == 0)
            continue;

        m_WireframeShader->SetUInt("u_InstanceIndex", (uint32_t)i);
        const void *indexOffset =
            (const void *)(uintptr_t)(mesh.BaseIndex * sizeof(uint32_t));
        glDrawElementsBaseVertex(GL_TRIANGLES,
                                 (GLsizei)mesh.IndexCount,
                                 GL_UNSIGNED_INT,
                                 indexOffset,
                                 (GLint)mesh.BaseVertex);
    }
    glBindVertexArray(0);

    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glDisable(GL_POLYGON_OFFSET_LINE);

    m_WireframeShader->Unbind();

    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

// ============================================================================
// Volumetric light shafts (Spot Light) — cone proxy mesh + bounded in-cone
// integration, rendered at a reduced resolution with temporal accumulation
// and bilateral depth-aware upsample into the HDR buffer.
// ============================================================================

void DeferredRenderer::EnsureHzbTargets(uint32_t width, uint32_t height)
{
    if (width == 0 || height == 0)
        return;
    if (m_HzbWidth == width && m_HzbHeight == height && !m_HzbMips.empty())
        return;

    m_HzbMips.clear();
    m_HzbWidth  = width;
    m_HzbHeight = height;

    uint32_t w = width, h = height;
    for (int i = 0; i < 16; ++i)
    {
        auto fb = std::make_unique<Framebuffer>(w, h);
        fb->Bind();
        fb->AttachColorTexture(GL_R32F, GL_RED, GL_FLOAT, 0);
        fb->CheckStatus();
        fb->Unbind();
        m_HzbMips.push_back(std::move(fb));

        if (w == 1 && h == 1)
            break;
        w = std::max(1u, w / 2);
        h = std::max(1u, h / 2);
    }
    m_HzbValid = false;
}

// Builds a max-depth pyramid from the previous frame's opaque G-Buffer depth.
// For every tile the HZB stores the farthest visible depth, so a box whose
// nearest depth is behind that value is fully occluded.
void DeferredRenderer::BuildHzb()
{
    const uint32_t w = m_GBuffer->GetWidth();
    const uint32_t h = m_GBuffer->GetHeight();
    if (w == 0 || h == 0 || !m_HzbShader)
    {
        m_HzbValid = false;
        return;
    }

    EnsureHzbTargets(w, h);
    if (m_HzbMips.empty())
    {
        m_HzbValid = false;
        return;
    }

    GLint prevViewport[4] = { 0, 0, 0, 0 };
    glGetIntegerv(GL_VIEWPORT, prevViewport);
    const GLboolean prevDepthTest = glIsEnabled(GL_DEPTH_TEST);
    const GLboolean prevBlend     = glIsEnabled(GL_BLEND);
    const GLboolean prevCull      = glIsEnabled(GL_CULL_FACE);
    GLboolean prevDepthMask = GL_TRUE;
    glGetBooleanv(GL_DEPTH_WRITEMASK, &prevDepthMask);

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glDepthMask(GL_FALSE);

    m_HzbShader->Bind();
    m_HzbShader->SetInt("u_SrcTexture", 0);
    glActiveTexture(GL_TEXTURE0);

    uint32_t srcW = w, srcH = h;
    for (size_t i = 0; i < m_HzbMips.size(); ++i)
    {
        Framebuffer& dst = *m_HzbMips[i];
        dst.Bind();
        glViewport(0, 0, (GLsizei)dst.GetWidth(), (GLsizei)dst.GetHeight());

        if (i == 0)
            glBindTexture(GL_TEXTURE_2D, m_GBuffer->GetDepthAttachment());
        else
            glBindTexture(GL_TEXTURE_2D, m_HzbMips[i - 1]->GetColorAttachment(0));

        m_HzbShader->SetInt("u_IsDepthCopy", i == 0 ? 1 : 0);
        m_HzbShader->SetVec2("u_SrcSize", glm::vec2((float)srcW, (float)srcH));
        DrawFullscreenQuad();

        srcW = dst.GetWidth();
        srcH = dst.GetHeight();
    }

    m_HzbShader->Unbind();
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(prevViewport[0], prevViewport[1], prevViewport[2], prevViewport[3]);
    glDepthMask(prevDepthMask);
    if (prevDepthTest) glEnable(GL_DEPTH_TEST);
    if (prevBlend)     glEnable(GL_BLEND);
    if (prevCull)      glEnable(GL_CULL_FACE);

    m_HzbValid = true;
}

void DeferredRenderer::EnsureShaftMesh()
{
    if (m_ShaftVAO != 0)
        return;

    // Canonical cone: apex at origin, axis -Z, z in [-1, 0], radius = -z.
    // Scaled in the vertex shader by tan(outerAngle) * MaxDistance.
    constexpr int kSegments = 48;
    constexpr int kRings    = 24;

    std::vector<glm::vec3> vertices;
    std::vector<uint32_t>  indices;
    vertices.reserve((kRings + 1) * kSegments + 1);
    indices.reserve(kRings * kSegments * 6 + kSegments * 3);

    for (int i = 0; i <= kRings; ++i)
    {
        const float t = static_cast<float>(i) / static_cast<float>(kRings);
        for (int j = 0; j < kSegments; ++j)
        {
            const float a = 6.28318530717958647692f * static_cast<float>(j) /
                            static_cast<float>(kSegments);
            vertices.push_back(glm::vec3(t * std::cos(a), t * std::sin(a), -t));
        }
    }

    const uint32_t centerIndex = static_cast<uint32_t>(vertices.size());
    vertices.push_back(glm::vec3(0.0f, 0.0f, -1.0f));

    auto ringIndex = [kSegments](int ring, int seg) -> uint32_t
    {
        return static_cast<uint32_t>(ring * kSegments + (seg % kSegments));
    };

    for (int i = 0; i < kRings; ++i)
    {
        for (int j = 0; j < kSegments; ++j)
        {
            const uint32_t a = ringIndex(i, j);
            const uint32_t b = ringIndex(i + 1, j);
            const uint32_t c = ringIndex(i + 1, j + 1);
            const uint32_t d = ringIndex(i, j + 1);
            indices.push_back(a); indices.push_back(b); indices.push_back(c);
            indices.push_back(a); indices.push_back(c); indices.push_back(d);
        }
    }
    // Far cap (outward normal -Z).
    for (int j = 0; j < kSegments; ++j)
    {
        indices.push_back(centerIndex);
        indices.push_back(ringIndex(kRings, j + 1));
        indices.push_back(ringIndex(kRings, j));
    }

    glGenVertexArrays(1, &m_ShaftVAO);
    glGenBuffers(1, &m_ShaftVBO);
    glGenBuffers(1, &m_ShaftEBO);
    glBindVertexArray(m_ShaftVAO);
    glBindBuffer(GL_ARRAY_BUFFER, m_ShaftVBO);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(vertices.size() * sizeof(glm::vec3)),
                 vertices.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(glm::vec3), nullptr);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_ShaftEBO);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(indices.size() * sizeof(uint32_t)),
                 indices.data(), GL_STATIC_DRAW);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);

    m_ShaftIndexCount = static_cast<GLsizei>(indices.size());
}

void DeferredRenderer::EnsureShaftTargets(uint32_t width, uint32_t height)
{
    if (width == 0 || height == 0)
        return;
    if (m_ShaftRawFBO && m_ShaftWidth == width && m_ShaftHeight == height)
        return;

    if (!m_ShaftRawFBO)
    {
        m_ShaftRawFBO = std::make_unique<Framebuffer>(width, height);
        m_ShaftRawFBO->Bind();
        m_ShaftRawFBO->AttachColorTexture(GL_RGBA16F, GL_RGBA, GL_FLOAT, 0);
        m_ShaftRawFBO->CheckStatus();
        m_ShaftRawFBO->Unbind();

        for (int i = 0; i < 2; ++i)
        {
            m_ShaftHistory[i] = std::make_unique<Framebuffer>(width, height);
            m_ShaftHistory[i]->Bind();
            m_ShaftHistory[i]->AttachColorTexture(GL_RGBA16F, GL_RGBA, GL_FLOAT, 0);
            m_ShaftHistory[i]->CheckStatus();
            m_ShaftHistory[i]->Unbind();
        }
    }
    else
    {
        m_ShaftRawFBO->Resize(width, height);
        m_ShaftHistory[0]->Resize(width, height);
        m_ShaftHistory[1]->Resize(width, height);
    }

    m_ShaftWidth  = width;
    m_ShaftHeight = height;
    m_ShaftHistoryIndex = 0;
    m_ShaftHistoryValid = false;
}

void DeferredRenderer::RenderVolumetricLightShafts(
    const FrameRenderData& frame,
    const std::vector<VolumetricLightShaftInstance>& shafts,
    const glm::vec3& cameraPosition,
    const glm::mat4& viewMatrix,
    const glm::mat4& projectionMatrix,
    float timeSeconds)
{
    (void)frame;
    m_ShaftsReady = false;

    if (!m_ShaftShader || !m_ShaftTemporalShader || !m_ShaftCompositeShader)
        return;
    if (shafts.empty())
    {
        m_ShaftHistoryValid = false;
        return;
    }

    const uint32_t fullW = m_GBuffer->GetWidth();
    const uint32_t fullH = m_GBuffer->GetHeight();
    if (fullW == 0 || fullH == 0)
        return;

    // Finest resolution requested by any active shaft drives the shared buffer.
    uint32_t divisor = 4;
    for (const auto& s : shafts)
    {
        if (s.Params.ResolutionScale == VolumetricShaftResolutionScale::Full)
            divisor = 1;
        else if (s.Params.ResolutionScale == VolumetricShaftResolutionScale::Half)
            divisor = std::min<uint32_t>(divisor, 2u);
    }
    const uint32_t tw = std::max(1u, fullW / divisor);
    const uint32_t th = std::max(1u, fullH / divisor);
    EnsureShaftTargets(tw, th);
    EnsureShaftMesh();
    if (m_ShaftVAO == 0 || m_ShaftIndexCount == 0 || !m_ShaftRawFBO)
        return;

    const VolumetricLightShaftComponent& firstParams = shafts.front().Params;
    m_ShaftDepthSigma       = std::max(firstParams.BilateralDepthSigma, 1e-4f);
    m_ShaftTemporalBlend    = glm::clamp(firstParams.TemporalBlend, 0.0f, 0.98f);
    m_ShaftNeighborhoodClamp = std::max(firstParams.NeighborhoodClamp, 0.0f);

    GLfloat prevClear[4];
    glGetFloatv(GL_COLOR_CLEAR_VALUE, prevClear);

    const glm::mat4 projJittered = JitteredProjection(projectionMatrix);
    const glm::mat4 viewProj     = projJittered * viewMatrix;
    const glm::mat4 invViewProj  = glm::inverse(viewProj);

    // ---- Raw shaft pass: shade the generated cone mesh into a reduced-res HDR target.
    m_ShaftRawFBO->Bind();
    glViewport(0, 0, (GLsizei)tw, (GLsizei)th);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    // Keep only the far side of the closed cone: every covered pixel gets
    // exactly one fragment (also correct when the camera is inside the cone).
    glEnable(GL_CULL_FACE);
    glCullFace(GL_FRONT);
    glFrontFace(GL_CCW);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glDisable(GL_DITHER);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_GBuffer->GetDepthAttachment());

    const bool spotShadows = m_SpotShadowCount > 0;
    if (spotShadows)
        m_SpotShadowMap.Bind(1);
    const bool csmShadows = m_ShadowCaster.LightIndex >= 0 &&
                            m_ShadowCaster.ShadowMode > 0 &&
                            m_ShadowCaster.CascadeCount > 0;
    if (csmShadows)
        m_ShadowMap.Bind(2);

    m_ShaftShader->Bind();
    m_ShaftShader->SetMat4("u_View", viewMatrix);
    m_ShaftShader->SetMat4("u_Projection", projJittered);
    m_ShaftShader->SetInt("u_DepthTexture", 0);
    m_ShaftShader->SetInt("u_SpotMap", 1);
    m_ShaftShader->SetInt("u_CsmMap", 2);
    m_ShaftShader->SetVec3("u_CameraPosition", cameraPosition);
    m_ShaftShader->SetMat4("u_InvViewProj", invViewProj);
    m_ShaftShader->SetMat4("u_ViewMatrix", viewMatrix);
    m_ShaftShader->SetVec2("u_Resolution", glm::vec2((float)tw, (float)th));
    m_ShaftShader->SetFloat("u_Time", timeSeconds);

    if (spotShadows)
    {
        m_ShaftShader->SetMat4Array("u_SpotMatrices", m_SpotLightSpaceMatrix,
                                    (int)m_SpotShadowCount);
    }
    m_ShaftShader->SetInt("u_SpotCount", spotShadows ? (int)m_SpotShadowCount : 0);

    if (csmShadows)
    {
        m_ShaftShader->SetMat4Array("u_CsmMatrices",
                                    m_ShadowCaster.LightSpaceMatrices,
                                    m_ShadowCaster.CascadeCount);
        m_ShaftShader->SetFloatArray("u_CsmSplits",
                                     m_ShadowCaster.CascadeSplits,
                                     m_ShadowCaster.CascadeCount);
    }
    m_ShaftShader->SetInt("u_CsmCount",
                          csmShadows ? m_ShadowCaster.CascadeCount : 0);

    glBindVertexArray(m_ShaftVAO);

    for (const VolumetricLightShaftInstance& s : shafts)
    {
        const VolumetricLightShaftComponent& p = s.Params;

        const glm::vec3 dir = (glm::length(s.Direction) > 1e-6f)
                                  ? glm::normalize(s.Direction)
                                  : glm::vec3(0.0f, 0.0f, -1.0f);
        const glm::vec3 upRef = (std::abs(dir.y) > 0.99f)
                                    ? glm::vec3(1.0f, 0.0f, 0.0f)
                                    : glm::vec3(0.0f, 1.0f, 0.0f);
        const glm::vec3 right = glm::normalize(glm::cross(dir, upRef));
        const glm::vec3 up    = glm::normalize(glm::cross(right, dir));
        glm::mat4 rot(1.0f);
        rot[0] = glm::vec4(right, 0.0f);
        rot[1] = glm::vec4(up, 0.0f);
        rot[2] = glm::vec4(-dir, 0.0f);
        const glm::mat4 model = glm::translate(glm::mat4(1.0f), s.Position) * rot;

        const float innerAngle = glm::clamp(p.ConeInnerAngle, 0.05f, 89.0f);
        const float outerAngle = glm::clamp(p.ConeOuterAngle, innerAngle, 89.0f);
        const float tanOuter   = std::tan(glm::radians(outerAngle));
        const float tanInner   = std::tan(glm::radians(innerAngle));
        const float maxDist    = std::max(p.MaxDistance, 0.05f);

        m_ShaftShader->SetMat4("u_ShaftWorld", model);
        m_ShaftShader->SetFloat("u_MaxDistance", maxDist);
        m_ShaftShader->SetFloat("u_TanOuter", tanOuter);
        m_ShaftShader->SetFloat("u_TanInner", tanInner);

        m_ShaftShader->SetVec3("u_Apex", s.Position);
        m_ShaftShader->SetVec3("u_Axis", dir);
        m_ShaftShader->SetVec3("u_LightColor", s.LightColor);
        m_ShaftShader->SetFloat("u_LightIntensity", s.LightIntensity);

        m_ShaftShader->SetVec3("u_Tint", p.Tint);
        m_ShaftShader->SetVec3("u_EdgeTint", p.EdgeTint);
        m_ShaftShader->SetFloat("u_ColorGradientPower", p.ColorGradientPower);
        m_ShaftShader->SetFloat("u_Intensity", p.Intensity);
        m_ShaftShader->SetFloat("u_Scattering", p.Scattering);
        m_ShaftShader->SetFloat("u_Extinction", p.Extinction);
        m_ShaftShader->SetFloat("u_Anisotropy", glm::clamp(p.Anisotropy, -0.95f, 0.95f));
        m_ShaftShader->SetFloat("u_DualLobeWeight", glm::clamp(p.DualLobeWeight, 0.0f, 1.0f));
        m_ShaftShader->SetFloat("u_AmbientFloor", glm::max(p.AmbientFloor, 0.0f));
        m_ShaftShader->SetFloat("u_ConeEdgeSoftness", glm::clamp(p.ConeEdgeSoftness, 0.01f, 1.0f));
        m_ShaftShader->SetFloat("u_FresnelEdgeFade", glm::max(p.FresnelEdgeFade, 0.0f));
        m_ShaftShader->SetFloat("u_ApexFade", glm::clamp(p.ApexFade, 0.0f, 1.0f));
        m_ShaftShader->SetFloat("u_StartOffset", glm::clamp(p.StartOffset, 0.0f, maxDist));
        m_ShaftShader->SetFloat("u_DistanceFadeStart", glm::clamp(p.DistanceFadeStart, 0.0f, 1.0f));
        m_ShaftShader->SetFloat("u_DepthSoftness", glm::max(p.DepthSoftness, 1e-4f));
        m_ShaftShader->SetFloat("u_HeightFalloff", glm::max(p.HeightFalloff, 0.0f));
        m_ShaftShader->SetFloat("u_BaseHeight", p.BaseHeight);

        m_ShaftShader->SetInt("u_NoiseEnabled", p.NoiseEnabled ? 1 : 0);
        m_ShaftShader->SetFloat("u_NoiseScale", glm::max(p.NoiseScale, 0.0001f));
        m_ShaftShader->SetFloat("u_NoiseStrength", glm::clamp(p.NoiseStrength, 0.0f, 1.0f));
        m_ShaftShader->SetInt("u_NoiseOctaves", std::clamp(p.NoiseOctaves, 1, 6));
        m_ShaftShader->SetVec3("u_NoiseWind", p.NoiseWind);
        m_ShaftShader->SetFloat("u_NoiseContrast", glm::max(p.NoiseContrast, 0.0f));

        m_ShaftShader->SetInt("u_StepCount", std::clamp(p.StepCount, 4, 64));
        m_ShaftShader->SetInt("u_JitterMode",
                              p.JitterMode == VolumetricShaftJitterMode::IGN ? 1 : 0);
        m_ShaftShader->SetInt("u_MaxCascade", std::clamp(p.MaxCascade, 0, 4));
        m_ShaftShader->SetFloat("u_ShadowBias", glm::clamp(p.ShadowBias, 0.0f, 1.0f));

        m_ShaftShader->SetInt("u_SpotShadowSlot", s.SpotShadowSlot);
        m_ShaftShader->SetInt("u_SpotShadowMode", s.SpotShadowMode);
        m_ShaftShader->SetFloat("u_SpotShadowStrength", s.SpotShadowStrength);
        m_ShaftShader->SetFloat("u_SpotBiasMultiplier", s.SpotBiasMultiplier);

        glDrawElements(GL_TRIANGLES, m_ShaftIndexCount, GL_UNSIGNED_INT, nullptr);
    }

    glBindVertexArray(0);
    m_ShaftShader->Unbind();

    // The fullscreen temporal quad must not inherit the cone back-face culling.
    glDisable(GL_CULL_FACE);

    // ---- Temporal reprojection / neighbourhood clamp (half-res).
    const int readIndex  = m_ShaftHistoryIndex;
    const int writeIndex = 1 - readIndex;

    m_ShaftHistory[writeIndex]->Bind();
    glViewport(0, 0, (GLsizei)tw, (GLsizei)th);
    glDisable(GL_BLEND);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_ShaftRawFBO->GetColorAttachment(0));
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, m_ShaftHistory[readIndex]->GetColorAttachment(0));
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, m_GBuffer->GetDepthAttachment());

    m_ShaftTemporalShader->Bind();
    m_ShaftTemporalShader->SetInt("u_CurrentTexture", 0);
    m_ShaftTemporalShader->SetInt("u_HistoryTexture", 1);
    m_ShaftTemporalShader->SetInt("u_DepthTexture", 2);
    m_ShaftTemporalShader->SetMat4("u_CurrentInvViewProj", invViewProj);
    m_ShaftTemporalShader->SetMat4("u_PrevViewProj", m_PrevViewProj);
    m_ShaftTemporalShader->SetMat4("u_ViewMatrix", viewMatrix);
    m_ShaftTemporalShader->SetVec3("u_CameraPosition", cameraPosition);
    m_ShaftTemporalShader->SetInt("u_HistoryValid", m_ShaftHistoryValid ? 1 : 0);
    m_ShaftTemporalShader->SetFloat("u_TemporalBlend", m_ShaftTemporalBlend);
    m_ShaftTemporalShader->SetFloat("u_NeighborhoodClamp", m_ShaftNeighborhoodClamp);
    m_ShaftTemporalShader->SetVec2("u_TexelSize",
                                   glm::vec2(1.0f / (float)tw, 1.0f / (float)th));
    DrawFullscreenQuad();
    m_ShaftTemporalShader->Unbind();

    m_ShaftHistoryIndex = writeIndex;
    m_ShaftHistoryValid = true;

    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDisable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glEnable(GL_DITHER);
    glClearColor(prevClear[0], prevClear[1], prevClear[2], prevClear[3]);
    m_ShaftsReady = true;
}

void DeferredRenderer::CompositeVolumetricLightShafts(const glm::mat4& viewMatrix)
{
    if (!m_ShaftCompositeShader || !m_ShaftHistory[m_ShaftHistoryIndex])
        return;

    const uint32_t w = m_HDRFBO->GetWidth();
    const uint32_t h = m_HDRFBO->GetHeight();
    if (w == 0 || h == 0 || m_ShaftWidth == 0 || m_ShaftHeight == 0)
        return;

    m_HDRFBO->Bind();
    glViewport(0, 0, (GLsizei)w, (GLsizei)h);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_GBuffer->GetTexture(GBuffer::POSITION));
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D,
                    m_ShaftHistory[m_ShaftHistoryIndex]->GetColorAttachment(0));

    m_ShaftCompositeShader->Bind();
    m_ShaftCompositeShader->SetInt("u_PositionTexture", 0);
    m_ShaftCompositeShader->SetInt("u_ShaftTexture", 1);
    m_ShaftCompositeShader->SetMat4("u_ViewMatrix", viewMatrix);
    m_ShaftCompositeShader->SetVec2("u_ShaftSize",
                                    glm::vec2((float)m_ShaftWidth, (float)m_ShaftHeight));
    m_ShaftCompositeShader->SetFloat("u_DepthSigma", m_ShaftDepthSigma);
    DrawFullscreenQuad();
    m_ShaftCompositeShader->Unbind();

    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glDisable(GL_BLEND);
}

void DeferredRenderer::ApplySkyUniforms(Shader& shader, const SkyboxParams& skybox,
                                        float timeSeconds)
{
    const bool hasCubemap = skybox.CubemapPtr && skybox.CubemapPtr->GetID() != 0;
    shader.SetInt("u_HasEnvironment", (skybox.Procedural || hasCubemap) ? 1 : 0);
    shader.SetInt("u_ProceduralSky", skybox.Procedural ? 1 : 0);
    shader.SetFloat("u_SkyboxRotation", skybox.RotationRadians);
    shader.SetFloat("u_SkyboxBrightness", glm::max(skybox.Brightness, 0.0f));

    glm::vec3 sun = skybox.SunDirection;
    const float sunLen2 = glm::dot(sun, sun);
    sun = (sunLen2 > 1e-8f) ? sun / std::sqrt(sunLen2) : glm::vec3(0.0f, 1.0f, 0.0f);

    shader.SetVec3 ("u_SkySunDirection", sun);
    shader.SetVec3 ("u_SkyZenithColor",  skybox.ZenithColor);
    shader.SetVec3 ("u_SkyHorizonColor", skybox.HorizonColor);
    shader.SetVec3 ("u_SkyGroundColor",  skybox.GroundColor);
    shader.SetVec3 ("u_SkySunColor",     skybox.SunColor);
    shader.SetFloat("u_SkySunSize",      skybox.SunSize);
    shader.SetFloat("u_SkySunIntensity", skybox.SunIntensity);
    shader.SetFloat("u_SkySunGlow",      skybox.SunGlow);
    shader.SetFloat("u_SkyFalloff",      skybox.Falloff);
    shader.SetFloat("u_SkyCloudCoverage", skybox.CloudCoverage);
    shader.SetFloat("u_SkyCloudDensity",  skybox.CloudDensity);
    shader.SetFloat("u_SkyCloudScale",    skybox.CloudScale);
    shader.SetFloat("u_SkyCloudSpeed",    skybox.CloudSpeed);
    shader.SetFloat("u_SkyTime",          timeSeconds);
}

void DeferredRenderer::EnsureSSRTargets(uint32_t width, uint32_t height)
{
    if (width == 0 || height == 0)
        return;

    if (!m_SSRFBO)
    {
        m_SSRFBO = std::make_unique<Framebuffer>(width, height);
        m_SSRFBO->Bind();
        m_SSRFBO->AttachColorTexture(GL_RGBA16F, GL_RGBA, GL_FLOAT, 0);
        m_SSRFBO->CheckStatus();
        m_SSRFBO->Unbind();
    }
    else if (m_SSRFBO->GetWidth() != width || m_SSRFBO->GetHeight() != height)
    {
        m_SSRFBO->Resize(width, height);
    }
}

void DeferredRenderer::SSRPass(const glm::vec3& cameraPosition,
                               const glm::mat4& viewMatrix,
                               const glm::mat4& projectionJittered,
                               const glm::mat4& viewProj,
                               uint32_t width, uint32_t height,
                               const PostProcessSettings& post)
{
    if (width == 0 || height == 0 || !m_SSRShader)
        return;

    EnsureSSRTargets(width, height);
    if (!m_SSRFBO)
        return;

    glBindTexture(GL_TEXTURE_2D, m_SSRFBO->GetColorAttachment(0));
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glBindTexture(GL_TEXTURE_2D, 0);

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);

    // Snapshot the lit opaque scene: the SSR pass reads it while writing
    // the final HDR buffer.
    glBindFramebuffer(GL_READ_FRAMEBUFFER, m_HDRFBO->GetFramebufferID());
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_SSRFBO->GetFramebufferID());
    glBlitFramebuffer(0, 0, (GLint)width, (GLint)height,
                      0, 0, (GLint)width, (GLint)height,
                      GL_COLOR_BUFFER_BIT, GL_NEAREST);

    m_HDRFBO->Bind();
    glViewport(0, 0, (GLsizei)width, (GLsizei)height);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_GBuffer->GetTexture(GBuffer::POSITION));
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, m_GBuffer->GetTexture(GBuffer::NORMAL));
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, m_GBuffer->GetTexture(GBuffer::MATERIAL));
    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D, m_SSRFBO->GetColorAttachment(0));

    m_SSRShader->Bind();
    m_SSRShader->SetInt  ("u_SceneColor",      3);
    m_SSRShader->SetInt  ("u_PositionTexture", 0);
    m_SSRShader->SetInt  ("u_NormalTexture",   1);
    m_SSRShader->SetInt  ("u_MaterialTexture", 2);
    m_SSRShader->SetVec3 ("u_CameraPosition",  cameraPosition);
    m_SSRShader->SetMat4 ("u_ViewMatrix",      viewMatrix);
    m_SSRShader->SetMat4 ("u_ProjectionMatrix", projectionJittered);
    m_SSRShader->SetMat4 ("u_ViewProj",        viewProj);
    m_SSRShader->SetVec2 ("u_Resolution",
                          glm::vec2((float)width, (float)height));
    m_SSRShader->SetInt  ("u_SSRSteps",
                          std::clamp(post.SSRSteps, 8, 128));
    m_SSRShader->SetFloat("u_SSRMaxDistance",
                          glm::max(post.SSRMaxDistance, 0.01f));
    m_SSRShader->SetFloat("u_SSRThickness",
                          glm::max(post.SSRThickness, 0.001f));
    m_SSRShader->SetFloat("u_SSRIntensity",
                          glm::max(post.SSRIntensity, 0.0f));
    m_SSRShader->SetFloat("u_SSRMaxRoughness",
                          std::clamp(post.SSRMaxRoughness, 0.05f, 1.0f));

    DrawFullscreenQuad();
    m_SSRShader->Unbind();

    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);
    m_HDRFBO->Unbind();
}

void DeferredRenderer::EnsureDecalTargets(uint32_t width, uint32_t height)
{
    if (width == 0 || height == 0)
        return;

    if (!m_DecalCopyFBO)
    {
        m_DecalCopyFBO = std::make_unique<Framebuffer>(width, height);
        m_DecalCopyFBO->Bind();
        m_DecalCopyFBO->AttachColorTexture(GL_RGBA16F, GL_RGBA, GL_FLOAT, 0);
        m_DecalCopyFBO->AttachColorTexture(GL_RGBA16F, GL_RGBA, GL_FLOAT, 1);
        m_DecalCopyFBO->AttachColorTexture(GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 2);
        m_DecalCopyFBO->AttachColorTexture(GL_RGBA16F, GL_RGBA, GL_FLOAT, 3);
        m_DecalCopyFBO->CheckStatus();
        m_DecalCopyFBO->Unbind();
    }
    else if (m_DecalCopyFBO->GetWidth() != width ||
             m_DecalCopyFBO->GetHeight() != height)
    {
        m_DecalCopyFBO->Resize(width, height);
    }
}

void DeferredRenderer::DecalPass(const FrameRenderData& frame,
                                 const glm::mat4& viewMatrix,
                                 const glm::mat4& projectionMatrix)
{
    (void)viewMatrix;
    (void)projectionMatrix;

    if (frame.Decals.empty() || !m_DecalShader)
        return;

    const uint32_t width  = m_GBuffer->GetWidth();
    const uint32_t height = m_GBuffer->GetHeight();
    if (width == 0 || height == 0)
        return;

    EnsureDecalTargets(width, height);
    if (!m_DecalCopyFBO)
        return;

    // Copy position / normal / albedo / material to the snapshot FBO.
    glBindFramebuffer(GL_READ_FRAMEBUFFER, m_GBuffer->GetFramebufferID());
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_DecalCopyFBO->GetFramebufferID());
    for (int i = 0; i < 4; ++i)
    {
        glReadBuffer(GL_COLOR_ATTACHMENT0 + i);
        glDrawBuffer(GL_COLOR_ATTACHMENT0 + i);
        glBlitFramebuffer(0, 0, (GLint)width, (GLint)height,
                          0, 0, (GLint)width, (GLint)height,
                          GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }
    glReadBuffer(GL_COLOR_ATTACHMENT0);

    // Draw into the real G-buffer but only touch normal/albedo/material:
    // positions and velocity stay valid for SSR / TAA.
    m_GBuffer->Bind();
    glViewport(0, 0, (GLsizei)width, (GLsizei)height);
    const GLenum drawBuffers[5] = {
        GL_NONE, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2,
        GL_COLOR_ATTACHMENT3, GL_NONE
    };
    glDrawBuffers(5, drawBuffers);

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_DecalCopyFBO->GetColorAttachment(0));
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, m_DecalCopyFBO->GetColorAttachment(1));
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, m_DecalCopyFBO->GetColorAttachment(2));
    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D, m_DecalCopyFBO->GetColorAttachment(3));

    m_DecalShader->Bind();
    m_DecalShader->SetInt("u_PositionTexture", 0);
    m_DecalShader->SetInt("u_NormalTexture",   1);
    m_DecalShader->SetInt("u_AlbedoTexture",   2);
    m_DecalShader->SetInt("u_MaterialTexture", 3);

    for (const DecalInstance& d : frame.Decals)
    {
        TextureHandle albedoHandle = kInvalidTextureHandle;
        TextureHandle normalHandle = kInvalidTextureHandle;
        if (!d.AlbedoTexture.empty())
            albedoHandle = AssetRegistry::Get().GetTextureHandle(d.AlbedoTexture, true);
        if (!d.NormalTexture.empty())
            normalHandle = AssetRegistry::Get().GetTextureHandle(d.NormalTexture, false);

        m_DecalShader->SetMat4("u_Model",    d.Model);
        m_DecalShader->SetMat4("u_InvModel", d.InvModel);
        m_DecalShader->SetVec4("u_DecalColor",  d.Color);
        m_DecalShader->SetVec4("u_DecalParams", d.Params);
        m_DecalShader->SetUInt("u_DecalAlbedoLo",
                               (uint32_t)(albedoHandle & 0xffffffffull));
        m_DecalShader->SetUInt("u_DecalAlbedoHi",
                               (uint32_t)(albedoHandle >> 32));
        m_DecalShader->SetUInt("u_DecalNormalLo",
                               (uint32_t)(normalHandle & 0xffffffffull));
        m_DecalShader->SetUInt("u_DecalNormalHi",
                               (uint32_t)(normalHandle >> 32));

        DrawFullscreenQuad();
    }

    m_DecalShader->Unbind();

    // Restore the G-buffer's draw buffers for the next geometry pass.
    const GLenum allBuffers[5] = {
        GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2,
        GL_COLOR_ATTACHMENT3, GL_COLOR_ATTACHMENT4
    };
    glDrawBuffers(5, allBuffers);

    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);

    m_GBuffer->Unbind();
}

}
