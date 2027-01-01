#pragma once

#include <cstdint>
#include <memory>
#include <vector>
#include <array>
#include <glm/glm.hpp>

#include <glad/glad.h>

#include "Renderer/Cubemap.h"
#include "Renderer/DrawCommand.h"
#include "Renderer/Framebuffer.h"
#include "Renderer/GBuffer.h"
#include "Renderer/GPULight.h"
#include "Renderer/InstanceBuffer.h"
#include "Renderer/MaterialLibrary.h"
#include "Renderer/MeshLibrary.h"
#include "Renderer/Shader.h"
#include "Renderer/ShadowMap.h"
#include "Renderer/ShadowCubemap.h"
#include "Renderer/LightingSettings.h"
#include "Renderer/ParticleGPU.h"

#include "ECS/Components/VolumetricLightShaftComponent.h"

namespace Binax {

// CPU -> renderer description of one active volumetric light shaft.
struct VolumetricLightShaftInstance
{
    VolumetricLightShaftComponent Params;
    glm::vec3 Position{ 0.0f };
    glm::vec3 Direction{ 0.0f, 0.0f, -1.0f };
    glm::vec3 LightColor{ 1.0f };
    float     LightIntensity = 1.0f;
    int       SpotShadowSlot = -1;
    int       SpotShadowMode = 0;
    float     SpotShadowStrength = 1.0f;
    float     SpotBiasMultiplier = 1.0f;
};

}

#include "ECS/Systems/RenderSystem.h"

namespace Binax {

struct SkyboxParams
{
    const Cubemap* CubemapPtr = nullptr;
    float RotationRadians     = 0.0f;
    float Brightness          = 1.0f;

    // Procedural analytic sky (ignores the cubemap). When true the sky is
    // evaluated analytically for background, ambient and reflection lookup.
    bool      Procedural      = false;
    glm::vec3 SunDirection{ 0.35f, 0.55f, -0.75f };
    glm::vec3 ZenithColor{ 0.10f, 0.26f, 0.58f };
    glm::vec3 HorizonColor{ 0.72f, 0.82f, 0.93f };
    glm::vec3 GroundColor{ 0.16f, 0.14f, 0.12f };
    glm::vec3 SunColor{ 1.0f, 0.93f, 0.78f };
    float SunSize      = 1.5f;
    float SunIntensity = 20.0f;
    float SunGlow      = 0.6f;
    float Falloff      = 3.0f;
    float CloudCoverage = 0.35f;
    float CloudDensity  = 1.0f;
    float CloudScale    = 1.0f;
    float CloudSpeed    = 0.02f;
};

struct FXAAParams
{
    bool  Enabled            = false;
    float EdgeThreshold      = 0.063f;
    float EdgeThresholdMin   = 0.0312f;
    float SubpixelBlending   = 1.0f;
};

struct TAAParams
{
    bool  Enabled       = true;
    float HistoryWeight = 0.9f;
};

struct PostProcessSettings
{
    bool  Enabled  = false;
    float Exposure = 1.0f;

    int TonemapMode = 0;

    float Contrast    = 1.0f;
    float Saturation  = 1.0f;
    float Temperature = 0.0f;
    float Tint        = 0.0f;
    glm::vec3 Lift{ 0.0f };
    glm::vec3 Gamma{ 1.0f };
    glm::vec3 Gain{ 1.0f };

    bool  BloomEnabled   = false;
    float BloomThreshold = 1.0f;
    float BloomIntensity = 0.15f;

        
    bool  SSAOEnabled   = true;
    float SSAORadius    = 0.5f;
    float SSAOIntensity = 1.0f;
    float SSAOBias      = 0.025f;
    float SSAOPower     = 1.5f;
    int   SSAOSamples   = 16;

    bool  SSREnabled      = true;
    float SSRMaxDistance  = 30.0f;
    float SSRThickness    = 0.35f;
    float SSRIntensity    = 1.0f;
    int   SSRSteps        = 32;
    float SSRMaxRoughness = 0.5f;

    bool  ContactShadowsEnabled   = true;
    float ContactShadowsDistance  = 0.6f;
    float ContactShadowsThickness = 0.06f;
    int   ContactShadowsSteps     = 16;
    float ContactShadowsStrength  = 1.0f;

        
    bool      VolumetricFogEnabled        = false;
    glm::vec3 VolumetricFogColor          {1.0f, 0.95f, 0.85f};
    float     VolumetricFogIntensity      = 1.0f;
    float     VolumetricFogDensity        = 0.02f;
    float     VolumetricFogMinHeight      = -100.0f;
    float     VolumetricFogMaxHeight      =  100.0f;
    float     VolumetricFogDistance       =  100.0f;
    int       VolumetricFogSteps          =  64;
    int       VolumetricFogBlurIterations =  2;
    float     VolumetricFogScattering     =  0.5f;
        
    bool      VolumetricFogNoiseEnabled   = false;
    float     VolumetricFogNoiseSpeed     = 0.5f;
    float     VolumetricFogNoiseScale     = 0.1f;
    float     VolumetricFogNoiseIntensity = 0.8f;

    bool  MotionBlurEnabled  = false;
    float MotionBlurStrength = 0.5f;
    int   MotionBlurSamples  = 8;

    bool  LensDistortionEnabled = false;
    float LensDistortion        = 0.0f;

    bool  ChromaticAberrationEnabled = false;
    float ChromaticAberration        = 0.0f;

    bool  VignetteEnabled    = false;
    float VignetteIntensity  = 0.35f;
    float VignetteSmoothness = 0.5f;

    bool  FilmGrainEnabled   = false;
    float FilmGrainIntensity = 0.08f;

    bool  FogEnabled = false;
    int   FogMode    = 1;
    glm::vec3 FogColor{ 0.62f, 0.70f, 0.80f };
    float FogDensity = 0.04f;
    float FogStart   = 5.0f;
    float FogEnd = 60.0f;

    
    glm::vec3 AmbientColor{0.0f};
    float AmbientIntensity = 1.0f;
};

struct FrameStats
{
    uint32_t DrawCalls = 0;
    uint32_t Vertices  = 0;
    uint32_t Triangles = 0;

    uint32_t VisibleInstances = 0;
    bool     GpuCulling       = false;

    uint32_t TaaFrameIndex = 0;
    bool     TaaActive     = false;

    bool     PostFXActive  = false;

    uint32_t ParticleEmitters = 0;
    uint32_t ParticleCapacity = 0;
    uint32_t ParticlesSpawned = 0;
};

class DeferredRenderer
{
public:
    DeferredRenderer(uint32_t width, uint32_t height);
    ~DeferredRenderer();

    void Resize(uint32_t width, uint32_t height);
    void ClearGBuffer();

    void GeometryPass(FrameRenderData& frame,
                      const glm::mat4& viewMatrix,
                      const glm::mat4& projectionMatrix);

    void LightingPass(const std::vector<GPULight>& lights,
                      const glm::vec3& cameraPosition,
                      const glm::mat4& viewMatrix,
                      const glm::mat4& projectionMatrix,
                      const SkyboxParams& skybox = {},
                      uint32_t targetFBO = 0,
                      uint32_t width = 0,
                      uint32_t height = 0,
                      const FXAAParams& fxaa = {},
                      const TAAParams& taa = {},
                      const PostProcessSettings& post = {},
                      float timeSeconds = 0.0f,
                      const FrameRenderData& frameData = {},
                      const ParticleFrameData& particles = {});

    const GBuffer& GetGBuffer() const { return *m_GBuffer; }
    const FrameStats& GetFrameStats() const { return m_FrameStats; }
    void ResetFrameStats() { m_FrameStats = {}; }

    void SetFrustumCullingEnabled(bool enabled) { m_FrustumCullingEnabled = enabled; }
    bool IsFrustumCullingEnabled() const { return m_FrustumCullingEnabled; }
    bool IsFrustumCullingAvailable() const { return m_CullShader != nullptr; }

    // Previous-frame depth pyramid (HZB) occlusion culling, done in the same
    // compute pass as frustum culling.
    void SetOcclusionCullingEnabled(bool enabled)
    {
        m_OcclusionCullingEnabled = enabled;
        if (!enabled) m_HzbValid = false;
    }
    bool IsOcclusionCullingEnabled() const { return m_OcclusionCullingEnabled; }
    bool IsOcclusionCullingAvailable() const { return m_HzbShader != nullptr; }
    void ResetOcclusionHistory() { m_HasPrevDepth = false; m_HzbValid = false; }

        void ResetTAAHistory()
    {
        
        
        
        m_TAAHistoryValid = false;
        m_HasPrevViewProj = false;
        m_PrevJitter      = glm::vec2(0.0f);
        m_TaaFrameIndex   = 0;
        m_ShaftHistoryValid = false;
        m_HasPrevDepth      = false;
        m_HzbValid          = false;
    }

    void SetTAAEnabled(bool enabled)
    {
        if (m_TAAEnabled == enabled)
            return;
        m_TAAEnabled      = enabled;
        m_TAAHistoryValid = false;
        m_HasPrevViewProj = false;
        m_ShaftHistoryValid = false;
        m_HasPrevDepth = false;
        m_HzbValid = false;
    }
    bool IsTAAEnabled() const { return m_TAAEnabled; }
    void ReloadShaders();
    void SetAmbientLight(const glm::vec3 &color, float intensity)
    {
        m_LastAmbientColor = glm::max(color, glm::vec3(0.0f));
        m_LastAmbientIntensity = glm::max(intensity, 0.0f);
    }

    void RenderWireframeOverlay(const FrameRenderData &frame,
                                const glm::mat4 &viewMatrix,
                                const glm::mat4 &projectionMatrix,
                                uint32_t targetFBO,
                                uint32_t width,
                                uint32_t height,
                                const glm::vec3 &wireColor,
                                float opacity);

    void RenderOutlinePass(const FrameRenderData& frame,
                           const std::vector<entt::entity>& selectedEntities,
                           const glm::mat4& viewMatrix,
                           const glm::mat4& projectionMatrix,
                           uint32_t width, uint32_t height);

    void RenderShadowPass(FrameRenderData& frame,
                          const glm::mat4& camView,
                          const glm::mat4& camProj,
                          std::vector<GPULight>& lights,
                          const ShadowSettings& settings);
    // Cone-mesh volumetric light shafts for Spot Lights.
    // Call after GeometryPass/RenderOutlinePass and before LightingPass:
    // renders the shafts into an offscreen buffer, LightingPass composites it
    // into the HDR target before TAA/tonemapping.
    void RenderVolumetricLightShafts(const FrameRenderData& frame,
                                     const std::vector<VolumetricLightShaftInstance>& shafts,
                                     const glm::vec3& cameraPosition,
                                     const glm::mat4& viewMatrix,
                                     const glm::mat4& projectionMatrix,
                                     float timeSeconds);
    void ForwardTransparentPass(const FrameRenderData& frame,
                                const glm::vec3& cameraPosition,
                                const glm::mat4& viewMatrix,
                                const glm::mat4& projectionMatrix,
                                const std::vector<GPULight>& lights,
                                const SkyboxParams& skybox = {},
                                float timeSeconds = 0.0f);
    // Box-projected deferred decals. Call after GeometryPass and before
    // LightingPass: modifies the opaque G-buffer (normal/albedo/material).
    void DecalPass(const FrameRenderData& frame,
                   const glm::mat4& viewMatrix,
                   const glm::mat4& projectionMatrix);
    void BakeReflectionProbe(uint32_t probeIdx,
                             const glm::vec3& probePos,
                             const glm::vec3& probeExtents,
                             const FrameRenderData& frame,
                             const std::vector<GPULight>& lights,
                             const SkyboxParams& skybox,
                             bool reflectSkybox);

private:
    static constexpr uint32_t kCullGroupSize = 64;
    static constexpr uint32_t kBloomMipCount = 5;

    std::unique_ptr<GBuffer>     m_GBuffer;
    std::unique_ptr<Shader>      m_GeometryShader;
    std::unique_ptr<Shader>      m_LightingShader;
    std::unique_ptr<Shader>      m_FXAAShader;
    std::unique_ptr<Shader>      m_TAAShader;
    std::unique_ptr<Shader>      m_TonemapShader;
    std::unique_ptr<Shader>      m_CullShader;
    std::unique_ptr<Shader>      m_MotionBlurShader;
    std::unique_ptr<Shader>      m_LensFlareShader;
    std::unique_ptr<Shader>      m_BloomDownShader;
    std::unique_ptr<Shader>      m_BloomUpShader;
    std::unique_ptr<Shader>      m_OutlineShader;

    std::unique_ptr<Framebuffer> m_HDRFBO;
    std::unique_ptr<Framebuffer> m_LDRFBO;
    std::unique_ptr<Framebuffer> m_PostFBO;

    std::unique_ptr<Framebuffer> m_BloomMips[kBloomMipCount];

    std::unique_ptr<Framebuffer> m_TAAHistory[2];
    std::unique_ptr<Framebuffer> m_OutlineFBO;
    bool                         m_HasOutline = false;

    int  m_TAAHistoryIndex = 0;
    bool m_TAAHistoryValid = false;
    uint32_t m_TaaFrameIndex = 0;

    glm::vec2 m_Jitter{ 0.0f, 0.0f };
    glm::vec2 m_PrevJitter{ 0.0f, 0.0f };
    glm::mat4 m_PrevViewProj{ 1.0f };
    bool      m_HasPrevViewProj = false;
    // The exact jittered projection used to write this frame's G-Buffer depth.
    // Overlays that depth-test against it must reuse this matrix, not rebuild
    // a projection from mutable jitter state.
    glm::mat4 m_GeometryProjection{ 1.0f };
    bool      m_HasGeometryProjection = false;

    MeshHandle m_QuadHandle = kInvalidMesh;

    uint32_t m_DrawIndirectSSBO = 0;
    uint32_t m_BonesDummySSBO   = 0;
    uint32_t m_DrawCapacity     = 0;
    uint32_t m_GroupDataSSBO    = 0;
    uint32_t m_VisibleInstanceSSBO = 0;
    uint32_t m_VisibleInstanceCapacity = 0;
    uint32_t m_InstanceLodSSBO = 0;
    uint32_t m_InstanceLodCapacity = 0;
    uint32_t m_LodChainSSBO = 0;
    uint32_t m_LodChainCapacity = 0;

    uint32_t m_DrawStateSSBO = 0;
    GLsync   m_CullFence     = nullptr;

    struct CullStats
    {
        uint32_t Draws             = 0;
        uint32_t Vertices          = 0;
        uint32_t Indices           = 0;
        uint32_t VisibleInstances  = 0;
    };
    CullStats m_LastCullStats;

    bool m_FrustumCullingEnabled = true;
    bool m_TAAEnabled            = true;

    FrameStats m_FrameStats;

    
    std::unique_ptr<Shader> m_ShadowDepthShader;
    std::unique_ptr<Shader> m_ShadowDepthPointShader;

    ShadowMap     m_ShadowMap;         
    ShadowMap     m_SpotShadowMap;     
    ShadowCubemap m_PointShadowMap;    

    glm::mat4 m_SpotLightSpaceMatrix[kMaxSpotShadows]{};
    float     m_PointShadowNear[kMaxPointShadows]{};
    float     m_PointShadowFar [kMaxPointShadows]{};
    uint32_t  m_SpotShadowCount  = 0;
    uint32_t  m_PointShadowCount = 0;

    uint32_t m_ShadowIndirectSSBO     = 0;
    uint32_t m_ShadowIndirectCapacity = 0;

    struct ShadowCasterInfo
    {
        int   LightIndex = -1;
        int   ShadowMode = 0;
        int   CascadeCount = 0;
        float ShadowStrength = 1.0f;
        float BiasMultiplier = 1.0f;
        float MaxShadowDistance = 0.0f;
        float FadeOutDistance = 0.0f;
        float DepthBias = 0.0f;
        float NormalBias = 0.0f;
        float ShadowSoftness = 1.0f;
        glm::mat4 LightSpaceMatrices[4]{};
        float CascadeSplits[4]{};
    };
    ShadowCasterInfo m_ShadowCaster;

    
    void InitShaders();
    void InitCullResources();
    void EnsureQuad();
    void EnsureDrawBuffers(uint32_t drawCount);
    void EnsureLodBuffers(const FrameRenderData& frame);
    void EnsureParticleResources(uint32_t emitterCount, uint32_t totalParticles);
    void EnsureParticleDepthCopy(uint32_t width, uint32_t height);
    void RenderParticles(const ParticleFrameData& particles,
                         const glm::vec3& cameraPosition,
                         const glm::mat4& viewMatrix,
                         const glm::mat4& projectionMatrix,
                         float timeSeconds);
    void DrawFullscreenQuad();
    void BindBonePalette();

    void EnsurePostTargets(uint32_t width, uint32_t height);

    void UpdateJitter(uint32_t width, uint32_t height);
    glm::mat4 JitteredProjection(const glm::mat4& projection) const;

    void ApplyTAA(uint32_t width, uint32_t height,
                  const glm::vec3& cameraPosition,
                  const glm::mat4& viewProj,
                  const glm::mat4& invViewProj,
                  const TAAParams& params,
                  uint32_t& outSourceTexture);

    uint32_t ApplyMotionBlur(uint32_t sourceTexture,
                             uint32_t width, uint32_t height,
                             const PostProcessSettings& params,
                             float nearPlane, float farPlane);

    // Adds screen-space lens flares for the active lights into an existing
    // HDR colour target.  Drawn after TAA/motion blur and before bloom.
    void RenderLensFlares(uint32_t targetFBO,
                          uint32_t width, uint32_t height,
                          const std::vector<GPULight>& lights,
                          const glm::vec3& cameraPosition,
                          const glm::mat4& viewMatrix,
                          const glm::mat4& projectionMatrix);

    void BuildBloom(uint32_t sourceTexture,
                    uint32_t width, uint32_t height,
                    const PostProcessSettings& params);

    void ApplyTonemap(uint32_t sourceTexture, uint32_t targetFBO,
                      uint32_t width, uint32_t height,
                      const PostProcessSettings& params,
                      uint32_t bloomTexture,
                      float timeSeconds);

    void PrepareCullPass(const glm::mat4& viewMatrix,
                         const glm::mat4& projectionMatrix,
                         uint32_t groupCount,
                         uint32_t lodChainCount,
                         uint32_t maxDraws);

    void PollCullStats();

    void ApplyFXAA(uint32_t sourceTexture,
                   uint32_t targetFBO,
                   uint32_t width, uint32_t height,
                   const FXAAParams& params);

    
    void EnsureShadowMap(uint32_t size, uint32_t layers);
    void EnsureSpotShadowMap(uint32_t size);
    void EnsurePointShadowMap(uint32_t size);
    void EnsureShadowDrawBuffers(uint32_t drawCount);

    void RenderSpotShadow (const GPULight& light, int slot,
                           FrameRenderData& frame,
                           const ShadowSettings& settings);
    void RenderPointShadow(const GPULight& light, int slot,
                           FrameRenderData& frame,
                           const ShadowSettings& settings);

    void ComputeCascades(const glm::mat4& camView,
                         float nearPlane, float farPlane,
                         float fovY, float aspect,
                         const glm::vec3& lightDir,
                         const ShadowSettings& settings,
                         int cascadeCount,
                         float* splits,
                         glm::mat4* outMatrices);
    std::unique_ptr<Shader> m_ForwardShader;
        std::unique_ptr<Shader>      m_SSAOShader;
    std::unique_ptr<Shader>      m_SSAOBlurShader;
    std::unique_ptr<Framebuffer> m_SSAOFBO;
    std::unique_ptr<Framebuffer> m_SSAOBlurFBO;
    bool                         m_HasSSAO = false;
    std::array<glm::vec3, 32>    m_SSAOKernel{};
    void GenerateSSAOKernel();
    void EnsureSSAOTargets(uint32_t width, uint32_t height);
    void SSAOPass(const glm::mat4& viewMatrix,
                  const glm::mat4& projectionMatrix,
                  const PostProcessSettings& post);

    
    std::unique_ptr<Shader>      m_VolumetricFogShader;
    std::unique_ptr<Shader>      m_VolumetricFogBlurShader;
    std::unique_ptr<Shader>      m_VolumetricFogCompositeShader;
    std::unique_ptr<Framebuffer> m_VolumetricFogFBO[2];

    void EnsureVolumetricFogTargets(uint32_t width, uint32_t height);
    void VolumetricFogPass(const glm::mat4& viewMatrix,
                           const glm::mat4& projectionMatrix,
                           const glm::vec3& cameraPosition,
                           const std::vector<GPULight>& lights,
                           const PostProcessSettings& post,
                           float timeSeconds);
    std::unique_ptr<Shader> m_ProbeSkyboxShader;
    std::unique_ptr<Shader> m_WireframeShader;
    std::unique_ptr<Shader> m_SSRShader;
    std::unique_ptr<Shader> m_DecalShader;
    std::unique_ptr<Framebuffer> m_SSRFBO;
    std::unique_ptr<Framebuffer> m_DecalCopyFBO;
    glm::vec3 m_LastAmbientColor{0.0f};
    float m_LastAmbientIntensity = 1.0f;

    void ApplySkyUniforms(Shader& shader, const SkyboxParams& skybox,
                          float timeSeconds);
    void EnsureSSRTargets(uint32_t width, uint32_t height);
    void SSRPass(const glm::vec3& cameraPosition,
                 const glm::mat4& viewMatrix,
                 const glm::mat4& projectionJittered,
                 const glm::mat4& viewProj,
                 uint32_t width, uint32_t height,
                 const PostProcessSettings& post);
    void EnsureDecalTargets(uint32_t width, uint32_t height);

    // ---- Volumetric light shafts (cone mesh + half-res temporal pipeline) ----
    std::unique_ptr<Shader> m_ShaftShader;
    std::unique_ptr<Shader> m_ShaftTemporalShader;
    std::unique_ptr<Shader> m_ShaftCompositeShader;
    std::unique_ptr<Framebuffer> m_ShaftRawFBO;
    std::unique_ptr<Framebuffer> m_ShaftHistory[2];
    uint32_t m_ShaftWidth  = 0;
    uint32_t m_ShaftHeight = 0;
    int      m_ShaftHistoryIndex = 0;
    bool     m_ShaftHistoryValid = false;
    bool     m_ShaftsReady = false;
    float    m_ShaftDepthSigma = 0.1f;
    float    m_ShaftTemporalBlend = 0.9f;
    float    m_ShaftNeighborhoodClamp = 1.25f;

    GLuint   m_ShaftVAO = 0;
    GLuint   m_ShaftVBO = 0;
    GLuint   m_ShaftEBO = 0;
    GLsizei  m_ShaftIndexCount = 0;

    void EnsureShaftMesh();
    void EnsureShaftTargets(uint32_t width, uint32_t height);
    void CompositeVolumetricLightShafts(const glm::mat4& viewMatrix);

    // ---- GPU occlusion culling (hierarchical Z-buffer from previous frame) ----
    std::unique_ptr<Shader> m_HzbShader;
    std::vector<std::unique_ptr<Framebuffer>> m_HzbMips;   // [0] = full-res copy
    uint32_t m_HzbWidth  = 0;
    uint32_t m_HzbHeight = 0;
    bool m_HzbValid = false;
    bool m_HasPrevDepth = false;
    bool m_OcclusionCullingEnabled = true;

    void EnsureHzbTargets(uint32_t width, uint32_t height);
    void BuildHzb();

    // ---- GPU particles: emit compute -> simulate/cull compute -> indirect billboards ----
    std::unique_ptr<Shader> m_ParticleEmitShader;
    std::unique_ptr<Shader> m_ParticleSimShader;
    std::unique_ptr<Shader> m_ParticleShader;

    GLuint m_ParticleSSBO = 0;
    GLuint m_ParticleEmitterSSBO = 0;
    GLuint m_ParticleVisibleSSBO = 0;
    GLuint m_ParticleIndirectSSBO = 0;
    GLuint m_ParticleVAO = 0;
    GLuint m_ParticleDepthCopyTex = 0;
    GLuint m_ParticleDepthCopyFBO = 0;
    uint32_t m_ParticleCapacity = 0;
    uint32_t m_ParticleEmitterCapacity = 0;
    uint32_t m_ParticleDepthCopyWidth = 0;
    uint32_t m_ParticleDepthCopyHeight = 0;
    uint64_t m_ParticleLayoutHash = 0;
    bool m_ParticleLayoutValid = false;
};

}
