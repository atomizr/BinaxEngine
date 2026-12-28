#include "Input/InputActionMap.h"

#include "Utils/Paths.h"

#include <GLFW/glfw3.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <fstream>
#include <sstream>
#include <unordered_set>

namespace Binax
{
namespace
{

using json = nlohmann::json;

bool EqualsIgnoreCase(std::string_view a, std::string_view b)
{
    if (a.size() != b.size())
        return false;
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i])))
            return false;
    }
    return true;
}

bool Fail(std::string* error, const std::string& message)
{
    if (error)
        *error = message;
    return false;
}

bool ReadString(const json& j, const char* key, std::string& out)
{
    const auto it = j.find(key);
    if (it == j.end() || !it->is_string())
        return false;
    out = it->get<std::string>();
    return true;
}

bool ParseModifiers(const json& j, std::uint32_t& out, std::string& error)
{
    out = 0u;
    const auto it = j.find("modifiers");
    if (it == j.end())
        return true;
    if (!it->is_array())
    {
        error = "modifiers must be an array";
        return false;
    }
    for (const auto& entry : *it)
    {
        if (!entry.is_string())
        {
            error = "modifier names must be strings";
            return false;
        }
        const std::string name = entry.get<std::string>();
        if (EqualsIgnoreCase(name, "Shift"))
            out |= InputModifier_Shift;
        else if (EqualsIgnoreCase(name, "Ctrl") || EqualsIgnoreCase(name, "Control"))
            out |= InputModifier_Ctrl;
        else if (EqualsIgnoreCase(name, "Alt"))
            out |= InputModifier_Alt;
        else
        {
            error = "unknown modifier '" + name + "'";
            return false;
        }
    }
    return true;
}

json ModifiersToJson(std::uint32_t modifiers)
{
    json result = json::array();
    if (modifiers & InputModifier_Shift)
        result.push_back("Shift");
    if (modifiers & InputModifier_Ctrl)
        result.push_back("Ctrl");
    if (modifiers & InputModifier_Alt)
        result.push_back("Alt");
    return result;
}

const std::vector<InputCodeOption>& BuildKeys()
{
    static const std::vector<InputCodeOption> options = {
        {"A", GLFW_KEY_A}, {"B", GLFW_KEY_B}, {"C", GLFW_KEY_C}, {"D", GLFW_KEY_D},
        {"E", GLFW_KEY_E}, {"F", GLFW_KEY_F}, {"G", GLFW_KEY_G}, {"H", GLFW_KEY_H},
        {"I", GLFW_KEY_I}, {"J", GLFW_KEY_J}, {"K", GLFW_KEY_K}, {"L", GLFW_KEY_L},
        {"M", GLFW_KEY_M}, {"N", GLFW_KEY_N}, {"O", GLFW_KEY_O}, {"P", GLFW_KEY_P},
        {"Q", GLFW_KEY_Q}, {"R", GLFW_KEY_R}, {"S", GLFW_KEY_S}, {"T", GLFW_KEY_T},
        {"U", GLFW_KEY_U}, {"V", GLFW_KEY_V}, {"W", GLFW_KEY_W}, {"X", GLFW_KEY_X},
        {"Y", GLFW_KEY_Y}, {"Z", GLFW_KEY_Z},
        {"0", GLFW_KEY_0}, {"1", GLFW_KEY_1}, {"2", GLFW_KEY_2}, {"3", GLFW_KEY_3},
        {"4", GLFW_KEY_4}, {"5", GLFW_KEY_5}, {"6", GLFW_KEY_6}, {"7", GLFW_KEY_7},
        {"8", GLFW_KEY_8}, {"9", GLFW_KEY_9},
        {"F1", GLFW_KEY_F1}, {"F2", GLFW_KEY_F2}, {"F3", GLFW_KEY_F3},
        {"F4", GLFW_KEY_F4}, {"F5", GLFW_KEY_F5}, {"F6", GLFW_KEY_F6},
        {"F7", GLFW_KEY_F7}, {"F8", GLFW_KEY_F8}, {"F9", GLFW_KEY_F9},
        {"F10", GLFW_KEY_F10}, {"F11", GLFW_KEY_F11}, {"F12", GLFW_KEY_F12},
        {"Space", GLFW_KEY_SPACE}, {"Enter", GLFW_KEY_ENTER}, {"Tab", GLFW_KEY_TAB},
        {"Backspace", GLFW_KEY_BACKSPACE}, {"Escape", GLFW_KEY_ESCAPE},
        {"Insert", GLFW_KEY_INSERT}, {"Delete", GLFW_KEY_DELETE},
        {"Home", GLFW_KEY_HOME}, {"End", GLFW_KEY_END},
        {"PageUp", GLFW_KEY_PAGE_UP}, {"PageDown", GLFW_KEY_PAGE_DOWN},
        {"Up", GLFW_KEY_UP}, {"Down", GLFW_KEY_DOWN},
        {"Left", GLFW_KEY_LEFT}, {"Right", GLFW_KEY_RIGHT},
        {"LeftShift", GLFW_KEY_LEFT_SHIFT}, {"RightShift", GLFW_KEY_RIGHT_SHIFT},
        {"LeftControl", GLFW_KEY_LEFT_CONTROL}, {"RightControl", GLFW_KEY_RIGHT_CONTROL},
        {"LeftAlt", GLFW_KEY_LEFT_ALT}, {"RightAlt", GLFW_KEY_RIGHT_ALT},
        {"CapsLock", GLFW_KEY_CAPS_LOCK}, {"ScrollLock", GLFW_KEY_SCROLL_LOCK},
        {"NumLock", GLFW_KEY_NUM_LOCK}, {"PrintScreen", GLFW_KEY_PRINT_SCREEN},
        {"Pause", GLFW_KEY_PAUSE},
        {"Minus", GLFW_KEY_MINUS}, {"Equal", GLFW_KEY_EQUAL},
        {"LeftBracket", GLFW_KEY_LEFT_BRACKET}, {"RightBracket", GLFW_KEY_RIGHT_BRACKET},
        {"Backslash", GLFW_KEY_BACKSLASH}, {"Semicolon", GLFW_KEY_SEMICOLON},
        {"Apostrophe", GLFW_KEY_APOSTROPHE}, {"Grave", GLFW_KEY_GRAVE_ACCENT},
        {"Comma", GLFW_KEY_COMMA}, {"Period", GLFW_KEY_PERIOD}, {"Slash", GLFW_KEY_SLASH},
        {"Keypad0", GLFW_KEY_KP_0}, {"Keypad1", GLFW_KEY_KP_1},
        {"Keypad2", GLFW_KEY_KP_2}, {"Keypad3", GLFW_KEY_KP_3},
        {"Keypad4", GLFW_KEY_KP_4}, {"Keypad5", GLFW_KEY_KP_5},
        {"Keypad6", GLFW_KEY_KP_6}, {"Keypad7", GLFW_KEY_KP_7},
        {"Keypad8", GLFW_KEY_KP_8}, {"Keypad9", GLFW_KEY_KP_9},
        {"KeypadDecimal", GLFW_KEY_KP_DECIMAL}, {"KeypadDivide", GLFW_KEY_KP_DIVIDE},
        {"KeypadMultiply", GLFW_KEY_KP_MULTIPLY}, {"KeypadSubtract", GLFW_KEY_KP_SUBTRACT},
        {"KeypadAdd", GLFW_KEY_KP_ADD}, {"KeypadEnter", GLFW_KEY_KP_ENTER},
        {"KeypadEqual", GLFW_KEY_KP_EQUAL}
    };
    return options;
}

const std::vector<InputCodeOption>& BuildMouseButtons()
{
    static const std::vector<InputCodeOption> options = {
        {"Left", GLFW_MOUSE_BUTTON_LEFT}, {"Right", GLFW_MOUSE_BUTTON_RIGHT},
        {"Middle", GLFW_MOUSE_BUTTON_MIDDLE}, {"Button4", GLFW_MOUSE_BUTTON_4},
        {"Button5", GLFW_MOUSE_BUTTON_5}, {"Button6", GLFW_MOUSE_BUTTON_6},
        {"Button7", GLFW_MOUSE_BUTTON_7}, {"Button8", GLFW_MOUSE_BUTTON_8}
    };
    return options;
}

const std::vector<InputCodeOption>& BuildMouseAxes()
{
    static const std::vector<InputCodeOption> options = {
        {"X", 0}, {"Y", 1}, {"Wheel", 2}, {"WheelHorizontal", 3}
    };
    return options;
}

const std::vector<InputCodeOption>& BuildGamepadButtons()
{
    static const std::vector<InputCodeOption> options = {
        {"A", GLFW_GAMEPAD_BUTTON_A}, {"B", GLFW_GAMEPAD_BUTTON_B},
        {"X", GLFW_GAMEPAD_BUTTON_X}, {"Y", GLFW_GAMEPAD_BUTTON_Y},
        {"LeftBumper", GLFW_GAMEPAD_BUTTON_LEFT_BUMPER},
        {"RightBumper", GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER},
        {"Back", GLFW_GAMEPAD_BUTTON_BACK}, {"Start", GLFW_GAMEPAD_BUTTON_START},
        {"Guide", GLFW_GAMEPAD_BUTTON_GUIDE},
        {"LeftThumb", GLFW_GAMEPAD_BUTTON_LEFT_THUMB},
        {"RightThumb", GLFW_GAMEPAD_BUTTON_RIGHT_THUMB},
        {"DPadUp", GLFW_GAMEPAD_BUTTON_DPAD_UP},
        {"DPadRight", GLFW_GAMEPAD_BUTTON_DPAD_RIGHT},
        {"DPadDown", GLFW_GAMEPAD_BUTTON_DPAD_DOWN},
        {"DPadLeft", GLFW_GAMEPAD_BUTTON_DPAD_LEFT}
    };
    return options;
}

const std::vector<InputCodeOption>& BuildGamepadAxes()
{
    static const std::vector<InputCodeOption> options = {
        {"LeftX", GLFW_GAMEPAD_AXIS_LEFT_X}, {"LeftY", GLFW_GAMEPAD_AXIS_LEFT_Y},
        {"RightX", GLFW_GAMEPAD_AXIS_RIGHT_X}, {"RightY", GLFW_GAMEPAD_AXIS_RIGHT_Y},
        {"LeftTrigger", GLFW_GAMEPAD_AXIS_LEFT_TRIGGER},
        {"RightTrigger", GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER}
    };
    return options;
}

bool ParseAction(const json& j, InputActionDefinition& action, int actionIndex,
                 std::string& error)
{
    if (!j.is_object())
        return Fail(&error, "action " + std::to_string(actionIndex) + " must be an object");

    if (!ReadString(j, "name", action.Name) || action.Name.empty())
        return Fail(&error, "action " + std::to_string(actionIndex) + " has no name");

    std::string typeName;
    if (!ReadString(j, "type", typeName) ||
        !InputNames::ParseActionType(typeName, action.Type))
        return Fail(&error, "action '" + action.Name + "' has invalid type '" + typeName + "'");

    action.DeadZone = action.Type == InputActionType::Button ? 0.5f : 0.2f;
    const auto dz = j.find("deadZone");
    if (dz != j.end())
    {
        if (!dz->is_number())
            return Fail(&error, "action '" + action.Name + "' deadZone must be a number");
        action.DeadZone = dz->get<float>();
    }

    const auto bindings = j.find("bindings");
    if (bindings != j.end())
    {
        if (!bindings->is_array())
            return Fail(&error, "action '" + action.Name + "' bindings must be an array");
        for (const auto& bj : *bindings)
        {
            if (!bj.is_object())
                return Fail(&error, "action '" + action.Name + "' has a non-object binding");
            InputActionBinding binding;
            std::string sourceName, codeName;
            if (!ReadString(bj, "source", sourceName) ||
                !InputNames::ParseSource(sourceName, binding.Source))
                return Fail(&error, "action '" + action.Name + "' has invalid binding source '" +
                                    sourceName + "'");
            if (!ReadString(bj, "code", codeName) ||
                !InputNames::ParseCode(binding.Source, codeName, binding.Code))
                return Fail(&error, "action '" + action.Name + "' has invalid code '" +
                                    codeName + "'");
            binding.Scale = 1.0f;
            const auto scale = bj.find("scale");
            if (scale != bj.end())
            {
                if (!scale->is_number())
                    return Fail(&error, "action '" + action.Name + "' scale must be a number");
                binding.Scale = scale->get<float>();
            }
            binding.Gamepad = -1;
            const auto gamepad = bj.find("gamepad");
            if (gamepad != bj.end())
            {
                if (!gamepad->is_number_integer())
                    return Fail(&error, "action '" + action.Name + "' gamepad must be an integer");
                binding.Gamepad = gamepad->get<int>();
            }
            if (!ParseModifiers(bj, binding.Modifiers, error))
                return Fail(&error, "action '" + action.Name + "': " + error);
            action.Bindings.push_back(std::move(binding));
        }
    }
    return true;
}

} // namespace

InputActionDefinition* InputActionMap::Find(std::string_view name)
{
    for (auto& action : Actions)
        if (action.Name == name)
            return &action;
    return nullptr;
}

const InputActionDefinition* InputActionMap::Find(std::string_view name) const
{
    for (const auto& action : Actions)
        if (action.Name == name)
            return &action;
    return nullptr;
}

bool InputActionMap::Validate(const InputActionMap& map, std::string* error)
{
    if (map.Name.size() > 128)
        return Fail(error, "map name is too long (max 128)");
    if (static_cast<int>(map.Actions.size()) > kMaxInputActions)
        return Fail(error, "too many actions (max " + std::to_string(kMaxInputActions) + ")");

    std::unordered_set<std::string> actionNames;
    for (std::size_t i = 0; i < map.Actions.size(); ++i)
    {
        const InputActionDefinition& action = map.Actions[i];
        if (action.Name.empty())
            return Fail(error, "action " + std::to_string(i) + " has an empty name");
        if (action.Name.size() > 64)
            return Fail(error, "action '" + action.Name + "' name is too long (max 64)");
        if (!actionNames.insert(action.Name).second)
            return Fail(error, "duplicate action '" + action.Name + "'");
        if (action.Type != InputActionType::Button && action.Type != InputActionType::Axis)
            return Fail(error, "action '" + action.Name + "' has an invalid type");
        if (!std::isfinite(action.DeadZone) ||
            action.DeadZone < 0.0f || action.DeadZone >= 1.0f)
            return Fail(error, "action '" + action.Name + "' dead zone must be in [0, 1)");
        if (static_cast<int>(action.Bindings.size()) > kMaxBindingsPerAction)
            return Fail(error, "action '" + action.Name + "' has too many bindings");

        for (std::size_t j = 0; j < action.Bindings.size(); ++j)
        {
            const InputActionBinding& binding = action.Bindings[j];
            const int source = static_cast<int>(binding.Source);
            if (source < static_cast<int>(InputBindingSource::Keyboard) ||
                source > static_cast<int>(InputBindingSource::GamepadAxis))
                return Fail(error, "action '" + action.Name + "' binding " +
                                   std::to_string(j) + " has an invalid source");
            if (!std::isfinite(binding.Scale) || std::abs(binding.Scale) > 10000.0f)
                return Fail(error, "action '" + action.Name + "' binding " +
                                   std::to_string(j) + " has an invalid scale");
            if (binding.Gamepad < -1 || binding.Gamepad >= 16)
                return Fail(error, "action '" + action.Name + "' binding " +
                                   std::to_string(j) + " gamepad index must be -1..15");
            if (binding.Modifiers & ~(InputModifier_Shift | InputModifier_Ctrl |
                                      InputModifier_Alt))
                return Fail(error, "action '" + action.Name + "' binding " +
                                   std::to_string(j) + " has unknown modifiers");
            std::string codeName = InputNames::CodeName(binding.Source, binding.Code);
            int parsed = 0;
            if (codeName.empty() ||
                !InputNames::ParseCode(binding.Source, codeName, parsed) ||
                parsed != binding.Code)
                return Fail(error, "action '" + action.Name + "' binding " +
                                   std::to_string(j) + " has an invalid code");
        }
    }
    return true;
}

bool InputActionMap::LoadFromFile(const std::string& path, InputActionMap& out,
                                  std::string* error)
{
    std::ifstream file(Paths::FromUtf8(path), std::ios::binary);
    if (!file.is_open())
        return Fail(error, "cannot open input map '" + path + "'");

    json root;
    try
    {
        file >> root;
    }
    catch (const std::exception& e)
    {
        return Fail(error, "invalid JSON: " + std::string(e.what()));
    }

    if (!root.is_object())
        return Fail(error, "input map root must be an object");
    if (!root.contains("format") || !root["format"].is_string() ||
        root["format"].get<std::string>() != "bxinput")
        return Fail(error, "not a .bxinput file (format must be 'bxinput')");
    if (!root.contains("version") || !root["version"].is_number_integer())
        return Fail(error, "input map has no version");
    if (root["version"].get<int>() != 1)
        return Fail(error, "unsupported input map version " +
                               std::to_string(root["version"].get<int>()));
    if (!root.contains("actions") || !root["actions"].is_array())
        return Fail(error, "input map has no actions array");

    InputActionMap parsed;
    parsed.Name = "Input Map";
    ReadString(root, "name", parsed.Name);
    if (parsed.Name.size() > 128)
        return Fail(error, "map name is too long (max 128)");

    std::string actionError;
    int index = 0;
    for (const auto& aj : root["actions"])
    {
        InputActionDefinition action;
        if (!ParseAction(aj, action, index, actionError))
            return Fail(error, actionError);
        parsed.Actions.push_back(std::move(action));
        ++index;
    }
    if (!Validate(parsed, error))
        return false;
    out = std::move(parsed);
    return true;
}

bool InputActionMap::SaveToFile(const std::string& path, std::string* error) const
{
    if (!Validate(*this, error))
        return false;

    json root;
    root["format"] = "bxinput";
    root["version"] = 1;
    root["name"] = Name;
    root["actions"] = json::array();
    for (const InputActionDefinition& action : Actions)
    {
        json aj;
        aj["name"] = action.Name;
        aj["type"] = InputNames::ActionTypeName(action.Type);
        aj["deadZone"] = action.DeadZone;
        aj["bindings"] = json::array();
        for (const InputActionBinding& binding : action.Bindings)
        {
            json bj;
            bj["source"] = InputNames::SourceName(binding.Source);
            bj["code"] = InputNames::CodeName(binding.Source, binding.Code);
            bj["scale"] = binding.Scale;
            if (binding.Gamepad >= 0)
                bj["gamepad"] = binding.Gamepad;
            if (binding.Modifiers != 0u)
                bj["modifiers"] = ModifiersToJson(binding.Modifiers);
            aj["bindings"].push_back(std::move(bj));
        }
        root["actions"].push_back(std::move(aj));
    }

    std::ofstream file(Paths::FromUtf8(path), std::ios::binary | std::ios::trunc);
    if (!file.is_open())
        return Fail(error, "cannot write input map '" + path + "'");
    file << root.dump(2) << '\n';
    return true;
}

namespace InputNames
{

const char* ActionTypeName(InputActionType type)
{
    return type == InputActionType::Axis ? "Axis" : "Button";
}

bool ParseActionType(std::string_view name, InputActionType& out)
{
    if (EqualsIgnoreCase(name, "Button"))
    {
        out = InputActionType::Button;
        return true;
    }
    if (EqualsIgnoreCase(name, "Axis"))
    {
        out = InputActionType::Axis;
        return true;
    }
    return false;
}

const char* SourceName(InputBindingSource source)
{
    switch (source)
    {
    case InputBindingSource::Keyboard: return "Keyboard";
    case InputBindingSource::MouseButton: return "MouseButton";
    case InputBindingSource::MouseAxis: return "MouseAxis";
    case InputBindingSource::GamepadButton: return "GamepadButton";
    case InputBindingSource::GamepadAxis: return "GamepadAxis";
    }
    return "Keyboard";
}

bool ParseSource(std::string_view name, InputBindingSource& out)
{
    if (EqualsIgnoreCase(name, "Keyboard") || EqualsIgnoreCase(name, "Key"))
        out = InputBindingSource::Keyboard;
    else if (EqualsIgnoreCase(name, "MouseButton"))
        out = InputBindingSource::MouseButton;
    else if (EqualsIgnoreCase(name, "MouseAxis"))
        out = InputBindingSource::MouseAxis;
    else if (EqualsIgnoreCase(name, "GamepadButton"))
        out = InputBindingSource::GamepadButton;
    else if (EqualsIgnoreCase(name, "GamepadAxis"))
        out = InputBindingSource::GamepadAxis;
    else
        return false;
    return true;
}

const char* GamepadName(int gamepad)
{
    if (gamepad < 0)
        return "Any";
    static const std::array<std::string, 16> names = []()
    {
        std::array<std::string, 16> n;
        for (int i = 0; i < 16; ++i)
            n[i] = "Gamepad " + std::to_string(i);
        return n;
    }();
    if (gamepad >= 16)
        return "Any";
    return names[gamepad].c_str();
}

const std::vector<InputCodeOption>& KeyOptions() { return BuildKeys(); }
const std::vector<InputCodeOption>& MouseButtonOptions() { return BuildMouseButtons(); }
const std::vector<InputCodeOption>& MouseAxisOptions() { return BuildMouseAxes(); }
const std::vector<InputCodeOption>& GamepadButtonOptions() { return BuildGamepadButtons(); }
const std::vector<InputCodeOption>& GamepadAxisOptions() { return BuildGamepadAxes(); }

const std::vector<InputCodeOption>& OptionsFor(InputBindingSource source)
{
    switch (source)
    {
    case InputBindingSource::MouseButton: return MouseButtonOptions();
    case InputBindingSource::MouseAxis: return MouseAxisOptions();
    case InputBindingSource::GamepadButton: return GamepadButtonOptions();
    case InputBindingSource::GamepadAxis: return GamepadAxisOptions();
    case InputBindingSource::Keyboard:
    default: return KeyOptions();
    }
}

bool ParseCode(InputBindingSource source, std::string_view name, int& out)
{
    for (const InputCodeOption& option : OptionsFor(source))
    {
        if (EqualsIgnoreCase(option.Name, name))
        {
            out = option.Code;
            return true;
        }
    }
    return false;
}

std::string CodeName(InputBindingSource source, int code)
{
    for (const InputCodeOption& option : OptionsFor(source))
        if (option.Code == code)
            return option.Name;
    return {};
}

int FirstCode(InputBindingSource source)
{
    const auto& options = OptionsFor(source);
    return options.empty() ? 0 : options.front().Code;
}

bool IsGamepadSource(InputBindingSource source)
{
    return source == InputBindingSource::GamepadButton ||
           source == InputBindingSource::GamepadAxis;
}

bool IsKeyboardOrMouse(InputBindingSource source)
{
    return source == InputBindingSource::Keyboard ||
           source == InputBindingSource::MouseButton ||
           source == InputBindingSource::MouseAxis;
}

} // namespace InputNames

} // namespace Binax
