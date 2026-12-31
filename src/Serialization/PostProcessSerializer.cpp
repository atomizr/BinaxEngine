#include "PostProcessSerializer.h"
#include "Serialization/JsonHelpers.h"
#include "ECS/Components/PostProcessComponent.h"
#include "ECS/Components/NameComponent.h"
#include "ECS/Components/SystemEntityTag.h"
#include "ECS/Components/Transform.h"
#include "Utils/Log.h"
#include "Utils/Paths.h"

#include <nlohmann/json.hpp>
#include <filesystem>
#include <fstream>

namespace Binax
{

using namespace Serialization::Json;

namespace
{

PostProcessComponent* FindSettings(entt::registry& registry)
{
    auto view = registry.view<PostProcessComponent>();
    for (auto entity : view)
        return &view.get<PostProcessComponent>(entity);
    return nullptr;
}



PostProcessComponent* EnsureSettings(entt::registry& registry)
{
    if (auto* existing = FindSettings(registry))
        return existing;

    auto entity = registry.create();
    registry.emplace<NameComponent>(entity, "PostProcessingCfg");
    registry.emplace<Transform>(entity);
    registry.emplace<SystemEntityTag>(entity);
    return &registry.emplace<PostProcessComponent>(entity);
}

} 

bool PostProcessSerializer::Save(entt::registry& registry, const std::string& filepath)
{
    const PostProcessComponent* c = FindSettings(registry);
    if (!c)
    {
        BINAX_LOG_WARN("PostProcessing: no config component to save");
        return false;
    }

    nlohmann::json j;
    j["format"] = "bxcfg";
    j["version"] = kVersion;

    j["enabled"]  = c->Enabled;
    j["exposure"] = c->Exposure;
    j["tonemap"]  = static_cast<int>(c->Tonemap);

    
    j["contrast"]    = c->Contrast;
    j["saturation"]  = c->Saturation;
    j["temperature"] = c->Temperature;
    j["tint"]        = c->Tint;
    SetVec3(j, "lift",  c->Lift);
    SetVec3(j, "gamma", c->Gamma);
    SetVec3(j, "gain",  c->Gain);

    
    j["bloomEnabled"]   = c->BloomEnabled;
    j["bloomThreshold"] = c->BloomThreshold;
    j["bloomIntensity"] = c->BloomIntensity;

    j["ssaoEnabled"]   = c->SSAOEnabled;
    j["ssaoRadius"]    = c->SSAORadius;
    j["ssaoIntensity"] = c->SSAOIntensity;
    j["ssaoBias"]      = c->SSAOBias;
    j["ssaoPower"]     = c->SSAOPower;
    j["ssaoSamples"]   = c->SSAOSamples;

    j["ssrEnabled"]      = c->SSREnabled;
    j["ssrMaxDistance"]  = c->SSRMaxDistance;
    j["ssrThickness"]    = c->SSRThickness;
    j["ssrIntensity"]    = c->SSRIntensity;
    j["ssrSteps"]        = c->SSRSteps;
    j["ssrMaxRoughness"] = c->SSRMaxRoughness;

    j["contactShadowsEnabled"]   = c->ContactShadowsEnabled;
    j["contactShadowsDistance"]  = c->ContactShadowsDistance;
    j["contactShadowsThickness"] = c->ContactShadowsThickness;
    j["contactShadowsSteps"]     = c->ContactShadowsSteps;
    j["contactShadowsStrength"]  = c->ContactShadowsStrength;

        
    j["volFogEnabled"]        = c->VolumetricFogEnabled;
    SetVec3(j, "volFogColor", c->VolumetricFogColor);
    j["volFogIntensity"]      = c->VolumetricFogIntensity;
    j["volFogDensity"]        = c->VolumetricFogDensity;
    j["volFogMinHeight"]      = c->VolumetricFogMinHeight;
    j["volFogMaxHeight"]      = c->VolumetricFogMaxHeight;
    j["volFogDistance"]       = c->VolumetricFogDistance;
    j["volFogSteps"]          = c->VolumetricFogSteps;
    j["volFogBlurIterations"] = c->VolumetricFogBlurIterations;
    j["volFogScattering"]     = c->VolumetricFogScattering;
    j["volFogNoiseEnabled"]   = c->VolumetricFogNoiseEnabled;
    j["volFogNoiseSpeed"]     = c->VolumetricFogNoiseSpeed;
    j["volFogNoiseScale"]     = c->VolumetricFogNoiseScale;
    j["volFogNoiseIntensity"] = c->VolumetricFogNoiseIntensity;

    
    j["motionBlurEnabled"]  = c->MotionBlurEnabled;
    j["motionBlurStrength"] = c->MotionBlurStrength;
    j["motionBlurSamples"]  = c->MotionBlurSamples;

    
    j["lensDistortionEnabled"] = c->LensDistortionEnabled;
    j["lensDistortion"]        = c->LensDistortion;
    j["chromaticAberrationEnabled"] = c->ChromaticAberrationEnabled;
    j["chromaticAberration"]        = c->ChromaticAberration;

    
    j["vignetteEnabled"]    = c->VignetteEnabled;
    j["vignetteIntensity"]  = c->VignetteIntensity;
    j["vignetteSmoothness"] = c->VignetteSmoothness;
    j["filmGrainEnabled"]   = c->FilmGrainEnabled;
    j["filmGrainIntensity"] = c->FilmGrainIntensity;

    
    j["fogEnabled"] = c->FogEnabled;
    j["fogMode"]    = static_cast<int>(c->Fog);
    SetVec3(j, "fogColor", c->FogColor);
    j["fogDensity"] = c->FogDensity;
    j["fogStart"]   = c->FogStart;
    j["fogEnd"]     = c->FogEnd;

    const std::filesystem::path path = Paths::FromUtf8(filepath);
    std::error_code ec;
    if (path.has_parent_path())
        std::filesystem::create_directories(path.parent_path(), ec);

    std::ofstream file(path);
    if (!file.is_open())
    {
        BINAX_LOG_ERROR("PostProcessing: cannot write '{}'", filepath);
        return false;
    }

    file << j.dump(4);
    file.flush();
    const bool ok = file.good();
    if (ok)
        BINAX_LOG_INFO("Post-processing settings saved to {}", filepath);
    return ok;
}

bool PostProcessSerializer::Load(entt::registry& registry, const std::string& filepath)
{
    std::ifstream file(Paths::FromUtf8(filepath));
    if (!file.is_open())
    {
        BINAX_LOG_ERROR("PostProcessing: cannot open '{}'", filepath);
        return false;
    }

    nlohmann::json j;
    try
    {
        file >> j;
    }
    catch (const std::exception& e)
    {
        BINAX_LOG_ERROR("PostProcessing '{}': parse error: {}", filepath, e.what());
        return false;
    }

    if (!j.is_object() || j.value("format", std::string{}) != "bxcfg" ||
        Int(j, "version", 0) != kVersion)
    {
        BINAX_LOG_ERROR("PostProcessing '{}': unsupported version", filepath);
        return false;
    }

    PostProcessComponent* c = EnsureSettings(registry);

    c->Enabled  = Bool(j, "enabled", true);
    c->Exposure = Number(j, "exposure", 1.0f);

    const int tonemap = Int(j, "tonemap", 0);
    if (tonemap >= static_cast<int>(TonemapMode::ACES) &&
        tonemap <= static_cast<int>(TonemapMode::Linear))
        c->Tonemap = static_cast<TonemapMode>(tonemap);

    c->Contrast    = Number(j, "contrast", 1.0f);
    c->Saturation  = Number(j, "saturation", 1.0f);
    c->Temperature = Number(j, "temperature", 0.0f);
    c->Tint        = Number(j, "tint", 0.0f);
    c->Lift  = Vec3(j, "lift",  glm::vec3(0.0f));
    c->Gamma = Vec3(j, "gamma", glm::vec3(1.0f));
    c->Gain  = Vec3(j, "gain",  glm::vec3(1.0f));

    c->BloomEnabled   = Bool(j, "bloomEnabled", true);
    c->BloomThreshold = Number(j, "bloomThreshold", 1.0f);
    c->BloomIntensity = Number(j, "bloomIntensity", 0.15f);

    c->SSAOEnabled   = Bool  (j, "ssaoEnabled",   true);
    c->SSAORadius    = Number(j, "ssaoRadius",    0.5f);
    c->SSAOIntensity = Number(j, "ssaoIntensity", 1.0f);
    c->SSAOBias      = Number(j, "ssaoBias",      0.025f);
    c->SSAOPower     = Number(j, "ssaoPower",     1.5f);
    c->SSAOSamples   = Int   (j, "ssaoSamples",   16);

    c->SSREnabled      = Bool  (j, "ssrEnabled",      true);
    c->SSRMaxDistance  = Number(j, "ssrMaxDistance",  30.0f);
    c->SSRThickness    = Number(j, "ssrThickness",    0.35f);
    c->SSRIntensity    = Number(j, "ssrIntensity",    1.0f);
    c->SSRSteps        = Int   (j, "ssrSteps",        32);
    c->SSRMaxRoughness = Number(j, "ssrMaxRoughness", 0.5f);

    c->ContactShadowsEnabled   = Bool  (j, "contactShadowsEnabled",   true);
    c->ContactShadowsDistance  = Number(j, "contactShadowsDistance",  0.6f);
    c->ContactShadowsThickness = Number(j, "contactShadowsThickness", 0.06f);
    c->ContactShadowsSteps     = Int   (j, "contactShadowsSteps",     16);
    c->ContactShadowsStrength  = Number(j, "contactShadowsStrength",  1.0f);

    c->VolumetricFogEnabled        = Bool  (j, "volFogEnabled",        false);
    c->VolumetricFogColor          = Vec3  (j, "volFogColor",          glm::vec3(1.0f, 0.95f, 0.85f));
    c->VolumetricFogIntensity      = Number(j, "volFogIntensity",      1.0f);
    c->VolumetricFogDensity        = Number(j, "volFogDensity",        0.02f);
    c->VolumetricFogMinHeight      = Number(j, "volFogMinHeight",     -100.0f);
    c->VolumetricFogMaxHeight      = Number(j, "volFogMaxHeight",      100.0f);
    c->VolumetricFogDistance       = Number(j, "volFogDistance",       100.0f);
    c->VolumetricFogSteps          = Int   (j, "volFogSteps",          64);
    c->VolumetricFogBlurIterations = Int   (j, "volFogBlurIterations", 2);
    c->VolumetricFogScattering     = Number(j, "volFogScattering",     0.5f);
    c->VolumetricFogNoiseEnabled   = Bool  (j, "volFogNoiseEnabled",   false);
    c->VolumetricFogNoiseSpeed     = Number(j, "volFogNoiseSpeed",     0.5f);
    c->VolumetricFogNoiseScale     = Number(j, "volFogNoiseScale",     0.1f);
    c->VolumetricFogNoiseIntensity = Number(j, "volFogNoiseIntensity", 0.8f);

    c->MotionBlurEnabled  = Bool(j, "motionBlurEnabled", true);
    c->MotionBlurStrength = Number(j, "motionBlurStrength", 0.5f);
    c->MotionBlurSamples  = Int(j, "motionBlurSamples", 8);

    c->LensDistortionEnabled = Bool(j, "lensDistortionEnabled", false);
    c->LensDistortion        = Number(j, "lensDistortion", 0.0f);
    c->ChromaticAberrationEnabled = Bool(j, "chromaticAberrationEnabled", false);
    c->ChromaticAberration        = Number(j, "chromaticAberration", 0.0f);

    c->VignetteEnabled    = Bool(j, "vignetteEnabled", true);
    c->VignetteIntensity  = Number(j, "vignetteIntensity", 0.35f);
    c->VignetteSmoothness = Number(j, "vignetteSmoothness", 0.5f);
    c->FilmGrainEnabled   = Bool(j, "filmGrainEnabled", false);
    c->FilmGrainIntensity = Number(j, "filmGrainIntensity", 0.08f);

    c->FogEnabled = Bool(j, "fogEnabled", false);
    const int fogMode = Int(j, "fogMode", 1);
    if (fogMode >= static_cast<int>(FogMode::Linear) &&
        fogMode <= static_cast<int>(FogMode::ExponentialSquared))
        c->Fog = static_cast<FogMode>(fogMode);
    c->FogColor   = Vec3(j, "fogColor", glm::vec3(0.62f, 0.70f, 0.80f));
    c->FogDensity = Number(j, "fogDensity", 0.04f);
    c->FogStart   = Number(j, "fogStart", 5.0f);
    c->FogEnd     = Number(j, "fogEnd", 60.0f);

    BINAX_LOG_INFO("Post-processing settings loaded from {}", filepath);
    return true;
}

}
