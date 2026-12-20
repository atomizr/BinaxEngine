#pragma once
#include <memory>
#include <string>

namespace sol { class state; }

namespace Binax {

class ScriptEngine
{
public:
static ScriptEngine& Get();

bool Init();
void Shutdown();
bool IsInitialized() const;



sol::state& GetState();


bool ExecuteFile(const std::string& path);


bool ExecuteString(const std::string& code,
const std::string& chunkName = "=(binax)");

~ScriptEngine();

private:
ScriptEngine();
ScriptEngine(const ScriptEngine&) = delete;
ScriptEngine& operator=(const ScriptEngine&) = delete;

struct Impl;
std::unique_ptr<Impl> m_Impl;
};

}