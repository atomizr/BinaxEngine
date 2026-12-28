#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Binax
{

inline constexpr const char* kDefaultInputMapPath = "resources/input.bxinput";
inline constexpr int kMaxInputActions = 256;
inline constexpr int kMaxBindingsPerAction = 64;

enum class InputActionType : int
{
    Button = 0,
    Axis = 1
};

enum class InputBindingSource : int
{
    Keyboard = 0,
    MouseButton = 1,
    MouseAxis = 2,
    GamepadButton = 3,
    GamepadAxis = 4
};

enum InputModifierBits : std::uint32_t
{
    InputModifier_None = 0u,
    InputModifier_Shift = 1u << 0,
    InputModifier_Ctrl = 1u << 1,
    InputModifier_Alt = 1u << 2
};

struct InputActionBinding
{
    InputBindingSource Source = InputBindingSource::Keyboard;
    int Code = 0;
    int Gamepad = -1;                 // -1 = any connected gamepad, otherwise 0..15
    float Scale = 1.0f;               // -1 / +1 for keyboard axes, sensitivity for sticks
    std::uint32_t Modifiers = 0u;     // keyboard/mouse bindings only
};

struct InputActionDefinition
{
    std::string Name;
    InputActionType Type = InputActionType::Button;
    float DeadZone = 0.5f;            // button threshold, or axis dead zone
    std::vector<InputActionBinding> Bindings;
};

// A versioned, device-independent action map stored as a .bxinput JSON asset.
struct InputActionMap
{
    std::string Name = "New Input Map";
    std::vector<InputActionDefinition> Actions;

    InputActionDefinition* Find(std::string_view name);
    const InputActionDefinition* Find(std::string_view name) const;
    bool HasAction(std::string_view name) const { return Find(name) != nullptr; }

    static bool LoadFromFile(const std::string& path, InputActionMap& out,
                             std::string* error = nullptr);
    bool SaveToFile(const std::string& path, std::string* error = nullptr) const;
    static bool Validate(const InputActionMap& map, std::string* error = nullptr);
};

struct InputCodeOption
{
    const char* Name;
    int Code;
};

// Device code tables shared by the serializer and the Input Actions editor.
namespace InputNames
{
    const char* ActionTypeName(InputActionType type);
    bool ParseActionType(std::string_view name, InputActionType& out);
    const char* SourceName(InputBindingSource source);
    bool ParseSource(std::string_view name, InputBindingSource& out);
    const char* GamepadName(int gamepad);       // "Any" for -1

    const std::vector<InputCodeOption>& KeyOptions();
    const std::vector<InputCodeOption>& MouseButtonOptions();
    const std::vector<InputCodeOption>& MouseAxisOptions();
    const std::vector<InputCodeOption>& GamepadButtonOptions();
    const std::vector<InputCodeOption>& GamepadAxisOptions();
    const std::vector<InputCodeOption>& OptionsFor(InputBindingSource source);

    bool ParseCode(InputBindingSource source, std::string_view name, int& out);
    std::string CodeName(InputBindingSource source, int code);
    int FirstCode(InputBindingSource source);
    bool IsGamepadSource(InputBindingSource source);
    bool IsKeyboardOrMouse(InputBindingSource source);
}

} // namespace Binax
