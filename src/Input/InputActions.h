#pragma once

#include "Input/InputActionMap.h"

#include <glm/vec2.hpp>

#include <string>
#include <string_view>
#include <vector>

namespace Binax
{

// Runtime evaluation of the active .bxinput map. Call Update once per frame
// after glfwPollEvents and before gameplay/script logic.
class InputActions
{
public:
    static InputActions& Get();

    bool LoadDefault();
    bool LoadFromFile(const std::string& path);
    void SetMap(const InputActionMap& map, const std::string& sourcePath = {});
    void Unload();
    void Update();
    void ResetState();

    bool IsLoaded() const { return !m_SourcePath.empty() || !m_Map.Actions.empty(); }
    const std::string& GetSourcePath() const { return m_SourcePath; }
    const InputActionMap& GetMap() const { return m_Map; }
    bool HasAction(std::string_view name) const;

    bool IsPressed(std::string_view name) const;
    bool IsJustPressed(std::string_view name) const;
    bool IsJustReleased(std::string_view name) const;
    float GetValue(std::string_view name) const;
    float GetAxis(std::string_view name) const;

private:
    struct ActionState
    {
        bool Pressed = false;
        bool JustPressed = false;
        bool JustReleased = false;
        float Value = 0.0f;
    };

    int FindActionIndex(std::string_view name) const;
    void ResizeStates();

    InputActionMap m_Map;
    std::vector<ActionState> m_States;
    std::string m_SourcePath;
    glm::vec2 m_PrevMousePosition{ 0.0f };
    bool m_HasPrevMousePosition = false;
};

} // namespace Binax
