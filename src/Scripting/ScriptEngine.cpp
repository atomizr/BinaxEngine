#include "Scripting/ScriptEngine.h"
#include "Scripting/ScriptBindings.h"
#include <sol/sol.hpp>
#include "Scripting/ScriptSystem.h"
#include "Utils/Log.h"
#include "Utils/Paths.h"
#include "Utils/FileIO.h"
#include <cstdio>
#include <exception>
#include <string>

namespace Binax
{
namespace
{
int ScriptPanic(lua_State *L)
{
const char *msg = lua_tostring(L, -1);
BINAX_LOG_ERROR("ScriptEngine: unprotected Lua panic: {}",
msg ? msg : "unknown error");
throw sol::error(msg ? msg : "Lua panic");
}
int BinaxTraceback(lua_State *L)
{
    const char *msg = lua_tostring(L, 1);
    if (!msg)
    {
        if (luaL_callmeta(L, 1, "__tostring") && lua_type(L, -1) == LUA_TSTRING)
            return 1;
        msg = lua_pushfstring(L, "(error object is a %s value)", luaL_typename(L, 1));
    }
    luaL_traceback(L, L, msg, 1);
    return 1;
}
void InstallPrint(sol::state &lua)
{
lua.set_function("print", [](sol::this_state ts, sol::variadic_args args)
{
sol::state_view view(ts);
sol::protected_function tostring = view["tostring"];
std::string line;
bool first = true;
for (const auto &arg : args)
{
sol::object obj = arg;
sol::protected_function_result res = tostring(obj);
const std::string piece = res.valid()
? res.get<std::string>()
: std::string("<tostring error>");
if (!first)
line += '\t';
line += piece;
first = false;
}
BINAX_LOG_INFO("Lua: {}", line);
});
}
}

struct ScriptEngine::Impl
{
std::unique_ptr<sol::state> Lua;
bool Initialized = false;
};

ScriptEngine &ScriptEngine::Get()
{
static ScriptEngine instance;
return instance;
}

ScriptEngine::ScriptEngine() = default;

ScriptEngine::~ScriptEngine()
{
Shutdown();
}

bool ScriptEngine::IsInitialized() const
{
return m_Impl && m_Impl->Initialized && m_Impl->Lua;
}

sol::state &ScriptEngine::GetState()
{
return *m_Impl->Lua;
}

bool ScriptEngine::Init()
{
if (IsInitialized())
return true;
try
{
m_Impl = std::make_unique<Impl>();
m_Impl->Lua = std::make_unique<sol::state>();
sol::state &lua = *m_Impl->Lua;

lua.open_libraries(
sol::lib::base,
sol::lib::math,
sol::lib::string,
sol::lib::table,
sol::lib::utf8);

lua.set_panic(&ScriptPanic);



lua["dofile"] = sol::nil;
lua["loadfile"] = sol::nil;
lua["__binax_traceback"] = &BinaxTraceback;
sol::protected_function tracebackHandler = lua["__binax_traceback"];
sol::protected_function::set_default_handler(tracebackHandler);
lua["__binax_traceback"] = sol::nil;

InstallPrint(lua);
ScriptBindings::Register(lua);

m_Impl->Initialized = true;
BINAX_LOG_INFO("ScriptEngine: Lua {}.{}.{} + sol2 initialized "
"(libs: base, math, string, table, utf8; RTTI off)",
LUA_VERSION_MAJOR, LUA_VERSION_MINOR, LUA_VERSION_RELEASE);
return true;
}
catch (const std::exception &e)
{
BINAX_LOG_ERROR("ScriptEngine: init failed: {}", e.what());
m_Impl.reset();
return false;
}
}

void ScriptEngine::Shutdown()
{
    ScriptSystem::Shutdown();
    if (!m_Impl)
        return;
    if (m_Impl->Lua)
    {
        try
        {
            m_Impl->Lua->collect_garbage();
        }
        catch (const std::exception &e)
        {
            BINAX_LOG_WARN("ScriptEngine: GC on shutdown failed: {}", e.what());
        }
        m_Impl->Lua.reset();
    }
    m_Impl.reset();
    BINAX_LOG_INFO("ScriptEngine: shutdown");
}

bool ScriptEngine::ExecuteString(const std::string &code,
const std::string &chunkName)
{
if (!IsInitialized())
{
BINAX_LOG_WARN("ScriptEngine: ExecuteString failed - engine not initialized");
return false;
}
try
{
sol::state &lua = *m_Impl->Lua;
 const std::string resolvedChunk = chunkName.empty() ? std::string("=(binax)") : chunkName;
#if defined(BINAX_RUNTIME_ONLY)
 lua_State* L = lua.lua_state();
 const int status = luaL_loadbufferx(
     L, code.data(), code.size(), resolvedChunk.c_str(), "b");
 sol::load_result loaded(L, lua_gettop(L), 1, 1,
                         static_cast<sol::load_status>(status));
#else
 sol::load_result loaded = lua.load(code, resolvedChunk);
#endif
if (!loaded.valid())
{
sol::error err = loaded;
BINAX_LOG_ERROR("ScriptEngine: parse error: {}", err.what());
return false;
}
sol::protected_function fn = loaded;
sol::protected_function_result res = fn();
if (!res.valid())
{
sol::error err = res;
BINAX_LOG_ERROR("ScriptEngine: runtime error: {}", err.what());
return false;
}
return true;
}
catch (const std::exception &e)
{
BINAX_LOG_ERROR("ScriptEngine: exception: {}", e.what());
return false;
}
}

bool ScriptEngine::ExecuteFile(const std::string &path)
{
if (!IsInitialized())
{
BINAX_LOG_WARN("ScriptEngine: ExecuteFile failed - engine not initialized");
return false;
}
if (path.empty())
{
BINAX_LOG_WARN("ScriptEngine: ExecuteFile failed - empty path");
return false;
}
const std::string resolved = Paths::Resolve(path);
std::FILE *f = OpenFileUtf8(resolved);
if (!f)
{
BINAX_LOG_ERROR("ScriptEngine: cannot open '{}'", resolved);
return false;
}
std::string code;
char buf[4096];
size_t n = 0;
while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0)
code.append(buf, n);
const bool readError = std::ferror(f) != 0;
std::fclose(f);
if (readError)
{
BINAX_LOG_ERROR("ScriptEngine: read error on '{}'", resolved);
return false;
}
const bool ok = ExecuteString(code, "@" + resolved);
if (ok)
BINAX_LOG_INFO("ScriptEngine: executed '{}'", resolved);
return ok;
}
}
