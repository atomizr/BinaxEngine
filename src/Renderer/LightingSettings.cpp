#include "Renderer/LightingSettings.h"
#include "Utils/Log.h"
#include "Utils/Paths.h"
#include <nlohmann/json.hpp>
#include <filesystem>
#include <fstream>
#include <algorithm>

namespace Binax {

using nlohmann::json;

namespace {

float N(const json& j, const char* k, float d) {
    auto it = j.find(k); return (it != j.end() && it->is_number()) ? it->get<float>() : d;
}
int I(const json& j, const char* k, int d) {
    auto it = j.find(k); return (it != j.end() && it->is_number_integer()) ? it->get<int>() : d;
}
bool B(const json& j, const char* k, bool d) {
    auto it = j.find(k); return (it != j.end() && it->is_boolean()) ? it->get<bool>() : d;
}
glm::vec3 V3(const json& j, const char* k, glm::vec3 d) {
    auto it = j.find(k);
    if (it == j.end() || !it->is_array() || it->size() < 3) return d;
    for (int i = 0; i < 3; ++i)
        if (!(*it)[i].is_number()) return d;
    return glm::vec3((*it)[0].get<float>(), (*it)[1].get<float>(), (*it)[2].get<float>());
}

}

bool LightingSettingsSerializer::Save(const LightingSettings& s, const std::string& filepath)
{
    json j;
    j["version"]            = LightingSettings::kVersion;
    j["enabled"]            = s.Enabled;
    j["cascadeCount"]       = s.CascadeCount;
    j["globalResolution"]   = s.GlobalResolution;
    j["maxShadowDistance"]  = s.MaxShadowDistance;
    j["cascadeSplitLambda"] = s.CascadeSplitLambda;
    j["depthBias"]          = s.DepthBias;
    j["normalBias"]         = s.NormalBias;
    j["shadowSoftness"]     = s.ShadowSoftness;
    j["fadeOutDistance"]    = s.FadeOutDistance;

    j["ambientColor"]     = { s.AmbientColor.x, s.AmbientColor.y, s.AmbientColor.z };
    j["ambientIntensity"] = s.AmbientIntensity;

    const std::filesystem::path path = Paths::FromUtf8(filepath);
    std::error_code ec;
    if (path.has_parent_path())
        std::filesystem::create_directories(path.parent_path(), ec);

    std::ofstream f(path);
    if (!f.is_open()) {
        BINAX_LOG_ERROR("LightingSettings: cannot write '{}'", filepath);
        return false;
    }
    f << j.dump(4);
    f.flush();
    return f.good();
}

bool LightingSettingsSerializer::Load(LightingSettings& s, const std::string& filepath)
{
    std::ifstream f(Paths::FromUtf8(filepath));
    if (!f.is_open()) {
        BINAX_LOG_INFO("LightingSettings: '{}' not found, using defaults", filepath);
        return false;
    }

    json j;
    try { f >> j; }
    catch (const std::exception& e) {
        BINAX_LOG_ERROR("LightingSettings: parse '{}': {}", filepath, e.what());
        return false;
    }

    if (!j.is_object()) {
        BINAX_LOG_WARN("LightingSettings: '{}' is not an object", filepath);
        return false;
    }

    const int version = I(j, "version", 0);
    if (version != LightingSettings::kVersion && version != 1) {
        BINAX_LOG_WARN("LightingSettings: unsupported version {} in '{}'", version, filepath);
        return false;
    }

    s.Enabled            = B(j, "enabled", true);
    s.CascadeCount       = std::clamp(I(j, "cascadeCount", 3), 1, 4);
    s.GlobalResolution   = I(j, "globalResolution", 2048);
    s.MaxShadowDistance  = N(j, "maxShadowDistance", 80.0f);
    s.CascadeSplitLambda = std::clamp(N(j, "cascadeSplitLambda", 0.75f), 0.0f, 1.0f);
    s.DepthBias          = N(j, "depthBias", 0.002f);
    s.NormalBias         = N(j, "normalBias", 0.02f);
    s.ShadowSoftness     = N(j, "shadowSoftness", 1.0f);
    s.FadeOutDistance    = N(j, "fadeOutDistance", 10.0f);

    // v1 (старый shadows.bxdata) этих полей не содержит -> дефолты.
    s.AmbientColor     = V3(j, "ambientColor", glm::vec3(0.0f));
    s.AmbientIntensity = N(j, "ambientIntensity", 1.0f);

    if (version == 1)
        BINAX_LOG_INFO("LightingSettings: migrated v1 shadow config -> v2 lighting");

    return true;
}

}