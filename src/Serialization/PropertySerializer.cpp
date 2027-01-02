#include "Serialization/PropertySerializer.h"
#include "Reflect/Reflection.h"
#include "Reflect/ComponentRegistry.h"
#include "Utils/Log.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <algorithm>
#include <cstring>
#include <cmath>

namespace Binax::Serialization {

using namespace Reflect;

namespace {



size_t EnumSize(const PropertyInfo& p)
{
    return std::min<size_t>(p.Size ? p.Size : sizeof(int), sizeof(int));
}

int ReadEnum(const void* obj, const PropertyInfo& p)
{
    int value = 0;
    std::memcpy(&value, p.GetRaw(obj), EnumSize(p));
    return value;
}

void WriteEnum(void* obj, const PropertyInfo& p, int value)
{
    std::memcpy(p.GetRaw(obj), &value, EnumSize(p));
}

constexpr double kFloatQuantum = 100000.0;
constexpr float kFloatEpsilon = 1e-6f;
double QuantizeFloat(float v)
{
    if (!std::isfinite(v) || std::abs(v) < kFloatEpsilon)
        return 0.0;
    const double q = std::round(static_cast<double>(v) * kFloatQuantum) / kFloatQuantum;
    return (q == 0.0) ? 0.0 : q;
}
double SanitizeDouble(double v)
{
    if (!std::isfinite(v) || std::abs(v) < 1e-12)
        return 0.0;
    return (v == 0.0) ? 0.0 : v;
}

bool ReadFloats(const nlohmann::json& j, float* out, std::size_t count,
                const char* propName)
{
    if (!j.is_array() || j.size() < count)
    {
        BINAX_LOG_WARN("Property '{}': expected array of {} numbers", propName, count);
        return false;
    }

    for (std::size_t i = 0; i < count; ++i)
        out[i] = j[i].get<float>();

    return true;
}

nlohmann::json SerializeProperty(const void* obj, const PropertyInfo& p)
{
    using PK = PropertyKind;
    switch (p.Kind)
    {
    case PK::Bool:   return *p.GetPtr<bool>(obj);
    case PK::Int:    return *p.GetPtr<int>(obj);
    case PK::UInt:   return *p.GetPtr<uint32_t>(obj);
    case PK::Float:
        return QuantizeFloat(*p.GetPtr<float>(obj));
    case PK::Double:
        return SanitizeDouble(*p.GetPtr<double>(obj));
    case PK::String:
        return *p.GetPtr<std::string>(obj);
    case PK::StringList:
    {
        const auto* list = p.GetPtr<std::vector<std::string>>(obj);
        nlohmann::json out = nlohmann::json::array();
        for (const auto& item : *list)
            out.push_back(item);
        return out;
    }
    case PK::Asset:  return *p.GetPtr<std::string>(obj);
    case PK::Enum:   return ReadEnum(obj, p);
    case PK::Vec2:
    {
        auto *v = p.GetPtr<glm::vec2>(obj);
        return nlohmann::json::array({QuantizeFloat(v->x), QuantizeFloat(v->y)});
    }
    case PK::Vec3:
    case PK::Color3:
    {
        auto *v = p.GetPtr<glm::vec3>(obj);
        return nlohmann::json::array({QuantizeFloat(v->x), QuantizeFloat(v->y),
                                      QuantizeFloat(v->z)});
    }
    case PK::Vec4:
    case PK::Color4:
    {
        auto *v = p.GetPtr<glm::vec4>(obj);
        return nlohmann::json::array({QuantizeFloat(v->x), QuantizeFloat(v->y),
                                      QuantizeFloat(v->z), QuantizeFloat(v->w)});
    }
    case PK::Quat:
    {
        auto *q = p.GetPtr<glm::quat>(obj);
        return nlohmann::json::array({QuantizeFloat(q->w), QuantizeFloat(q->x),
                                      QuantizeFloat(q->y), QuantizeFloat(q->z)});
    }
    default:         return nullptr;
    }
}

void DeserializeProperty(void* obj, const PropertyInfo& p, const nlohmann::json& j)
{
    using PK = PropertyKind;
    try {
        switch (p.Kind)
        {
        case PK::Bool:   *p.GetPtr<bool>(obj)        = j.get<bool>();        break;
        case PK::Int:    *p.GetPtr<int>(obj)         = j.get<int>();         break;
        case PK::UInt:   *p.GetPtr<uint32_t>(obj)    = j.get<uint32_t>();    break;
        case PK::Float:  *p.GetPtr<float>(obj)       = j.get<float>();       break;
        case PK::Double: *p.GetPtr<double>(obj)      = j.get<double>();      break;
        case PK::String: *p.GetPtr<std::string>(obj) = j.get<std::string>(); break;
        case PK::StringList:
        {
            auto* list = p.GetPtr<std::vector<std::string>>(obj);
            list->clear();
            if (j.is_array())
            {
                list->reserve(j.size());
                for (const auto& item : j)
                    list->push_back(item.is_string() ? item.get<std::string>()
                                                     : item.dump());
            }
            break;
        }
        case PK::Asset:  *p.GetPtr<std::string>(obj) = j.get<std::string>(); break;
        case PK::Enum:   WriteEnum(obj, p, j.get<int>()); break;
        case PK::Vec2:   { auto* v = p.GetPtr<glm::vec2>(obj); ReadFloats(j, &v->x, 2, p.Name.c_str()); break; }
        case PK::Vec3:
        case PK::Color3: { auto* v = p.GetPtr<glm::vec3>(obj); ReadFloats(j, &v->x, 3, p.Name.c_str()); break; }
        case PK::Vec4:
        case PK::Color4: { auto* v = p.GetPtr<glm::vec4>(obj); ReadFloats(j, &v->x, 4, p.Name.c_str()); break; }
        case PK::Quat:
        {
            auto *q = p.GetPtr<glm::quat>(obj);
            float wxyz[4]{};
            if (ReadFloats(j, wxyz, 4, p.Name.c_str()))
            {
                q->w = wxyz[0];
                q->x = wxyz[1];
                q->y = wxyz[2];
                q->z = wxyz[3];
                const float len2 = q->w * q->w + q->x * q->x + q->y * q->y + q->z * q->z;
                *q = (len2 > 1e-12f) ? glm::normalize(*q)
                                     : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
            }
            break;
        }
        default: break;
        }
    } catch (const std::exception& e) {
        BINAX_LOG_WARN("Failed to read property '{}': {}", p.Name, e.what());
    }
}

}

nlohmann::json PropertySerializer::SerializeEntity(entt::registry &reg, entt::entity e)
{
    nlohmann::json out = nlohmann::json::object();
    auto &cr = ComponentRegistry::Get();

    for (const auto& entryPtr : cr.All())
    {
        const auto& entry = *entryPtr;
        if (entry.Transient)         continue;
        if (!entry.Has(reg, e))      continue;

        const ClassInfo* info = TypeRegistry::Get().Find(entry.TypeId);
        if (!info) continue;

        const void* obj = entry.GetPtrConst(reg, e);
        if (!obj) continue;

        nlohmann::json comp;
        for (const auto &prop : info->Properties)
        {
            if (prop.Transient)
                continue;
            nlohmann::json value = SerializeProperty(obj, prop);
            if (value.is_null())
                continue;
            comp[prop.Name] = std::move(value);
        }
        out[entry.Name] = std::move(comp);
    }
    return out;
}

void PropertySerializer::DeserializeEntity(entt::registry& reg, entt::entity e,
                                           const nlohmann::json& j)
{
    auto& cr = ComponentRegistry::Get();

    for (auto it = j.begin(); it != j.end(); ++it)
    {
        const std::string& compName = it.key();
        const auto* entry = cr.Find(compName);
        if (!entry)
        {
            BINAX_LOG_WARN("Unknown component '{}' in scene file", compName);
            continue;
        }

        if (entry->Transient)
        {
            BINAX_LOG_WARN("Skipping transient component '{}' from scene file", compName);
            continue;
        }

        if (!entry->Has(reg, e))
            entry->AddDefault(reg, e);

        void* obj = entry->GetPtr(reg, e);
        const ClassInfo* info = TypeRegistry::Get().Find(entry->TypeId);
        if (!obj || !info) continue;

        const auto& comp = it.value();
        for (const auto& prop : info->Properties)
        {
            if (prop.Transient) continue;
            if (!comp.contains(prop.Name)) continue;
            DeserializeProperty(obj, prop, comp[prop.Name]);
        }
    }
}

}
