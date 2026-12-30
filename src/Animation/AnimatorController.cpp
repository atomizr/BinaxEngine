#include "Animation/AnimatorController.h"
#include "Utils/Log.h"
#include "Utils/Paths.h"
#include "Utils/AssetPaths.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>

namespace Binax {

using nlohmann::json;

namespace {

std::string Lower(std::string s)
{
    for (char& c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

const char* ParameterTypeName(AnimatorParameterType t)
{
    switch (t)
    {
    case AnimatorParameterType::Float:   return "float";
    case AnimatorParameterType::Int:     return "int";
    case AnimatorParameterType::Bool:    return "bool";
    case AnimatorParameterType::Trigger: return "trigger";
    }
    return "float";
}

AnimatorParameterType ParseParameterType(const std::string& s)
{
    const std::string v = Lower(s);
    if (v == "int")     return AnimatorParameterType::Int;
    if (v == "bool")    return AnimatorParameterType::Bool;
    if (v == "trigger") return AnimatorParameterType::Trigger;
    return AnimatorParameterType::Float;
}

const char* ConditionModeName(AnimatorConditionMode m)
{
    switch (m)
    {
    case AnimatorConditionMode::If:       return "if";
    case AnimatorConditionMode::IfNot:    return "ifnot";
    case AnimatorConditionMode::Greater:  return "greater";
    case AnimatorConditionMode::Less:     return "less";
    case AnimatorConditionMode::Equals:   return "equals";
    case AnimatorConditionMode::NotEqual: return "notequal";
    }
    return "if";
}

AnimatorConditionMode ParseConditionMode(const std::string& s)
{
    const std::string v = Lower(s);
    if (v == "ifnot" || v == "if not")     return AnimatorConditionMode::IfNot;
    if (v == "greater" || v == ">")        return AnimatorConditionMode::Greater;
    if (v == "less" || v == "<")           return AnimatorConditionMode::Less;
    if (v == "equals" || v == "==")        return AnimatorConditionMode::Equals;
    if (v == "notequal" || v == "not equal" || v == "!=")
        return AnimatorConditionMode::NotEqual;
    return AnimatorConditionMode::If;
}

const char* BlendTypeName(AnimatorBlendType t)
{
    switch (t)
    {
    case AnimatorBlendType::Simple1D: return "simple1d";
    case AnimatorBlendType::Simple2D: return "simple2d";
    case AnimatorBlendType::Direct:   return "direct";
    }
    return "simple1d";
}

AnimatorBlendType ParseBlendType(const std::string& s)
{
    const std::string v = Lower(s);
    if (v == "simple2d" || v == "2d") return AnimatorBlendType::Simple2D;
    if (v == "direct")                return AnimatorBlendType::Direct;
    return AnimatorBlendType::Simple1D;
}

float JsonFloat(const json& j, const char* key, float fallback)
{
    return j.contains(key) && j[key].is_number()
        ? j[key].get<float>() : fallback;
}

int JsonInt(const json& j, const char* key, int fallback)
{
    return j.contains(key) && j[key].is_number()
        ? j[key].get<int>() : fallback;
}

bool JsonBool(const json& j, const char* key, bool fallback)
{
    return j.contains(key) && j[key].is_boolean()
        ? j[key].get<bool>() : fallback;
}

std::string JsonString(const json& j, const char* key, const std::string& fallback = {})
{
    return j.contains(key) && j[key].is_string()
        ? j[key].get<std::string>() : fallback;
}

} // namespace

int AnimatorState::FindTransition(const std::string& destination) const
{
    for (size_t i = 0; i < Transitions.size(); ++i)
        if (Transitions[i].Destination == destination)
            return static_cast<int>(i);
    return -1;
}

int AnimatorController::FindState(const std::string& name) const
{
    for (size_t i = 0; i < States.size(); ++i)
        if (States[i].Name == name)
            return static_cast<int>(i);
    return -1;
}

int AnimatorController::FindParameter(const std::string& name) const
{
    for (size_t i = 0; i < Parameters.size(); ++i)
        if (Parameters[i].Name == name)
            return static_cast<int>(i);
    return -1;
}

int AnimatorController::FindDefaultState() const
{
    if (States.empty())
        return -1;
    const int byName = FindState(DefaultState);
    return byName >= 0 ? byName : 0;
}

bool AnimatorController::Validate(std::string* outError) const
{
    auto fail = [&](const std::string& message)
    {
        if (outError)
            *outError = message;
        return false;
    };

    std::vector<std::string> parameterNames;
    for (const auto& p : Parameters)
    {
        if (p.Name.empty())
            return fail("parameter has an empty name");
        if (std::find(parameterNames.begin(), parameterNames.end(), p.Name) != parameterNames.end())
            return fail("duplicate parameter '" + p.Name + "'");
        parameterNames.push_back(p.Name);
    }
    auto paramMatches = [&](const std::string& name, AnimatorParameterType type)
    {
        const int index = FindParameter(name);
        return index >= 0 && Parameters[static_cast<size_t>(index)].Type == type;
    };

    if (States.empty())
        return fail("controller has no states");
    if (!DefaultState.empty() && FindState(DefaultState) < 0)
        return fail("default state '" + DefaultState + "' was not found");

    std::vector<std::string> stateNames;
    for (const auto& s : States)
    {
        if (s.Name.empty())
            return fail("state has an empty name");
        if (std::find(stateNames.begin(), stateNames.end(), s.Name) != stateNames.end())
            return fail("duplicate state '" + s.Name + "'");
        stateNames.push_back(s.Name);

        if (s.Blend.Enabled)
        {
            if (s.Blend.Children.empty())
                return fail("state '" + s.Name + "' has an empty blend tree");
            if (s.Blend.Type == AnimatorBlendType::Simple1D)
            {
                if (!paramMatches(s.Blend.Parameter, AnimatorParameterType::Float))
                    return fail("state '" + s.Name + "' 1D blend tree needs a float parameter");
            }
            else if (s.Blend.Type == AnimatorBlendType::Simple2D)
            {
                if (!paramMatches(s.Blend.ParameterX, AnimatorParameterType::Float) ||
                    !paramMatches(s.Blend.ParameterY, AnimatorParameterType::Float))
                    return fail("state '" + s.Name + "' 2D blend tree needs two float parameters");
            }
            else if (!paramMatches(s.Blend.Parameter, AnimatorParameterType::Int))
            {
                return fail("state '" + s.Name + "' direct blend tree needs an int parameter");
            }
            for (const auto& c : s.Blend.Children)
                if (c.Clip.empty())
                    return fail("state '" + s.Name + "' has a blend child without a clip");
        }
        else if (s.Clip.empty())
        {
            return fail("state '" + s.Name + "' has no clip and no blend tree");
        }

        for (const auto& t : s.Transitions)
        {
            if (FindState(t.Destination) < 0)
                return fail("state '" + s.Name + "' transitions to unknown state '" +
                            t.Destination + "'");
            for (const auto& c : t.Conditions)
                if (FindParameter(c.Parameter) < 0)
                    return fail("transition condition references unknown parameter '" +
                                c.Parameter + "'");
        }
    }
    if (outError)
        outError->clear();
    return true;
}

AnimatorControllerLibrary& AnimatorControllerLibrary::Get()
{
    static AnimatorControllerLibrary instance;
    return instance;
}

AnimatorControllerHandle AnimatorControllerLibrary::Add(const std::string& name,
                                                        AnimatorController controller)
{
    controller.Name = name;
    controller.Revision = ++m_Revision;
    auto it = m_ByName.find(name);
    if (it != m_ByName.end())
    {
        m_Controllers[it->second] = std::move(controller);
        return it->second;
    }
    const AnimatorControllerHandle h = static_cast<AnimatorControllerHandle>(m_Controllers.size());
    m_Controllers.push_back(std::move(controller));
    m_ByName[name] = h;
    return h;
}

AnimatorControllerHandle AnimatorControllerLibrary::Find(const std::string& name) const
{
    auto it = m_ByName.find(name);
    return it == m_ByName.end() ? kInvalidAnimatorController : it->second;
}

void AnimatorControllerLibrary::Clear()
{
    m_Controllers.clear();
    m_ByName.clear();
    // m_Revision is deliberately not reset: a re-loaded controller must not
    // accidentally reuse a revision that a live runtime already remembers.
}

bool AnimatorControllerLibrary::Save(AnimatorControllerHandle h, const std::string& filepath) const
{
    if (!IsValid(h))
        return false;
    const AnimatorController& c = m_Controllers[h];

    json j;
    j["version"] = 1;
    j["name"] = c.Name;
    j["defaultState"] = c.DefaultState;
    j["rootMotionNode"] = c.RootMotionNode;

    j["parameters"] = json::array();
    for (const auto& p : c.Parameters)
    {
        json jp;
        jp["name"] = p.Name;
        jp["type"] = ParameterTypeName(p.Type);
        switch (p.Type)
        {
        case AnimatorParameterType::Float:   jp["default"] = p.DefaultFloat; break;
        case AnimatorParameterType::Int:     jp["default"] = p.DefaultInt; break;
        case AnimatorParameterType::Bool:    jp["default"] = p.DefaultBool; break;
        case AnimatorParameterType::Trigger: break;
        }
        j["parameters"].push_back(std::move(jp));
    }

    j["states"] = json::array();
    for (const auto& s : c.States)
    {
        json js;
        js["name"] = s.Name;
        js["clip"] = s.Clip;
        js["speed"] = s.Speed;
        js["loop"] = s.Loop;
        js["rootMotion"] = s.RootMotion;
        if (s.Blend.Enabled)
        {
            json jb;
            jb["type"] = BlendTypeName(s.Blend.Type);
            if (s.Blend.Type == AnimatorBlendType::Simple2D)
            {
                jb["parameterX"] = s.Blend.ParameterX;
                jb["parameterY"] = s.Blend.ParameterY;
            }
            else
            {
                jb["parameter"] = s.Blend.Parameter;
            }
            jb["children"] = json::array();
            for (const auto& ch : s.Blend.Children)
            {
                json jc;
                jc["clip"] = ch.Clip;
                if (s.Blend.Type == AnimatorBlendType::Simple1D)
                    jc["threshold"] = ch.Threshold;
                else if (s.Blend.Type == AnimatorBlendType::Simple2D)
                {
                    jc["x"] = ch.X;
                    jc["y"] = ch.Y;
                }
                jb["children"].push_back(std::move(jc));
            }
            js["blendTree"] = std::move(jb);
        }
        js["transitions"] = json::array();
        for (const auto& t : s.Transitions)
        {
            json jt;
            jt["to"] = t.Destination;
            jt["duration"] = t.Duration;
            jt["hasExitTime"] = t.HasExitTime;
            jt["exitTime"] = t.ExitTime;
            jt["conditions"] = json::array();
            for (const auto& cond : t.Conditions)
            {
                json jc;
                jc["parameter"] = cond.Parameter;
                jc["mode"] = ConditionModeName(cond.Mode);
                jc["threshold"] = cond.Threshold;
                jt["conditions"].push_back(std::move(jc));
            }
            js["transitions"].push_back(std::move(jt));
        }
        j["states"].push_back(std::move(js));
    }

    const std::filesystem::path path = Paths::FromUtf8(filepath);
    std::error_code ec;
    if (path.has_parent_path())
        std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream file(path);
    if (!file.is_open())
    {
        BINAX_LOG_ERROR("AnimatorController: cannot write '{}'", filepath);
        return false;
    }
    file << j.dump(2);
    file.flush();
    return file.good();
}

bool AnimatorControllerLibrary::Load(const std::string& filepath)
{
    std::ifstream file(Paths::FromUtf8(filepath));
    if (!file.is_open())
        return false;
    json j;
    try { file >> j; }
    catch (const std::exception& e)
    {
        BINAX_LOG_ERROR("AnimatorController '{}': parse error: {}", filepath, e.what());
        return false;
    }
    if (!j.is_object() || !j.contains("states") || !j["states"].is_array())
    {
        BINAX_LOG_ERROR("AnimatorController '{}': invalid structure", filepath);
        return false;
    }

    try
    {
        AnimatorController c;
        c.Name = JsonString(j, "name");
        if (c.Name.empty())
            c.Name = Paths::ToUtf8(Paths::FromUtf8(filepath).stem());
        c.DefaultState = JsonString(j, "defaultState");
        c.RootMotionNode = JsonString(j, "rootMotionNode");

        if (j.contains("parameters") && j["parameters"].is_array())
        {
            for (const auto& jp : j["parameters"])
            {
                if (!jp.is_object())
                    continue;
                AnimatorParameter p;
                p.Name = JsonString(jp, "name");
                p.Type = ParseParameterType(JsonString(jp, "type", "float"));
                switch (p.Type)
                {
                case AnimatorParameterType::Float:
                    p.DefaultFloat = JsonFloat(jp, "default", 0.0f);
                    break;
                case AnimatorParameterType::Int:
                    p.DefaultInt = JsonInt(jp, "default", 0);
                    break;
                case AnimatorParameterType::Bool:
                    p.DefaultBool = JsonBool(jp, "default", false);
                    break;
                case AnimatorParameterType::Trigger:
                    break;
                }
                c.Parameters.push_back(std::move(p));
            }
        }

        for (const auto& js : j["states"])
        {
            if (!js.is_object())
                continue;
            AnimatorState s;
            s.Name = JsonString(js, "name");
            s.Clip = JsonString(js, "clip");
            s.Speed = JsonFloat(js, "speed", 1.0f);
            s.Loop = JsonBool(js, "loop", true);
            s.RootMotion = JsonBool(js, "rootMotion", false);

            if (js.contains("blendTree") && js["blendTree"].is_object())
            {
                const auto& jb = js["blendTree"];
                s.Blend.Enabled = true;
                s.Blend.Type = ParseBlendType(JsonString(jb, "type", "simple1d"));
                s.Blend.Parameter = JsonString(jb, "parameter");
                s.Blend.ParameterX = JsonString(jb, "parameterX");
                s.Blend.ParameterY = JsonString(jb, "parameterY");
                if (jb.contains("children") && jb["children"].is_array())
                {
                    for (const auto& jc : jb["children"])
                    {
                        if (!jc.is_object())
                            continue;
                        AnimatorBlendChild child;
                        child.Clip = JsonString(jc, "clip");
                        child.Threshold = JsonFloat(jc, "threshold", 0.0f);
                        child.X = JsonFloat(jc, "x", 0.0f);
                        child.Y = JsonFloat(jc, "y", 0.0f);
                        s.Blend.Children.push_back(std::move(child));
                    }
                }
            }

            if (js.contains("transitions") && js["transitions"].is_array())
            {
                for (const auto& jt : js["transitions"])
                {
                    if (!jt.is_object())
                        continue;
                    AnimatorTransition t;
                    t.Destination = JsonString(jt, "to");
                    t.Duration = std::max(0.0f, JsonFloat(jt, "duration", 0.2f));
                    t.HasExitTime = JsonBool(jt, "hasExitTime", false);
                    t.ExitTime = JsonFloat(jt, "exitTime", 0.9f);
                    if (jt.contains("conditions") && jt["conditions"].is_array())
                    {
                        for (const auto& jc : jt["conditions"])
                        {
                            if (!jc.is_object())
                                continue;
                            AnimatorCondition cond;
                            cond.Parameter = JsonString(jc, "parameter");
                            cond.Mode = ParseConditionMode(JsonString(jc, "mode", "if"));
                            cond.Threshold = JsonFloat(jc, "threshold", 0.0f);
                            t.Conditions.push_back(std::move(cond));
                        }
                    }
                    s.Transitions.push_back(std::move(t));
                }
            }
            c.States.push_back(std::move(s));
        }

        std::string error;
        if (!c.Validate(&error))
        {
            BINAX_LOG_ERROR("AnimatorController '{}': {}", filepath, error);
            return false;
        }
        const std::string name = c.Name;
        Add(name, std::move(c));
        BINAX_LOG_INFO("AnimatorController loaded: '{}'", name);
        return true;
    }
    catch (const std::exception& e)
    {
        BINAX_LOG_ERROR("AnimatorController '{}': parse error: {}", filepath, e.what());
        return false;
    }
}

uint32_t AnimatorControllerLibrary::LoadAll(const std::string& directory)
{
    uint32_t loaded = 0;
    std::error_code ec;
    const std::filesystem::path dir = Paths::FromUtf8(directory);
    if (!std::filesystem::exists(dir, ec) || ec ||
        !std::filesystem::is_directory(dir, ec))
        return 0;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec))
    {
        if (ec) break;
        std::error_code fec;
        if (!entry.is_regular_file(fec) || fec) continue;
        if (entry.path().extension() != AssetFiles::kControllerExt) continue;
        if (Load(Paths::ToUtf8(entry.path()))) ++loaded;
    }
    BINAX_LOG_INFO("AnimatorControllers loaded from {}: {}", directory, loaded);
    return loaded;
}

}
