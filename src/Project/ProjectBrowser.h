#pragma once

#include <filesystem>
#include <string>
#include <vector>

struct GLFWwindow;

namespace Binax
{
class Window;

// The standalone start screen.  It owns a short-lived ImGui context, which is
// destroyed before EditorUI creates the editor context for the chosen project.
class ProjectBrowser
{
public:
    ProjectBrowser(Window& window, std::string initialMessage = {});
    ~ProjectBrowser();

    ProjectBrowser(const ProjectBrowser&) = delete;
    ProjectBrowser& operator=(const ProjectBrowser&) = delete;

    // Blocks until a project is chosen or the window is closed.  Returns an
    // absolute .bxproj path, or an empty string when the user quit.
    std::string Run();

private:
    enum class Page { List, Create, Import };

    void Draw();
    void DrawHeader();
    void DrawList();
    void DrawCreate();
    void DrawImport();
    void DrawDescriptionDialog();
    void DrawStatus();

    void EnterCreate();
    void EnterImport();
    void RefreshData();
    void OpenEntry(const std::filesystem::path& file);
    void SetMessage(std::string text, bool error = false);

    Window& m_Window;
    GLFWwindow* m_GlfwWindow = nullptr;
    Page m_Page = Page::List;
    std::string m_ChosenProject;
    std::string m_Message;
    bool m_MessageIsError = false;

    char m_Search[256] = {};
    int m_SortMode = 0;
    bool m_FavoritesOnly = false;
    double m_NextRefresh = 0.0;

    char m_CreateName[128] = {};
    char m_CreateBase[1024] = {};
    char m_CreateDescription[2048] = {};
    bool m_CreateOpenAfter = true;
    std::vector<std::string> m_Templates;
    int m_TemplateIndex = 0;
    bool m_TemplatesLoaded = false;

    char m_ImportPath[1024] = {};
    bool m_ImportOpenAfter = true;

    bool m_DescriptionDialogRequested = false;
    std::string m_DescriptionFile;
    std::string m_DescriptionError;
    float m_DpiScale = 1.0f;

};

} // namespace Binax
