#include "Input/InputActions.h"

#include "Core/Input.h"
#include "Utils/Log.h"
#include "Utils/Paths.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <filesystem>

namespace Binax
{
namespace
{

bool ModifiersSatisfied(std::uint32_t modifiers)
{
    if (modifiers & InputModifier_Shift)
    {
        if (!Input::IsKeyPressed(GLFW_KEY_LEFT_SHIFT) &&
            !Input::IsKeyPressed(GLFW_KEY_RIGHT_SHIFT))
            return false;
    }
    if (modifiers & InputModifier_Ctrl)
    {
        if (!Input::IsKeyPressed(GLFW_KEY_LEFT_CONTROL) &&
            !Input::IsKeyPressed(GLFW_KEY_RIGHT_CONTROL))
            return false;
    }
    if (modifiers & InputModifier_Alt)
    {
        if (!Input::IsKeyPressed(GLFW_KEY_LEFT_ALT) &&
            !Input::IsKeyPressed(GLFW_KEY_RIGHT_ALT))
            return false;
    }
    return true;
}

float BindingRawValue(const InputActionBinding& binding, const glm::vec2& mouseDelta)
{
    if (InputNames::IsKeyboardOrMouse(binding.Source) &&
        !ModifiersSatisfied(binding.Modifiers))
        return 0.0f;

    switch (binding.Source)
    {
    case InputBindingSource::Keyboard:
        return Input::IsKeyPressed(binding.Code) ? 1.0f : 0.0f;
    case InputBindingSource::MouseButton:
        return Input::IsMouseButtonPressed(binding.Code) ? 1.0f : 0.0f;
    case InputBindingSource::MouseAxis:
        switch (binding.Code)
        {
        case 0: return mouseDelta.x;
        case 1: return mouseDelta.y;
        case 2: return Input::GetScrollOffset().y;
        case 3: return Input::GetScrollOffset().x;
        default: return 0.0f;
        }
    case InputBindingSource::GamepadButton:
        return Input::IsGamepadButtonPressed(binding.Code, binding.Gamepad)
                   ? 1.0f : 0.0f;
    case InputBindingSource::GamepadAxis:
        return Input::GetGamepadAxis(binding.Code, binding.Gamepad);
    }
    return 0.0f;
}

float ApplyAxisDeadZone(float value, float deadZone)
{
    const float magnitude = std::abs(value);
    if (magnitude <= deadZone)
        return 0.0f;
    const float normalized =
        std::clamp((magnitude - deadZone) / std::max(1.0f - deadZone, 0.0001f),
                   0.0f, 1.0f);
    return value < 0.0f ? -normalized : normalized;
}

} // namespace

InputActions& InputActions::Get()
{
    static InputActions instance;
    return instance;
}

int InputActions::FindActionIndex(std::string_view name) const
{
    for (std::size_t i = 0; i < m_Map.Actions.size(); ++i)
        if (m_Map.Actions[i].Name == name)
            return static_cast<int>(i);
    return -1;
}

void InputActions::ResizeStates()
{
    m_States.assign(m_Map.Actions.size(), ActionState{});
}

bool InputActions::LoadDefault()
{
    const std::string path = Paths::Resolve(kDefaultInputMapPath);
    std::error_code ec;
    if (!std::filesystem::exists(Paths::FromUtf8(path), ec) || ec)
    {
        Unload();
        BINAX_LOG_INFO("InputActions: no default map at '{}'", kDefaultInputMapPath);
        return false;
    }
    return LoadFromFile(path);
}

bool InputActions::LoadFromFile(const std::string& path)
{
    InputActionMap map;
    std::string error;
    if (!InputActionMap::LoadFromFile(path, map, &error))
    {
        BINAX_LOG_ERROR("InputActions: failed to load '{}': {}", path, error);
        return false;
    }
    SetMap(map, path);
    BINAX_LOG_INFO("InputActions: loaded '{}' ({} actions, {} bindings)", path,
                   map.Actions.size(),
                   [&map]()
                   {
                       std::size_t count = 0;
                       for (const auto& action : map.Actions)
                           count += action.Bindings.size();
                       return count;
                   }());
    return true;
}

void InputActions::SetMap(const InputActionMap& map, const std::string& sourcePath)
{
    m_Map = map;
    m_SourcePath = sourcePath;
    m_HasPrevMousePosition = false;
    ResizeStates();
}

void InputActions::Unload()
{
    m_Map = InputActionMap{};
    m_Map.Name = "Unloaded";
    m_SourcePath.clear();
    m_States.clear();
    m_HasPrevMousePosition = false;
}

void InputActions::ResetState()
{
    for (ActionState& state : m_States)
    {
        state.Pressed = false;
        state.JustPressed = false;
        state.JustReleased = false;
        state.Value = 0.0f;
    }
    m_HasPrevMousePosition = false;
}

void InputActions::Update()
{
    if (m_States.size() != m_Map.Actions.size())
        ResizeStates();
    if (m_States.empty())
        return;

    const glm::vec2 mouse = Input::GetMousePosition();
    const glm::vec2 mouseDelta =
        m_HasPrevMousePosition ? mouse - m_PrevMousePosition : glm::vec2(0.0f);
    m_PrevMousePosition = mouse;
    m_HasPrevMousePosition = true;

    for (std::size_t i = 0; i < m_Map.Actions.size(); ++i)
    {
        const InputActionDefinition& action = m_Map.Actions[i];
        ActionState& state = m_States[i];
        const bool wasPressed = state.Pressed;

        float value = 0.0f;
        bool pressed = false;
        if (action.Type == InputActionType::Button)
        {
            const float threshold = std::max(action.DeadZone, 0.0001f);
            for (const InputActionBinding& binding : action.Bindings)
            {
                const float raw = BindingRawValue(binding, mouseDelta);
                if (raw != 0.0f &&
                    std::abs(raw * binding.Scale) >= threshold)
                {
                    pressed = true;
                    break;
                }
            }
            value = pressed ? 1.0f : 0.0f;
        }
        else
        {
            float sum = 0.0f;
            for (const InputActionBinding& binding : action.Bindings)
                sum += BindingRawValue(binding, mouseDelta) * binding.Scale;
            sum = std::clamp(sum, -1.0f, 1.0f);
            value = ApplyAxisDeadZone(sum, action.DeadZone);
            pressed = std::abs(value) > 1e-5f;
        }

        state.Value = value;
        state.Pressed = pressed;
        state.JustPressed = pressed && !wasPressed;
        state.JustReleased = !pressed && wasPressed;
    }
}

bool InputActions::HasAction(std::string_view name) const
{
    return FindActionIndex(name) >= 0;
}

bool InputActions::IsPressed(std::string_view name) const
{
    const int index = FindActionIndex(name);
    return index >= 0 && m_States[static_cast<std::size_t>(index)].Pressed;
}

bool InputActions::IsJustPressed(std::string_view name) const
{
    const int index = FindActionIndex(name);
    return index >= 0 && m_States[static_cast<std::size_t>(index)].JustPressed;
}

bool InputActions::IsJustReleased(std::string_view name) const
{
    const int index = FindActionIndex(name);
    return index >= 0 && m_States[static_cast<std::size_t>(index)].JustReleased;
}

float InputActions::GetValue(std::string_view name) const
{
    const int index = FindActionIndex(name);
    return index >= 0 ? m_States[static_cast<std::size_t>(index)].Value : 0.0f;
}

float InputActions::GetAxis(std::string_view name) const
{
    return GetValue(name);
}

} // namespace Binax
