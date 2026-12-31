#include "Physics/PhysicsLayerSettings.h"

#include "Utils/Log.h"
#include "Utils/Paths.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>

namespace Binax
{
namespace
{
    std::string ToLowerAscii(std::string s)
    {
        std::transform(s.begin(), s.end(), s.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return s;
    }
}

int PhysicsLayerSettings::ClampLayer(int layer)
{
    return std::clamp(layer, 0, LayerCount - 1);
}

const char *PhysicsLayerSettings::BuiltinName(int layer)
{
    switch (layer)
    {
    case 0: return "Default";
    case 1: return "Static";
    case 2: return "Dynamic";
    case 3: return "Player";
    case 4: return "Trigger";
    case 5: return "Ragdoll";
    case 6: return "Projectile";
    case 7: return "IgnoreRaycast";
    default: return nullptr;
    }
}

PhysicsLayerSettings::PhysicsLayerSettings()
{
    ResetToDefaults();
}

void PhysicsLayerSettings::ResetToDefaults()
{
    for (int i = 0; i < LayerCount; ++i)
    {
        if (const char *builtin = BuiltinName(i))
            Names[i] = builtin;
        else
            Names[i] = "Layer " + std::to_string(i);
    }
    for (auto &row : Collision)
        row.fill(true);
}

bool PhysicsLayerSettings::ShouldCollide(int a, int b) const
{
    if (!IsValidLayer(a) || !IsValidLayer(b))
        return false;
    return Collision[static_cast<size_t>(a)][static_cast<size_t>(b)];
}

void PhysicsLayerSettings::SetCollide(int a, int b, bool enabled)
{
    if (!IsValidLayer(a) || !IsValidLayer(b))
        return;
    Collision[static_cast<size_t>(a)][static_cast<size_t>(b)] = enabled;
    Collision[static_cast<size_t>(b)][static_cast<size_t>(a)] = enabled;
}

uint32_t PhysicsLayerSettings::GetCollisionMask(int layer) const
{
    if (!IsValidLayer(layer))
        return 0u;
    uint32_t mask = 0u;
    for (int i = 0; i < LayerCount; ++i)
        if (Collision[static_cast<size_t>(layer)][static_cast<size_t>(i)])
            mask |= (1u << i);
    return mask;
}

void PhysicsLayerSettings::SetCollisionMask(int layer, uint32_t mask)
{
    if (!IsValidLayer(layer))
        return;
    for (int i = 0; i < LayerCount; ++i)
    {
        const bool enabled = (mask & (1u << i)) != 0u;
        Collision[static_cast<size_t>(layer)][static_cast<size_t>(i)] = enabled;
        Collision[static_cast<size_t>(i)][static_cast<size_t>(layer)] = enabled;
    }
}

int PhysicsLayerSettings::FindLayerByName(std::string_view name) const
{
    const std::string needle = ToLowerAscii(std::string(name));
    for (int i = 0; i < LayerCount; ++i)
        if (ToLowerAscii(Names[static_cast<size_t>(i)]) == needle)
            return i;
    return -1;
}

std::string PhysicsLayerSettings::GetLayerName(int layer) const
{
    if (!IsValidLayer(layer))
        return "Layer " + std::to_string(layer);
    const std::string &name = Names[static_cast<size_t>(layer)];
    return name.empty() ? ("Layer " + std::to_string(layer)) : name;
}

PhysicsLayerSettings &PhysicsLayerSettings::Active()
{
    static PhysicsLayerSettings s_Settings;
    return s_Settings;
}

bool PhysicsLayerSettingsSerializer::Save(const PhysicsLayerSettings &s,
                                          const std::string &filepath)
{
    using json = nlohmann::json;
    json j;
    j["format"] = "bxcfg";
    j["version"] = PhysicsLayerSettings::Version;

    json names = json::array();
    for (int i = 0; i < PhysicsLayerSettings::LayerCount; ++i)
        names.push_back(s.GetLayerName(i));
    j["names"] = std::move(names);

    json collision = json::array();
    for (int i = 0; i < PhysicsLayerSettings::LayerCount; ++i)
    {
        json row = json::array();
        for (int k = 0; k < PhysicsLayerSettings::LayerCount; ++k)
            row.push_back(s.ShouldCollide(i, k));
        collision.push_back(std::move(row));
    }
    j["collision"] = std::move(collision);

    const std::filesystem::path path = Paths::FromUtf8(filepath);
    std::error_code ec;
    if (path.has_parent_path())
        std::filesystem::create_directories(path.parent_path(), ec);

    std::ofstream f(path);
    if (!f.is_open())
    {
        BINAX_LOG_ERROR("PhysicsLayerSettings: cannot write '{}'", filepath);
        return false;
    }
    f << j.dump(4);
    f.flush();
    const bool ok = f.good();
    if (ok)
        BINAX_LOG_INFO("PhysicsLayerSettings: saved '{}'", filepath);
    return ok;
}

bool PhysicsLayerSettingsSerializer::Load(PhysicsLayerSettings &s,
                                          const std::string &filepath)
{
    using json = nlohmann::json;
    std::ifstream f(Paths::FromUtf8(filepath));
    if (!f.is_open())
    {
        BINAX_LOG_INFO("PhysicsLayerSettings: '{}' not found, using defaults", filepath);
        return false;
    }

    json j;
    try
    {
        f >> j;
    }
    catch (const std::exception &e)
    {
        BINAX_LOG_ERROR("PhysicsLayerSettings: parse '{}': {}", filepath, e.what());
        return false;
    }

    if (!j.is_object())
    {
        BINAX_LOG_WARN("PhysicsLayerSettings: '{}' is not an object", filepath);
        return false;
    }
    if (j.value("format", std::string{}) != "bxcfg")
    {
        BINAX_LOG_WARN("PhysicsLayerSettings: '{}' is not a bxcfg document", filepath);
        return false;
    }

    const int version = (j.contains("version") && j["version"].is_number_integer())
                            ? j["version"].get<int>()
                            : PhysicsLayerSettings::Version;
    if (version < 1 || version > PhysicsLayerSettings::Version)
    {
        BINAX_LOG_WARN("PhysicsLayerSettings: unsupported version {} in '{}'",
                       version, filepath);
        return false;
    }

    PhysicsLayerSettings tmp; // defaults for everything the file does not specify

    if (const auto namesIt = j.find("names");
        namesIt != j.end() && namesIt->is_array())
    {
        const size_t count = std::min<size_t>(namesIt->size(),
                                              PhysicsLayerSettings::LayerCount);
        for (size_t i = 0; i < count; ++i)
        {
            if ((*namesIt)[i].is_string())
                tmp.Names[i] = (*namesIt)[i].get<std::string>();
        }
    }
    // Built-in names are fixed; user layers fall back to "Layer N" if empty.
    for (int i = 0; i < PhysicsLayerSettings::LayerCount; ++i)
    {
        if (PhysicsLayerSettings::IsBuiltin(i))
            tmp.Names[static_cast<size_t>(i)] = PhysicsLayerSettings::BuiltinName(i);
        else if (tmp.Names[static_cast<size_t>(i)].empty())
            tmp.Names[static_cast<size_t>(i)] = "Layer " + std::to_string(i);
    }

    if (const auto collIt = j.find("collision");
        collIt != j.end() && collIt->is_array())
    {
        const size_t rows = std::min<size_t>(collIt->size(),
                                             PhysicsLayerSettings::LayerCount);
        for (size_t i = 0; i < rows; ++i)
        {
            const json &row = (*collIt)[i];
            if (!row.is_array())
                continue;
            const size_t cols = std::min<size_t>(row.size(),
                                                 PhysicsLayerSettings::LayerCount);
            for (size_t k = 0; k < cols; ++k)
            {
                if (row[k].is_boolean())
                    tmp.Collision[i][k] = row[k].get<bool>();
            }
        }
    }
    // The collision matrix is symmetric by definition. If the file disagrees
    // with itself, a cell is enabled when either side says so, and both sides
    // are normalised to the same value.
    bool repaired = false;
    for (int i = 0; i < PhysicsLayerSettings::LayerCount; ++i)
    {
        for (int k = i + 1; k < PhysicsLayerSettings::LayerCount; ++k)
        {
            const bool v = tmp.Collision[static_cast<size_t>(i)][static_cast<size_t>(k)] ||
                           tmp.Collision[static_cast<size_t>(k)][static_cast<size_t>(i)];
            if (tmp.Collision[static_cast<size_t>(i)][static_cast<size_t>(k)] != v ||
                tmp.Collision[static_cast<size_t>(k)][static_cast<size_t>(i)] != v)
                repaired = true;
            tmp.Collision[static_cast<size_t>(i)][static_cast<size_t>(k)] = v;
            tmp.Collision[static_cast<size_t>(k)][static_cast<size_t>(i)] = v;
        }
    }
    if (repaired)
        BINAX_LOG_WARN("PhysicsLayerSettings: collision matrix in '{}' was asymmetric; "
                       "normalised to a symmetric matrix", filepath);

    s = tmp;
    BINAX_LOG_INFO("PhysicsLayerSettings: loaded '{}'", filepath);
    return true;
}

} // namespace Binax
