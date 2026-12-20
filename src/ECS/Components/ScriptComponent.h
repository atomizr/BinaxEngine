#pragma once
#include <glm/glm.hpp>
#include <cstdint>
#include <string>
#include <vector>

namespace Binax {

enum class ScriptPropertyType : uint8_t
{
Bool = 0,
Int,
Float,
Vec3,
Color3,
String
};

struct ScriptProperty
{
std::string        Name;
ScriptPropertyType Type = ScriptPropertyType::Float;
bool        BoolValue   = false;
int         IntValue    = 0;
float       FloatValue  = 0.0f;
glm::vec3   Vec3Value   = glm::vec3(0.0f);
std::string StringValue;
};

struct ScriptComponent
{
std::string ScriptPath;
std::vector<ScriptProperty> Properties;

bool        RuntimeActive = false;
bool        RuntimeFailed = false;
std::string RuntimeError;
};

}