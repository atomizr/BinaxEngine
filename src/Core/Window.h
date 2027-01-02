
#pragma once

#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <memory>
#include <string>

namespace Binax {

class Window
{
public:
    struct Props
    {
        std::string Title = "Binax Engine";
        uint32_t Width = 1920;   
        uint32_t Height = 1080;
        bool VSync = true;
        bool Resizable = true;
        bool Centered = true;
    };

    Window(const Props& props);
    ~Window();

    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    void Update();
    void SwapBuffers();
    void SetVSync(bool enabled);
    void ToggleFullscreen();
    void Maximize();
    // Restore a normal (non-maximized, non-fullscreen) client window and center
    // it on the primary monitor.  Used when returning to the Project Browser.
    void RestoreWindowed(uint32_t width, uint32_t height);
    void CenterOnPrimaryMonitor();
    bool IsFullscreen() const { return m_Fullscreen; }
    bool ShouldClose() const;
    void SetShouldClose(bool flag);

    uint32_t GetWidth() const { return m_Width; }
    uint32_t GetHeight() const { return m_Height; }
    
    
    float GetAspect() const
    {
        return (m_Height > 0)
                   ? static_cast<float>(m_Width) / static_cast<float>(m_Height)
                   : 1.0f;
    }
    GLFWwindow* GetGLFWWindow() const { return m_Window; }

    void SetEventCallbacks();

private:
    static void GlfwErrorCallback(int error, const char* description);

    GLFWwindow* m_Window;
    uint32_t m_Width, m_Height;
    std::string m_Title;
    bool m_VSync;
    bool m_Fullscreen = false;
    int  m_WindowedX = 0;
    int  m_WindowedY = 0;
    uint32_t m_WindowedWidth = 0;
    uint32_t m_WindowedHeight = 0;
    void* m_WindowIconBig = nullptr;
    void* m_WindowIconSmall = nullptr;
};

} 
