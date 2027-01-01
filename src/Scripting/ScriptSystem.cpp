#include "Scripting/ScriptSystem.h"
#include <sol/sol.hpp>
#include "Scripting/ScriptEngine.h"
#include "Scripting/ScriptBindings.h"
#include "ECS/Components/ScriptComponent.h"
#include "ECS/Components/EntityFlags.h"
#include "ECS/Components/SystemEntityTag.h"
#include "Physics/PhysicsWorld.h"
#include "Utils/Log.h"
#include "Utils/Paths.h"
#include "Utils/FileIO.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <unordered_map>
#include <vector>

namespace Binax
{
namespace
{
sol::load_result LoadScriptChunk(sol::state& lua, const std::string& code,
                                 const std::string& chunkName)
{
#if defined(BINAX_RUNTIME_ONLY)
    // A shipped player only ever contains stripped Lua 5.4 bytecode.  The
    // explicit "b" mode makes luaL_loadbufferx reject source text outright.
    lua_State* L = lua.lua_state();
    const int status = luaL_loadbufferx(
        L, code.data(), code.size(), chunkName.c_str(), "b");
    return sol::load_result(L, lua_gettop(L), 1, 1,
                            static_cast<sol::load_status>(status));
#else
    return lua.load(code, chunkName);
#endif
}

struct ScriptMeta
{
std::vector<ScriptProperty> Defaults;
std::string Code;
int64_t WriteTime = 0;
bool    Valid = false;
std::string Error;
};

struct ScriptRuntime
{
sol::table Env;
sol::table Self;
sol::protected_function OnStart;
sol::protected_function OnUpdate;
sol::protected_function OnDestroy;
sol::protected_function OnCollisionEnter;
sol::protected_function OnCollisionStay;
sol::protected_function OnCollisionExit;
sol::protected_function OnTriggerEnter;
sol::protected_function OnTriggerStay;
sol::protected_function OnTriggerExit;
bool Started = false;
bool Failed = false;
std::string LastError;
double UpdateMs = 0.0;
double TotalMs = 0.0;
uint64_t Calls = 0;
};

std::unordered_map<std::string, ScriptMeta> g_Meta;
std::unordered_map<entt::entity, ScriptRuntime> g_Runtime;
bool g_WasSimulating = false;
float g_ScriptElapsed = 0.0f;
bool g_AutoReload = true;
float g_ReloadCheckTimer = 0.0f;
double g_LastUpdateMs = 0.0;
uint64_t g_ContactListenerId = 0;
entt::registry* g_ContactRegistry = nullptr;
constexpr float kReloadCheckInterval = 0.5f;

std::string LowerAscii(std::string s)
{
for (char& c : s)
c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
return s;
}

bool ReadText(const std::string& resolved, std::string& out)
{
std::FILE* f = OpenFileUtf8(resolved);
if (!f)
return false;
out.clear();
char buf[4096];
size_t n = 0;
while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0)
out.append(buf, n);
const bool err = std::ferror(f) != 0;
std::fclose(f);
return !err;
}

int64_t FileWriteTime(const std::string& resolved)
{
std::error_code ec;
const auto t = std::filesystem::last_write_time(Paths::FromUtf8(resolved), ec);
if (ec)
return 0;
return static_cast<int64_t>(t.time_since_epoch().count());
}

bool ObjectToProperty(const std::string& name, const sol::object& obj,
ScriptProperty& out)
{
out.Name = name;
const sol::type t = obj.get_type();
switch (t)
{
case sol::type::boolean:
out.Type = ScriptPropertyType::Bool;
out.BoolValue = obj.as<bool>();
return true;
case sol::type::number:
{
lua_State* L = obj.lua_state();
obj.push();
const bool isInt = lua_isinteger(L, -1) != 0;
lua_pop(L, 1);
if (isInt)
{
out.Type = ScriptPropertyType::Int;
out.IntValue = obj.as<int>();
}
else
{
out.Type = ScriptPropertyType::Float;
out.FloatValue = obj.as<float>();
}
return true;
}
case sol::type::string:
out.Type = ScriptPropertyType::String;
out.StringValue = obj.as<std::string>();
return true;
case sol::type::userdata:
if (obj.is<glm::vec3>())
{
const std::string lower = LowerAscii(name);
const bool isColor =
lower.find("color") != std::string::npos ||
lower.find("colour") != std::string::npos;
out.Type = isColor ? ScriptPropertyType::Color3 : ScriptPropertyType::Vec3;
out.Vec3Value = obj.as<glm::vec3>();
return true;
}
return false;
default:
return false;
}
}

void FillProperty(sol::table& props, const ScriptProperty& p)
{
switch (p.Type)
{
case ScriptPropertyType::Bool:
props[p.Name] = p.BoolValue;
break;
case ScriptPropertyType::Int:
props[p.Name] = p.IntValue;
break;
case ScriptPropertyType::Float:
props[p.Name] = p.FloatValue;
break;
case ScriptPropertyType::Vec3:
case ScriptPropertyType::Color3:
props[p.Name] = p.Vec3Value;
break;
case ScriptPropertyType::String:
props[p.Name] = p.StringValue;
break;
}
}

ScriptMeta& EnsureMeta(const std::string& scriptPath, bool forceReload)
{
const std::string resolved = Paths::Resolve(scriptPath);
ScriptMeta& meta = g_Meta[resolved];
const int64_t wt = FileWriteTime(resolved);
if (meta.Valid && !forceReload && wt == meta.WriteTime)
return meta;
meta = ScriptMeta{};
meta.WriteTime = wt;
auto& engine = ScriptEngine::Get();
if (!engine.IsInitialized())
{
meta.Error = "ScriptEngine not initialized";
return meta;
}
if (!ReadText(resolved, meta.Code))
{
meta.Error = "cannot open file";
BINAX_LOG_ERROR("ScriptSystem: cannot open '{}'", resolved);
return meta;
}
try
{
sol::state& lua = engine.GetState();
sol::environment env(lua, sol::create, lua.globals());
 sol::load_result loaded = LoadScriptChunk(lua, meta.Code, "@" + resolved);
if (!loaded.valid())
{
sol::error err = loaded;
meta.Error = err.what();
BINAX_LOG_ERROR("ScriptSystem: parse '{}': {}", resolved, meta.Error);
return meta;
}
sol::protected_function chunk = loaded;
env.set_on(chunk);
sol::protected_function_result res = chunk();
if (!res.valid())
{
    sol::error err = res;
    meta.Error = err.what();
    BINAX_LOG_ERROR("ScriptSystem: load '{}': {}", resolved, meta.Error);
    return meta;
}
sol::object propsObj = env["Properties"];
if (propsObj.is<sol::table>())
{
sol::table props = propsObj.as<sol::table>();
for (const auto& kv : props)
{
if (!kv.first.is<std::string>())
continue;
const std::string key = kv.first.as<std::string>();
ScriptProperty p;
if (ObjectToProperty(key, kv.second, p))
meta.Defaults.push_back(std::move(p));
else
BINAX_LOG_WARN("ScriptSystem: '{}': property '{}' has unsupported type, skipped",
resolved, key);
}
std::sort(meta.Defaults.begin(), meta.Defaults.end(),
[](const ScriptProperty& a, const ScriptProperty& b)
{ return a.Name < b.Name; });
}
meta.Valid = true;
}
catch (const std::exception& ex)
{
meta.Error = ex.what();
BINAX_LOG_ERROR("ScriptSystem: exception parsing '{}': {}", resolved, ex.what());
}
return meta;
}

void MergeProperties(ScriptComponent& sc, const ScriptMeta& meta)
{
std::vector<ScriptProperty> merged;
merged.reserve(meta.Defaults.size());
for (const ScriptProperty& def : meta.Defaults)
{
const ScriptProperty* keep = nullptr;
for (const ScriptProperty& cur : sc.Properties)
{
if (cur.Name == def.Name && cur.Type == def.Type)
{
keep = &cur;
break;
}
}
merged.push_back(keep ? *keep : def);
}
sc.Properties = std::move(merged);
}

bool Eligible(entt::registry& reg, entt::entity e)
{
if (!reg.valid(e) || !reg.all_of<ScriptComponent>(e))
return false;
if (reg.any_of<SystemEntityTag>(e))
return false;
if (const auto* flags = reg.try_get<EntityFlags>(e))
{
if (!flags->Enabled)
return false;
}
const auto& sc = reg.get<ScriptComponent>(e);
return !sc.ScriptPath.empty();
}

bool FailStart(entt::entity e, ScriptComponent& sc, const std::string& msg)
{
BINAX_LOG_ERROR("ScriptSystem: '{}' (entity {}): {}",
sc.ScriptPath, static_cast<uint32_t>(e), msg);
sc.RuntimeFailed = true;
sc.RuntimeActive = false;
sc.RuntimeError = msg;
ScriptRuntime rt;
rt.Failed = true;
rt.LastError = msg;
g_Runtime.emplace(e, std::move(rt));
return false;
}

bool StartOne(entt::registry& reg, entt::entity e)
{
if (g_Runtime.find(e) != g_Runtime.end())
return true;
auto& sc = reg.get<ScriptComponent>(e);
sc.RuntimeActive = false;
sc.RuntimeFailed = false;
sc.RuntimeError.clear();
ScriptMeta& meta = EnsureMeta(sc.ScriptPath, false);
MergeProperties(sc, meta);
if (!meta.Valid)
return FailStart(e, sc, meta.Error);
try
{
sol::state& lua = ScriptEngine::Get().GetState();
const std::string resolved = Paths::Resolve(sc.ScriptPath);
sol::environment env(lua, sol::create, lua.globals());
 sol::load_result loaded = LoadScriptChunk(lua, meta.Code, "@" + resolved);
if (!loaded.valid())
{
sol::error err = loaded;
return FailStart(e, sc, err.what());
}
sol::protected_function chunk = loaded;
env.set_on(chunk);
sol::protected_function_result res = chunk();
if (!res.valid())
{
    sol::error err = res;
    return FailStart(e, sc, err.what());
}
sol::table props = lua.create_table();
for (const ScriptProperty& p : sc.Properties)
FillProperty(props, p);
env["Properties"] = props;
ScriptRuntime rt;
rt.Env = env;
rt.Self = lua.create_table();
rt.Self["entity"] = ScriptEntity{e, &reg};
rt.OnStart   = env["OnStart"];
rt.OnUpdate  = env["OnUpdate"];
rt.OnDestroy = env["OnDestroy"];
rt.OnCollisionEnter = env["OnCollisionEnter"];
rt.OnCollisionStay  = env["OnCollisionStay"];
rt.OnCollisionExit  = env["OnCollisionExit"];
rt.OnTriggerEnter   = env["OnTriggerEnter"];
rt.OnTriggerStay    = env["OnTriggerStay"];
rt.OnTriggerExit    = env["OnTriggerExit"];
if (rt.OnStart.valid())
{
sol::protected_function_result r = rt.OnStart(rt.Self);
if (!r.valid())
{
sol::error err = r;
return FailStart(e, sc, err.what());
}
}
rt.Started = true;
sc.RuntimeActive = true;
g_Runtime.emplace(e, std::move(rt));
return true;
}
catch (const std::exception& ex)
{
return FailStart(e, sc, ex.what());
}
}

void StopRuntime(entt::registry& reg, entt::entity e, ScriptRuntime& rt)
{
if (rt.Started && !rt.Failed && rt.OnDestroy.valid() && reg.valid(e))
{
try
{
sol::protected_function_result r = rt.OnDestroy(rt.Self);
if (!r.valid())
{
sol::error err = r;
BINAX_LOG_ERROR("ScriptSystem: OnDestroy (entity {}): {}",
static_cast<uint32_t>(e), err.what());
}
}
catch (const std::exception& ex)
{
BINAX_LOG_ERROR("ScriptSystem: OnDestroy exception (entity {}): {}",
static_cast<uint32_t>(e), ex.what());
}
}
if (reg.valid(e) && reg.all_of<ScriptComponent>(e))
reg.get<ScriptComponent>(e).RuntimeActive = false;
}

void StopAll(entt::registry& reg)
{
for (auto& entry : g_Runtime)
StopRuntime(reg, entry.first, entry.second);
g_Runtime.clear();
}

const char* ContactPhaseName(PhysicsContactPhase phase)
{
switch (phase)
{
case PhysicsContactPhase::Added: return "added";
case PhysicsContactPhase::Persisted: return "persisted";
case PhysicsContactPhase::Removed: return "removed";
}
return "unknown";
}

void FailContactCallback(entt::registry& reg, entt::entity e, ScriptRuntime& rt,
const char* hook, const std::string& message)
{
rt.Failed = true;
rt.LastError = message;
if (reg.valid(e) && reg.all_of<ScriptComponent>(e))
{
auto& sc = reg.get<ScriptComponent>(e);
sc.RuntimeFailed = true;
sc.RuntimeError = message;
}
const std::string path = reg.valid(e) && reg.all_of<ScriptComponent>(e)
? reg.get<ScriptComponent>(e).ScriptPath
: std::string("?");
BINAX_LOG_ERROR("ScriptSystem: {} '{}' (entity {}): {}",
hook, path, static_cast<uint32_t>(e), message);
}

void DispatchContactSide(entt::registry& reg, entt::entity self, entt::entity other,
const PhysicsContactEvent& event, sol::state& lua)
{
if (!reg.valid(self) || self == other || !Eligible(reg, self))
return;
const auto it = g_Runtime.find(self);
if (it == g_Runtime.end() || !it->second.Started || it->second.Failed)
return;
ScriptRuntime& rt = it->second;

sol::protected_function* hook = nullptr;
const char* hookName = nullptr;
if (event.IsTrigger)
{
switch (event.Phase)
{
case PhysicsContactPhase::Added:
hook = &rt.OnTriggerEnter; hookName = "OnTriggerEnter"; break;
case PhysicsContactPhase::Persisted:
hook = &rt.OnTriggerStay; hookName = "OnTriggerStay"; break;
case PhysicsContactPhase::Removed:
hook = &rt.OnTriggerExit; hookName = "OnTriggerExit"; break;
}
}
else
{
switch (event.Phase)
{
case PhysicsContactPhase::Added:
hook = &rt.OnCollisionEnter; hookName = "OnCollisionEnter"; break;
case PhysicsContactPhase::Persisted:
hook = &rt.OnCollisionStay; hookName = "OnCollisionStay"; break;
case PhysicsContactPhase::Removed:
hook = &rt.OnCollisionExit; hookName = "OnCollisionExit"; break;
}
}
if (!hook || !hook->valid())
return;

try
{
sol::state_view view(lua);
sol::table contact = view.create_table();
contact["phase"] = ContactPhaseName(event.Phase);
contact["isTrigger"] = event.IsTrigger;
contact["point"] = event.Point;
contact["normal"] = event.Normal;
contact["penetrationDepth"] = event.PenetrationDepth;
contact["entityA"] = ScriptEntity{event.EntityA, &reg};
contact["entityB"] = ScriptEntity{event.EntityB, &reg};
contact["other"] = ScriptEntity{other, &reg};

sol::protected_function_result result = (*hook)(
rt.Self, ScriptEntity{other, &reg}, contact);
if (!result.valid())
{
sol::error err = result;
FailContactCallback(reg, self, rt, hookName, err.what());
}
}
catch (const std::exception& ex)
{
FailContactCallback(reg, self, rt, hookName, ex.what());
}
}

void HandlePhysicsContact(const PhysicsContactEvent& event)
{
entt::registry* reg = g_ContactRegistry;
if (!reg)
return;
auto& engine = ScriptEngine::Get();
if (!engine.IsInitialized())
return;
sol::state& lua = engine.GetState();
DispatchContactSide(*reg, event.EntityA, event.EntityB, event, lua);
DispatchContactSide(*reg, event.EntityB, event.EntityA, event, lua);
}
}

void ScriptSystem::Update(entt::registry& registry, float delta)
{
auto& engine = ScriptEngine::Get();
if (!engine.IsInitialized())
{
if (!g_Runtime.empty())
g_Runtime.clear();
g_WasSimulating = false;
return;
}
ScriptBindings::SetRegistry(&registry);
const bool simulating = PhysicsWorld::Get().IsSimulating();
if (!simulating)
{
g_ContactRegistry = nullptr;
if (g_WasSimulating)
{
const size_t count = g_Runtime.size();
StopAll(registry);
g_WasSimulating = false;
BINAX_LOG_INFO("ScriptSystem: stopped, {} runtime(s) destroyed", count);
}
return;
}
g_ContactRegistry = &registry;
if (g_ContactListenerId == 0)
g_ContactListenerId = PhysicsWorld::Get().AddContactListener(&HandlePhysicsContact);
const bool justStarted = !g_WasSimulating;
if (justStarted)
{
    g_WasSimulating = true;
    g_ScriptElapsed = 0.0f;
}
g_ScriptElapsed += delta;
ScriptBindings::SetFrameTime(delta, g_ScriptElapsed);
if (justStarted)
{
    std::vector<entt::entity> targets;
    for (auto e : registry.view<ScriptComponent>())
        targets.push_back(e);
    uint32_t started = 0;
    for (auto e : targets)
    {
        if (Eligible(registry, e) && StartOne(registry, e))
            ++started;
    }
    BINAX_LOG_INFO("ScriptSystem: simulation started, {} script(s) running", started);
}
for (auto it = g_Runtime.begin(); it != g_Runtime.end();)
{
const entt::entity e = it->first;
if (!Eligible(registry, e))
{
StopRuntime(registry, e, it->second);
it = g_Runtime.erase(it);
}
else
{
++it;
}
}
{
std::vector<entt::entity> targets;
for (auto e : registry.view<ScriptComponent>())
{
if (g_Runtime.find(e) == g_Runtime.end())
targets.push_back(e);
}
for (auto e : targets)
{
if (Eligible(registry, e))
StartOne(registry, e);
}
}
g_ReloadCheckTimer += delta;
if (g_AutoReload && g_ReloadCheckTimer >= kReloadCheckInterval)
{
    g_ReloadCheckTimer = 0.0f;
    std::vector<entt::entity> changed;
    for (const auto &entry : g_Runtime)
    {
        const entt::entity e = entry.first;
        if (!registry.valid(e) || !registry.all_of<ScriptComponent>(e))
            continue;
        const auto &sc = registry.get<ScriptComponent>(e);
        if (sc.ScriptPath.empty())
            continue;
        const std::string resolved = Paths::Resolve(sc.ScriptPath);
        const auto metaIt = g_Meta.find(resolved);
        if (metaIt == g_Meta.end())
            continue;
        if (FileWriteTime(resolved) != metaIt->second.WriteTime)
            changed.push_back(e);
    }
    for (auto e : changed)
    {
        const auto it = g_Runtime.find(e);
        if (it != g_Runtime.end())
        {
            StopRuntime(registry, e, it->second);
            g_Runtime.erase(it);
        }
        if (!registry.valid(e) || !registry.all_of<ScriptComponent>(e))
            continue;
        auto &sc = registry.get<ScriptComponent>(e);
        sc.RuntimeFailed = false;
        sc.RuntimeError.clear();
        ScriptMeta &meta = EnsureMeta(sc.ScriptPath, true);
        MergeProperties(sc, meta);
        BINAX_LOG_INFO("ScriptSystem: hot-reload '{}' (entity {})",
                       sc.ScriptPath, static_cast<uint32_t>(e));
        if (Eligible(registry, e))
            StartOne(registry, e);
    }
}
g_LastUpdateMs = 0.0;
for (auto& entry : g_Runtime)
{
const entt::entity e = entry.first;
ScriptRuntime& rt = entry.second;
if (!rt.Started || rt.Failed || !rt.OnUpdate.valid())
continue;
if (!registry.valid(e))
continue;
const std::string path = registry.all_of<ScriptComponent>(e)
? registry.get<ScriptComponent>(e).ScriptPath
: std::string("?");
try
{
    const auto t0 = std::chrono::steady_clock::now();
    sol::protected_function_result r = rt.OnUpdate(rt.Self, delta);
    const auto t1 = std::chrono::steady_clock::now();
    const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    rt.UpdateMs = ms;
    rt.TotalMs += ms;
    ++rt.Calls;
    g_LastUpdateMs += ms;
    if (!r.valid())
    {
        sol::error err = r;
        rt.Failed = true;
        rt.LastError = err.what();
        if (registry.valid(e) && registry.all_of<ScriptComponent>(e))
        {
            auto &sc = registry.get<ScriptComponent>(e);
            sc.RuntimeFailed = true;
            sc.RuntimeError = err.what();
        }
        BINAX_LOG_ERROR("ScriptSystem: OnUpdate '{}' (entity {}): {}",
                        path, static_cast<uint32_t>(e), err.what());
    }
}
catch (const std::exception& ex)
{
rt.Failed = true;
rt.LastError = ex.what();
if (registry.valid(e) && registry.all_of<ScriptComponent>(e))
{
auto& sc = registry.get<ScriptComponent>(e);
sc.RuntimeFailed = true;
sc.RuntimeError = ex.what();
}
BINAX_LOG_ERROR("ScriptSystem: OnUpdate exception '{}' (entity {}): {}",
path, static_cast<uint32_t>(e), ex.what());
}
}
}

bool ScriptSystem::RefreshProperties(entt::registry& registry, entt::entity entity)
{
if (!registry.valid(entity) || !registry.all_of<ScriptComponent>(entity))
return false;
auto& sc = registry.get<ScriptComponent>(entity);
if (sc.ScriptPath.empty())
{
sc.Properties.clear();
return true;
}
ScriptMeta& meta = EnsureMeta(sc.ScriptPath, true);
if (!meta.Valid)
return false;
MergeProperties(sc, meta);
return true;
}

int ScriptSystem::ReloadAll(entt::registry& registry)
{
g_Meta.clear();
const bool simulating = PhysicsWorld::Get().IsSimulating();
if (simulating)
StopAll(registry);
std::vector<entt::entity> targets;
for (auto e : registry.view<ScriptComponent>())
targets.push_back(e);
int refreshed = 0;
for (auto e : targets)
{
if (!registry.valid(e))
continue;
if (RefreshProperties(registry, e))
++refreshed;
}
if (simulating)
{
for (auto e : targets)
{
if (Eligible(registry, e))
StartOne(registry, e);
}
}
BINAX_LOG_INFO("ScriptSystem: reloaded {} script(s){}",
refreshed, simulating ? " (restarted)" : "");
return refreshed;
}

void ScriptSystem::Reset(entt::registry& registry)
{
Shutdown();
for (auto e : registry.view<ScriptComponent>())
{
auto& sc = registry.get<ScriptComponent>(e);
sc.RuntimeActive = false;
sc.RuntimeFailed = false;
sc.RuntimeError.clear();
}
}

void ScriptSystem::Shutdown()
{
if (g_ContactListenerId != 0)
{
PhysicsWorld::Get().RemoveContactListener(g_ContactListenerId);
g_ContactListenerId = 0;
}
g_ContactRegistry = nullptr;
g_Runtime.clear();
g_Meta.clear();
g_WasSimulating = false;
g_ScriptElapsed = 0.0f;
}

bool ScriptSystem::IsRunning(entt::entity entity)
{
const auto it = g_Runtime.find(entity);
return it != g_Runtime.end() && it->second.Started && !it->second.Failed;
}

std::string ScriptSystem::GetLastError(entt::entity entity)
{
    const auto it = g_Runtime.find(entity);
    return it != g_Runtime.end() ? it->second.LastError : std::string{};
}
void ScriptSystem::SetAutoReload(bool enabled)
{
    g_AutoReload = enabled;
    if (!enabled)
        g_ReloadCheckTimer = 0.0f;
}
bool ScriptSystem::IsAutoReloadEnabled()
{
    return g_AutoReload;
}
double ScriptSystem::GetLastUpdateMs()
{
    return PhysicsWorld::Get().IsSimulating() ? g_LastUpdateMs : 0.0;
}
uint32_t ScriptSystem::GetRunningCount()
{
    uint32_t n = 0;
    for (const auto &entry : g_Runtime)
    {
        if (entry.second.Started && !entry.second.Failed)
            ++n;
    }
    return n;
}
uint32_t ScriptSystem::GetFailedCount()
{
    uint32_t n = 0;
    for (const auto &entry : g_Runtime)
    {
        if (entry.second.Failed)
            ++n;
    }
    return n;
}
double ScriptSystem::GetUpdateMs(entt::entity entity)
{
    const auto it = g_Runtime.find(entity);
    return it != g_Runtime.end() ? it->second.UpdateMs : 0.0;
}
}
