
#include "Input.h"
#include "Utils/Log.h"
#include <GLFW/glfw3.h>
#include <cmath>

static_assert(15 == GLFW_GAMEPAD_BUTTON_LAST + 1,
              "Input gamepad button table must match GLFW");
static_assert(6 == GLFW_GAMEPAD_AXIS_LAST + 1,
              "Input gamepad axis table must match GLFW");

namespace Binax {

std::array<bool, Input::kMaxKeys>     Input::s_KeyState{};
std::array<bool, Input::kMaxKeys>     Input::s_KeyJustPressed{};
std::array<bool, Input::kMaxKeys>     Input::s_KeyJustReleased{};
std::array<bool, Input::kMaxMouseBtn> Input::s_MouseState{};
std::array<bool, Input::kMaxMouseBtn> Input::s_MouseJustPressed{};
std::array<bool, Input::kMaxMouseBtn> Input::s_MouseJustReleased{};
std::array<bool, Input::kMaxGamepads> Input::s_GamepadConnected{};
std::array<std::array<bool, Input::kGamepadButtonCount>, Input::kMaxGamepads>
    Input::s_GamepadButtonState{};
std::array<std::array<bool, Input::kGamepadButtonCount>, Input::kMaxGamepads>
    Input::s_GamepadButtonJustPressed{};
std::array<std::array<bool, Input::kGamepadButtonCount>, Input::kMaxGamepads>
    Input::s_GamepadButtonJustReleased{};
std::array<std::array<float, Input::kGamepadAxisCount>, Input::kMaxGamepads>
    Input::s_GamepadAxisState{};
glm::vec2 Input::s_MousePosition = glm::vec2(0.0f);
glm::vec2 Input::s_ScrollOffset = glm::vec2(0.0f);
GLFWwindow* Input::s_Window = nullptr;
bool Input::s_FocusRegained = false;

void Input::Init()
{
    s_KeyState.fill(false);
    s_KeyJustPressed.fill(false);
    s_KeyJustReleased.fill(false);
    s_MouseState.fill(false);
    s_MouseJustPressed.fill(false);
    s_MouseJustReleased.fill(false);
    s_GamepadConnected.fill(false);
    for (int i = 0; i < kMaxGamepads; ++i)
    {
        s_GamepadButtonState[i].fill(false);
        s_GamepadButtonJustPressed[i].fill(false);
        s_GamepadButtonJustReleased[i].fill(false);
        s_GamepadAxisState[i].fill(0.0f);
    }
    s_FocusRegained = false;
}

void Input::Update()
{
    s_KeyJustPressed.fill(false);
    s_KeyJustReleased.fill(false);
    s_MouseJustPressed.fill(false);
    s_MouseJustReleased.fill(false);
    for (int i = 0; i < kMaxGamepads; ++i)
    {
        s_GamepadButtonJustPressed[i].fill(false);
        s_GamepadButtonJustReleased[i].fill(false);
    }
    s_ScrollOffset = glm::vec2(0.0f);
    
    
}

void Input::Shutdown()
{
    s_KeyState.fill(false);
    s_KeyJustPressed.fill(false);
    s_KeyJustReleased.fill(false);
    s_MouseState.fill(false);
    s_MouseJustPressed.fill(false);
    s_MouseJustReleased.fill(false);
    for (int i = 0; i < kMaxGamepads; ++i)
    {
        s_GamepadButtonState[i].fill(false);
        s_GamepadButtonJustPressed[i].fill(false);
        s_GamepadButtonJustReleased[i].fill(false);
        s_GamepadAxisState[i].fill(0.0f);
    }
    s_GamepadConnected.fill(false);
}

void Input::Reset()
{
    s_KeyState.fill(false);
    s_KeyJustPressed.fill(false);
    s_KeyJustReleased.fill(false);
    s_MouseState.fill(false);
    s_MouseJustPressed.fill(false);
    s_MouseJustReleased.fill(false);
    for (int i = 0; i < kMaxGamepads; ++i)
    {
        s_GamepadButtonState[i].fill(false);
        s_GamepadButtonJustPressed[i].fill(false);
        s_GamepadButtonJustReleased[i].fill(false);
        s_GamepadAxisState[i].fill(0.0f);
    }
    s_ScrollOffset = glm::vec2(0.0f);
}

bool Input::ConsumeFocusRegained()
{
    bool v = s_FocusRegained;
    s_FocusRegained = false;
    return v;
}

void Input::SetWindow(GLFWwindow* window)
{
    s_Window = window;
}

void Input::SetCursorMode(int mode)
{
    if (s_Window)
        glfwSetInputMode(s_Window, GLFW_CURSOR, mode);
}

int Input::GetCursorMode()
{
    if (s_Window)
        return glfwGetInputMode(s_Window, GLFW_CURSOR);
    return GLFW_CURSOR_NORMAL;
}

bool Input::IsKeyPressed(int key)
{
    return key >= 0 && key < kMaxKeys && s_KeyState[key];
}

bool Input::IsKeyJustPressed(int key)
{
    return key >= 0 && key < kMaxKeys && s_KeyJustPressed[key];
}

bool Input::IsKeyJustReleased(int key)
{
    return key >= 0 && key < kMaxKeys && s_KeyJustReleased[key];
}

bool Input::IsMouseButtonPressed(int button)
{
    return button >= 0 && button < kMaxMouseBtn && s_MouseState[button];
}

bool Input::IsMouseButtonJustPressed(int button)
{
    return button >= 0 && button < kMaxMouseBtn && s_MouseJustPressed[button];
}

bool Input::IsMouseButtonJustReleased(int button)
{
    return button >= 0 && button < kMaxMouseBtn && s_MouseJustReleased[button];
}

void Input::PollGamepads()
{
    const bool windowFocused =
        s_Window == nullptr ||
        glfwGetWindowAttrib(s_Window, GLFW_FOCUSED) == GLFW_TRUE;
    for (int pad = 0; pad < kMaxGamepads; ++pad)
    {
        GLFWgamepadstate state{};
        const bool isGamepad =
            glfwJoystickPresent(pad) == GLFW_TRUE &&
            glfwJoystickIsGamepad(pad) == GLFW_TRUE;
        const bool connected =
            windowFocused && isGamepad &&
            glfwGetGamepadState(pad, &state) == GLFW_TRUE;

        if (!connected)
        {
            if (s_GamepadConnected[pad])
            {
                s_GamepadConnected[pad] = false;
                BINAX_LOG_INFO("Gamepad {} disconnected", pad);
            }
            for (int b = 0; b < kGamepadButtonCount; ++b)
            {
                if (s_GamepadButtonState[pad][b])
                    s_GamepadButtonJustReleased[pad][b] = true;
                s_GamepadButtonState[pad][b] = false;
            }
            s_GamepadAxisState[pad].fill(0.0f);
            continue;
        }

        if (!s_GamepadConnected[pad])
        {
            s_GamepadConnected[pad] = true;
            const char* name = glfwGetGamepadName(pad);
            BINAX_LOG_INFO("Gamepad {} connected: {}", pad,
                           name ? name : "gamepad");
        }

        for (int b = 0; b < kGamepadButtonCount; ++b)
        {
            const bool down = state.buttons[b] == GLFW_PRESS;
            s_GamepadButtonJustPressed[pad][b] =
                down && !s_GamepadButtonState[pad][b];
            s_GamepadButtonJustReleased[pad][b] =
                !down && s_GamepadButtonState[pad][b];
            s_GamepadButtonState[pad][b] = down;
        }
        for (int a = 0; a < kGamepadAxisCount; ++a)
            s_GamepadAxisState[pad][a] = state.axes[a];
    }
}

bool Input::IsGamepadConnected(int gamepad)
{
    return gamepad >= 0 && gamepad < kMaxGamepads && s_GamepadConnected[gamepad];
}

int Input::GetGamepadCount()
{
    int count = 0;
    for (bool connected : s_GamepadConnected)
        if (connected)
            ++count;
    return count;
}

bool Input::IsGamepadButtonPressed(int button, int gamepad)
{
    if (button < 0 || button >= kGamepadButtonCount)
        return false;
    if (gamepad >= 0)
        return gamepad < kMaxGamepads && s_GamepadConnected[gamepad] &&
               s_GamepadButtonState[gamepad][button];
    for (int pad = 0; pad < kMaxGamepads; ++pad)
        if (s_GamepadConnected[pad] && s_GamepadButtonState[pad][button])
            return true;
    return false;
}

bool Input::IsGamepadButtonJustPressed(int button, int gamepad)
{
    if (button < 0 || button >= kGamepadButtonCount)
        return false;
    if (gamepad >= 0)
        return gamepad < kMaxGamepads && s_GamepadConnected[gamepad] &&
               s_GamepadButtonJustPressed[gamepad][button];
    for (int pad = 0; pad < kMaxGamepads; ++pad)
        if (s_GamepadConnected[pad] && s_GamepadButtonJustPressed[pad][button])
            return true;
    return false;
}

bool Input::IsGamepadButtonJustReleased(int button, int gamepad)
{
    if (button < 0 || button >= kGamepadButtonCount)
        return false;
    if (gamepad >= 0)
        return gamepad < kMaxGamepads && s_GamepadConnected[gamepad] &&
               s_GamepadButtonJustReleased[gamepad][button];
    for (int pad = 0; pad < kMaxGamepads; ++pad)
        if (s_GamepadConnected[pad] && s_GamepadButtonJustReleased[pad][button])
            return true;
    return false;
}

float Input::GetGamepadAxis(int axis, int gamepad)
{
    if (axis < 0 || axis >= kGamepadAxisCount)
        return 0.0f;
    if (gamepad >= 0)
        return (gamepad < kMaxGamepads && s_GamepadConnected[gamepad])
                   ? s_GamepadAxisState[gamepad][axis]
                   : 0.0f;

    float best = 0.0f;
    for (int pad = 0; pad < kMaxGamepads; ++pad)
    {
        if (!s_GamepadConnected[pad])
            continue;
        const float value = s_GamepadAxisState[pad][axis];
        if (std::abs(value) > std::abs(best))
            best = value;
    }
    return best;
}

glm::vec2 Input::GetMousePosition()
{
    return s_MousePosition;
}

float Input::GetMouseX() { return s_MousePosition.x; }
float Input::GetMouseY() { return s_MousePosition.y; }

void Input::SetMousePosition(const glm::vec2& pos)
{
    s_MousePosition = pos;
    if (s_Window)
        glfwSetCursorPos(s_Window, pos.x, pos.y);
}

void Input::KeyCallback(int key, int scancode, int action, int mods)
{
    (void)scancode;
    (void)mods;

    if (key < 0 || key >= kMaxKeys)
        return;

    if (action == GLFW_PRESS)
    {
        s_KeyState[key] = true;
        s_KeyJustPressed[key] = true;
    }
    else if (action == GLFW_RELEASE)
    {
        s_KeyState[key] = false;
        s_KeyJustReleased[key] = true;
    }
    else if (action == GLFW_REPEAT)
    {
        s_KeyState[key] = true;
    }
}

void Input::MouseButtonCallback(int button, int action, int mods)
{
    (void)mods;

    if (button < 0 || button >= kMaxMouseBtn)
        return;

    if (action == GLFW_PRESS)
    {
        s_MouseState[button] = true;
        s_MouseJustPressed[button] = true;
    }
    else if (action == GLFW_RELEASE)
    {
        s_MouseState[button] = false;
        s_MouseJustReleased[button] = true;
    }
}

void Input::CursorPosCallback(double xpos, double ypos)
{
    s_MousePosition.x = static_cast<float>(xpos);
    s_MousePosition.y = static_cast<float>(ypos);
}

void Input::ScrollCallback(double xoffset, double yoffset)
{
    s_ScrollOffset.x += static_cast<float>(xoffset);
    s_ScrollOffset.y += static_cast<float>(yoffset);
}

void Input::FocusCallback(int focused)
{
    if (focused == GLFW_FALSE)
    {
        Reset();
    }
    else
    {
        s_FocusRegained = true;
    }
}

} 
