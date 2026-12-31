#include <glad/glad.h>
#include "Project/ProjectBrowser.h"

#include "Core/Window.h"
#include "Project/ProjectLayout.h"
#include "Project/ProjectManager.h"
#include "Utils/Log.h"
#include "Utils/Paths.h"
#include "Utils/PlatformDialogs.h"

#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <iterator>
#include <stdexcept>
#include <unordered_set>

namespace Binax
{
namespace
{
namespace fs = std::filesystem;

std::string Lower(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return text;
}

std::string FormatDate(int64_t unixSeconds)
{
    if (unixSeconds <= 0)
        return "Never";
    const std::time_t value = static_cast<std::time_t>(unixSeconds);
    std::tm local = {};
#ifdef _WIN32
    localtime_s(&local, &value);
#else
    localtime_r(&value, &local);
#endif
    char buffer[64] = {};
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M", &local);
    return buffer;
}

fs::path DefaultBaseDirectory()
{
    std::error_code ec;
#ifdef _WIN32
    const char* home = std::getenv("USERPROFILE");
#else
    const char* home = std::getenv("HOME");
#endif
    fs::path base = home && *home ? Paths::FromUtf8(home) : fs::current_path(ec);
    const fs::path documents = base / "Documents";
    if (fs::is_directory(documents, ec) && !ec)
        base = documents;
    base /= "Binax Projects";
    fs::create_directories(base, ec);
    return base;
}

void ApplyBrowserStyle(float dpiScale)
{
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 0.0f;
    style.ChildRounding = 8.0f;
    style.FrameRounding = 6.0f;
    style.GrabRounding = 6.0f;
    style.PopupRounding = 8.0f;
    style.WindowPadding = ImVec2(24.0f, 20.0f);
    style.FramePadding = ImVec2(10.0f, 6.0f);
    style.ItemSpacing = ImVec2(10.0f, 8.0f);
    style.ChildBorderSize = 1.0f;
    style.WindowBorderSize = 0.0f;

    ImVec4* c = style.Colors;
    c[ImGuiCol_Text] = ImVec4(0.92f, 0.95f, 0.99f, 1.0f);
    c[ImGuiCol_TextDisabled] = ImVec4(0.55f, 0.62f, 0.72f, 1.0f);
    c[ImGuiCol_WindowBg] = ImVec4(0.055f, 0.067f, 0.095f, 1.0f);
    c[ImGuiCol_ChildBg] = ImVec4(0.085f, 0.105f, 0.145f, 0.94f);
    c[ImGuiCol_PopupBg] = ImVec4(0.09f, 0.11f, 0.15f, 0.98f);
    c[ImGuiCol_Border] = ImVec4(0.20f, 0.27f, 0.36f, 0.9f);
    c[ImGuiCol_FrameBg] = ImVec4(0.11f, 0.14f, 0.19f, 1.0f);
    c[ImGuiCol_FrameBgHovered] = ImVec4(0.15f, 0.20f, 0.27f, 1.0f);
    c[ImGuiCol_FrameBgActive] = ImVec4(0.18f, 0.24f, 0.33f, 1.0f);
    c[ImGuiCol_Button] = ImVec4(0.14f, 0.22f, 0.32f, 1.0f);
    c[ImGuiCol_ButtonHovered] = ImVec4(0.18f, 0.34f, 0.50f, 1.0f);
    c[ImGuiCol_ButtonActive] = ImVec4(0.16f, 0.42f, 0.62f, 1.0f);
    c[ImGuiCol_Header] = ImVec4(0.16f, 0.26f, 0.36f, 0.85f);
    c[ImGuiCol_HeaderHovered] = ImVec4(0.20f, 0.35f, 0.48f, 0.90f);
    c[ImGuiCol_HeaderActive] = ImVec4(0.22f, 0.42f, 0.58f, 1.0f);
    c[ImGuiCol_CheckMark] = ImVec4(0.35f, 0.78f, 0.98f, 1.0f);
    c[ImGuiCol_SliderGrab] = ImVec4(0.35f, 0.72f, 0.95f, 1.0f);
    c[ImGuiCol_ScrollbarBg] = ImVec4(0.055f, 0.067f, 0.095f, 0.6f);
    c[ImGuiCol_ScrollbarGrab] = ImVec4(0.21f, 0.30f, 0.40f, 1.0f);
    c[ImGuiCol_TitleBg] = ImVec4(0.055f, 0.067f, 0.095f, 1.0f);
    c[ImGuiCol_TitleBgActive] = ImVec4(0.055f, 0.067f, 0.095f, 1.0f);
    if (dpiScale > 0.0f && dpiScale != 1.0f)
        style.ScaleAllSizes(dpiScale);
}

const char* const kSortLabels[] = {
    "Last modified", "Name", "Folder size", "Favorites first"};

} // namespace

ProjectBrowser::ProjectBrowser(Window& window, std::string initialMessage)
    : m_Window(window), m_GlfwWindow(window.GetGLFWWindow())
{
    if (!initialMessage.empty())
        SetMessage(std::move(initialMessage), true);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr; // the browser never persists its own layout
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigWindowsMoveFromTitleBarOnly = true;

    float scaleX = 1.0f, scaleY = 1.0f;
    glfwGetWindowContentScale(m_GlfwWindow, &scaleX, &scaleY);
    m_DpiScale = std::clamp(std::max(scaleX, scaleY), 1.0f, 3.0f);
    ApplyBrowserStyle(m_DpiScale);

    const std::string fontPath =
        Paths::Resolve("resources/fonts/EditorFont.ttf");
    std::error_code ec;
    if (fs::is_regular_file(Paths::FromUtf8(fontPath), ec) && !ec)
    {
        if (!io.Fonts->AddFontFromFileTTF(fontPath.c_str(), 17.0f * m_DpiScale))
            io.Fonts->AddFontDefault();
    }
    else
    {
        io.Fonts->AddFontDefault();
    }

    if (!ImGui_ImplGlfw_InitForOpenGL(m_GlfwWindow, true))
        throw std::runtime_error("Project Browser: ImGui GLFW init failed");
    if (!ImGui_ImplOpenGL3_Init("#version 460"))
        throw std::runtime_error("Project Browser: ImGui OpenGL init failed");
}

ProjectBrowser::~ProjectBrowser()
{
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
}

void ProjectBrowser::SetMessage(std::string text, bool error)
{
    m_Message = std::move(text);
    m_MessageIsError = error;
}

void ProjectBrowser::RefreshData()
{
    ProjectManager::Get().Refresh();
}

void ProjectBrowser::EnterCreate()
{
    m_Page = Page::Create;
    m_Templates = ProjectManager::Get().ListTemplates();
    m_TemplatesLoaded = true;
    if (m_TemplateIndex < 0 || m_TemplateIndex >= static_cast<int>(m_Templates.size()))
        m_TemplateIndex = 0;
    if (m_CreateBase[0] == '\0')
    {
        const std::string base = Paths::ToUtf8(DefaultBaseDirectory());
        std::snprintf(m_CreateBase, sizeof(m_CreateBase), "%s", base.c_str());
    }
}

void ProjectBrowser::EnterImport()
{
    m_Page = Page::Import;
}

std::string ProjectBrowser::Run()
{
    RefreshData();
    while (!m_Window.ShouldClose() && m_ChosenProject.empty())
    {
        m_Window.Update();
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) &&
            !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId |
                                             ImGuiPopupFlags_AnyPopupLevel))
        {
            if (m_Page == Page::List)
                m_Window.SetShouldClose(true);
            else
                m_Page = Page::List;
        }
        Draw();
        ImGui::Render();

        int width = 0, height = 0;
        glfwGetFramebufferSize(m_GlfwWindow, &width, &height);
        glViewport(0, 0, width, height);
        glClearColor(0.035f, 0.045f, 0.065f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        m_Window.SwapBuffers();
    }
    return m_ChosenProject;
}

void ProjectBrowser::Draw()
{
    // Fill the GLFW client area exactly.  DisplaySize is in logical desktop
    // units; the OpenGL backend maps it to the (possibly HiDPI) framebuffer.
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize, ImGuiCond_Always);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration |
                                   ImGuiWindowFlags_NoMove |
                                   ImGuiWindowFlags_NoResize |
                                   ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(36.0f, 26.0f));
    if (ImGui::Begin("Binax Project Browser", nullptr, flags))
    {
        DrawHeader();
        DrawStatus();
        ImGui::BeginChild("##BrowserBody", ImVec2(0.0f, 0.0f), false,
                          ImGuiWindowFlags_NoSavedSettings);
        switch (m_Page)
        {
        case Page::List: DrawList(); break;
        case Page::Create: DrawCreate(); break;
        case Page::Import: DrawImport(); break;
        }
        ImGui::EndChild();
        DrawDescriptionDialog();
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

void ProjectBrowser::DrawHeader()
{
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.35f, 0.78f, 0.98f, 1.0f));
    ImGui::TextUnformatted("BINAX ENGINE");
    ImGui::PopStyleColor();
    ImGui::SameLine();
    ImGui::TextDisabled("/ PROJECT MANAGEMENT");

    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.95f, 0.97f, 1.0f, 1.0f));
    ImGui::TextUnformatted("Project Browser");
    ImGui::PopStyleColor();
    ImGui::SameLine();

    const float buttonWidth = 136.0f * m_DpiScale;
    ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x -
                    buttonWidth * 2.0f - ImGui::GetStyle().ItemSpacing.x);
    if (ImGui::Button("Create Project", ImVec2(buttonWidth, 34.0f * m_DpiScale)))
        EnterCreate();
    ImGui::SameLine();
    if (ImGui::Button("Import Project", ImVec2(buttonWidth, 34.0f * m_DpiScale)))
        EnterImport();
    ImGui::Spacing();
    ImGui::Separator();
}

void ProjectBrowser::DrawStatus()
{
    if (!m_Message.empty())
    {
        const ImVec4 color = m_MessageIsError
            ? ImVec4(1.0f, 0.47f, 0.43f, 1.0f)
            : ImVec4(0.48f, 0.82f, 0.62f, 1.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, color);
        ImGui::TextWrapped("%s", m_Message.c_str());
        ImGui::PopStyleColor();
        ImGui::Spacing();
    }
}

void ProjectBrowser::DrawList()
{
    ProjectManager& manager = ProjectManager::Get();
    const auto& projects = manager.GetProjects();

    // Search, filters and sorting -------------------------------------------
    ImGui::SetNextItemWidth(360.0f);
    ImGui::InputTextWithHint("##ProjectSearch", "Search name or description...",
                             m_Search, sizeof(m_Search));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(220.0f);
    ImGui::Combo("##ProjectSort", &m_SortMode, kSortLabels,
                 static_cast<int>(std::size(kSortLabels)));
    ImGui::SameLine();
    ImGui::Checkbox("Favorites only", &m_FavoritesOnly);
    ImGui::SameLine();
    if (ImGui::Button("Refresh"))
    {
        RefreshData();
        m_Message.clear();
    }
    ImGui::SameLine();
    if (ImGui::Button("Reload sizes"))
    {
        std::vector<fs::path> files;
        for (const ProjectEntry& entry : manager.GetProjects())
            files.push_back(entry.file);
        for (const fs::path& file : files)
        {
            manager.InvalidateSize(file);
        }
        manager.Refresh();
    }

    bool anyScanning = false;
    for (const ProjectEntry& entry : projects)
        if (entry.size && entry.size->scanning)
            anyScanning = true;
    if (anyScanning)
    {
        ImGui::SameLine();
        ImGui::TextDisabled("Scanning project folders...");
    }
    ImGui::Spacing();

    const std::string query = Lower(m_Search);
    std::vector<size_t> visible;
    for (size_t i = 0; i < projects.size(); ++i)
    {
        const ProjectEntry& entry = projects[i];
        if (m_FavoritesOnly && !entry.favorite)
            continue;
        if (!query.empty())
        {
            if (Lower(entry.name).find(query) == std::string::npos &&
                Lower(entry.description).find(query) == std::string::npos)
                continue;
        }
        visible.push_back(i);
    }

    std::stable_sort(visible.begin(), visible.end(), [&](size_t a, size_t b) {
        const ProjectEntry& left = projects[a];
        const ProjectEntry& right = projects[b];
        switch (m_SortMode)
        {
        case 1:
            return Lower(left.name) < Lower(right.name);
        case 2:
        {
            const uint64_t ls = left.size ? left.size->totalBytes : 0;
            const uint64_t rs = right.size ? right.size->totalBytes : 0;
            if (ls != rs) return ls > rs;
            return Lower(left.name) < Lower(right.name);
        }
        case 3:
            if (left.favorite != right.favorite) return left.favorite;
            if (left.lastOpenedUnix != right.lastOpenedUnix)
                return left.lastOpenedUnix > right.lastOpenedUnix;
            return Lower(left.name) < Lower(right.name);
        default:
            if (left.modifiedUnix != right.modifiedUnix)
                return left.modifiedUnix > right.modifiedUnix;
            return Lower(left.name) < Lower(right.name);
        }
    });

    if (projects.empty())
    {
        ImGui::Dummy(ImVec2(0.0f, 40.0f));
        ImGui::TextWrapped("No projects yet. Create a new Binax project from a template, "
                           "or import an existing .bxproj file.");
        ImGui::Spacing();
        if (ImGui::Button("Create Project", ImVec2(160.0f, 36.0f)))
            EnterCreate();
        ImGui::SameLine();
        if (ImGui::Button("Import Project", ImVec2(160.0f, 36.0f)))
            EnterImport();
        return;
    }
    if (visible.empty())
    {
        ImGui::Dummy(ImVec2(0.0f, 30.0f));
        ImGui::TextDisabled("No projects match the current search and filters.");
        return;
    }

    // Cards -----------------------------------------------------------------
    ImGui::BeginChild("##ProjectList", ImVec2(0.0f, 0.0f), false,
                      ImGuiWindowFlags_NoSavedSettings);
    const float width = ImGui::GetContentRegionAvail().x;
    for (size_t index : visible)
    {
        ProjectEntry& entry = const_cast<ProjectEntry&>(projects[index]);
        ImGui::PushID(static_cast<int>(index));
        ImGui::BeginChild("##ProjectCard", ImVec2(width, 184.0f * m_DpiScale), true,
                          ImGuiWindowFlags_NoSavedSettings);

        const ImVec4 accent = entry.missing
            ? ImVec4(1.0f, 0.45f, 0.40f, 1.0f)
            : ImVec4(0.93f, 0.96f, 1.0f, 1.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, accent);
        ImGui::TextWrapped("%s", entry.name.empty() ? "(untitled)" : entry.name.c_str());
        ImGui::PopStyleColor();
        ImGui::SameLine();
        if (entry.favorite)
        {
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.78f, 0.32f, 1.0f));
            ImGui::TextUnformatted("FAVORITE");
            ImGui::PopStyleColor();
        }
        if (entry.missing)
        {
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.45f, 0.40f, 1.0f));
            ImGui::TextUnformatted("MISSING");
            ImGui::PopStyleColor();
        }
        else if (!entry.valid)
        {
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.62f, 0.35f, 1.0f));
            ImGui::TextUnformatted("INVALID");
            ImGui::PopStyleColor();
        }

        if (entry.missing)
            ImGui::TextWrapped("The project file was not found at its saved location.");
        else if (!entry.valid)
            ImGui::TextWrapped("%s", entry.error.c_str());
        else if (entry.description.empty())
            ImGui::TextDisabled("No description");
        else
            ImGui::TextWrapped("%s", entry.description.c_str());
        ImGui::TextDisabled("%s", Paths::ToUtf8(entry.file).c_str());

        if (entry.missing)
        {
            ImGui::TextDisabled("Folder size, modification date and engine version are unavailable.");
        }
        else
        {
            manager.RequestSize(entry.file);
            const ProjectSizeState* size = entry.size.get();
            if (size && size->scanning)
                ImGui::TextDisabled("Folder size: scanning...");
            else if (size && size->ready)
            {
                ImGui::Text("Folder: %s  |  without Cache: %s  |  Cache: %s",
                            ProjectManager::FormatBytes(size->totalBytes).c_str(),
                            ProjectManager::FormatBytes(size->withoutCacheBytes).c_str(),
                            ProjectManager::FormatBytes(size->cacheBytes).c_str());
                if (!size->error.empty())
                {
                    ImGui::SameLine();
                    ImGui::TextDisabled("(%s)", size->error.c_str());
                }
            }
            else
                ImGui::TextDisabled("Folder size: waiting for background scan...");
            ImGui::Text("Modified: %s  |  Engine: %s  |  Last opened: %s",
                        FormatDate(entry.modifiedUnix).c_str(),
                        entry.engineVersion.c_str(),
                        FormatDate(entry.lastOpenedUnix).c_str());
        }

        ImGui::Spacing();
        if (entry.missing)
        {
            if (ImGui::Button("Relink...", ImVec2(100.0f, 0.0f)))
            {
                fs::path selected;
                if (Platform::SelectProjectFile("Locate project file", entry.root, selected))
                {
                    std::string error;
                    if (manager.Rebind(entry.file, selected, error))
                        SetMessage("Project relinked to " + Paths::ToUtf8(selected));
                    else
                        SetMessage(error, true);
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Remove from list", ImVec2(140.0f, 0.0f)))
            {
                std::string error;
                if (!manager.RemoveFromList(entry.file, error))
                    SetMessage(error, true);
            }
        }
        else
        {
            ImGui::BeginDisabled(!entry.valid);
            if (ImGui::Button("Open", ImVec2(100.0f, 0.0f)))
                OpenEntry(entry.file);
            ImGui::EndDisabled();
            ImGui::SameLine();
            if (ImGui::Button("Show Folder", ImVec2(112.0f, 0.0f)))
                Platform::RevealInFileManager(entry.file);
            ImGui::SameLine();
            if (ImGui::Button(entry.favorite ? "Unpin" : "Pin", ImVec2(74.0f, 0.0f)))
            {
                std::string error;
                if (!manager.ToggleFavorite(entry.file, error))
                    SetMessage(error, true);
            }
            ImGui::SameLine();
            if (ImGui::Button("Edit Description", ImVec2(140.0f, 0.0f)))
            {
                m_DescriptionFile = Paths::ToUtf8(entry.file);
                m_DescriptionError.clear();
                m_DescriptionDialogRequested = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("Rebuild Cache", ImVec2(124.0f, 0.0f)))
            {
                std::string error;
                if (manager.RebuildCache(entry.file, error))
                {
                    manager.InvalidateSize(entry.file);
                    manager.Refresh();
                    SetMessage("Cache rebuilt for " + entry.name);
                }
                else
                    SetMessage(error, true);
            }
            ImGui::SameLine();
            if (ImGui::Button("Remove from list", ImVec2(140.0f, 0.0f)))
            {
                std::string error;
                if (manager.RemoveFromList(entry.file, error))
                    SetMessage("Removed from the list. Project files were not deleted.");
                else
                    SetMessage(error, true);
            }
        }
        ImGui::EndChild();
        ImGui::PopID();
        ImGui::Dummy(ImVec2(0.0f, 3.0f));
    }
    ImGui::EndChild();
}

void ProjectBrowser::DrawCreate()
{
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.93f, 0.96f, 1.0f, 1.0f));
    ImGui::TextUnformatted("Create Project");
    ImGui::PopStyleColor();
    ImGui::TextDisabled("Start from an installed BinaxEngine template.");
    ImGui::Spacing();

    ImGui::SetNextItemWidth(430.0f);
    ImGui::InputText("Project name", m_CreateName, sizeof(m_CreateName));

    std::string nameError;
    const bool nameValid =
        ProjectManager::ValidateProjectName(m_CreateName, nameError);
    if (m_CreateName[0] != '\0' && !nameValid)
        ImGui::TextColored(ImVec4(1.0f, 0.47f, 0.43f, 1.0f), "%s", nameError.c_str());

    ImGui::SetNextItemWidth(600.0f);
    ImGui::InputText("Base directory", m_CreateBase, sizeof(m_CreateBase));
    ImGui::SameLine();
    if (ImGui::Button("Browse..."))
    {
        fs::path selected;
        if (Platform::SelectDirectory("Select base directory",
                                      Paths::FromUtf8(m_CreateBase), selected))
            std::snprintf(m_CreateBase, sizeof(m_CreateBase), "%s",
                          Paths::ToUtf8(selected).c_str());
    }

    const fs::path target = Paths::FromUtf8(m_CreateBase) /
                            Paths::FromUtf8(m_CreateName);
    ImGui::TextDisabled("Project path:");
    ImGui::SameLine();
    ImGui::TextWrapped("%s", Paths::ToUtf8(target).c_str());

    ImGui::SetNextItemWidth(680.0f);
    ImGui::InputTextMultiline("Description", m_CreateDescription,
                              sizeof(m_CreateDescription),
                              ImVec2(680.0f, 84.0f));

    if (!m_TemplatesLoaded)
        EnterCreate();
    if (m_Templates.empty())
    {
        ImGui::TextColored(ImVec4(1.0f, 0.47f, 0.43f, 1.0f),
                           "No templates with Assets/ and Config/ were found in '%s'.",
                           Paths::ToUtf8(Paths::GetTemplatesDir()).c_str());
    }
    else
    {
        if (m_TemplateIndex >= static_cast<int>(m_Templates.size()))
            m_TemplateIndex = 0;
        if (ImGui::BeginCombo("Template", m_Templates[m_TemplateIndex].c_str()))
        {
            for (int i = 0; i < static_cast<int>(m_Templates.size()); ++i)
            {
                const bool selected = i == m_TemplateIndex;
                if (ImGui::Selectable(m_Templates[i].c_str(), selected))
                    m_TemplateIndex = i;
                if (selected)
                    ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
    }

    ImGui::Checkbox("Open the project after creation", &m_CreateOpenAfter);
    ImGui::Spacing();
    ImGui::BeginDisabled(!nameValid || m_Templates.empty());
    if (ImGui::Button("Create Project", ImVec2(150.0f, 36.0f)))
    {
        const std::string templateName =
            m_Templates.empty() ? std::string{} : m_Templates[m_TemplateIndex];
        fs::path projectFile;
        std::string error;
        if (ProjectManager::Get().CreateProject(
                Paths::FromUtf8(m_CreateBase), m_CreateName,
                m_CreateDescription, templateName, projectFile, error))
        {
            RefreshData();
            m_MessageIsError = false;
            if (m_CreateOpenAfter)
                m_ChosenProject = Paths::ToUtf8(projectFile);
            else
            {
                SetMessage("Created project '" + std::string(m_CreateName) + "'.");
                m_Page = Page::List;
                m_CreateName[0] = '\0';
                m_CreateDescription[0] = '\0';
            }
        }
        else
            SetMessage(error, true);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Back", ImVec2(100.0f, 36.0f)))
        m_Page = Page::List;
}

void ProjectBrowser::DrawImport()
{
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.93f, 0.96f, 1.0f, 1.0f));
    ImGui::TextUnformatted("Import Project");
    ImGui::PopStyleColor();
    ImGui::TextWrapped("Choose an existing .bxproj file, or a folder that contains one. "
                       "Legacy extensions and the old resources/ layout are migrated once "
                       "during import; the normal runtime only reads the new formats.");
    ImGui::Spacing();
    ImGui::SetNextItemWidth(680.0f);
    ImGui::InputText("Project file or folder", m_ImportPath, sizeof(m_ImportPath));
    if (ImGui::Button("Choose .bxproj file..."))
    {
        fs::path selected;
        if (Platform::SelectProjectFile("Import Binax project",
                                        fs::current_path(), selected))
            std::snprintf(m_ImportPath, sizeof(m_ImportPath), "%s",
                          Paths::ToUtf8(selected).c_str());
    }
    ImGui::SameLine();
    if (ImGui::Button("Choose folder..."))
    {
        fs::path selected;
        if (Platform::SelectDirectory("Import project folder",
                                      fs::current_path(), selected))
            std::snprintf(m_ImportPath, sizeof(m_ImportPath), "%s",
                          Paths::ToUtf8(selected).c_str());
    }
    ImGui::Checkbox("Open the project after import", &m_ImportOpenAfter);
    ImGui::Spacing();
    ImGui::BeginDisabled(m_ImportPath[0] == '\0');
    if (ImGui::Button("Import Project", ImVec2(150.0f, 36.0f)))
    {
        fs::path projectFile;
        std::string error;
        std::string migration;
        if (ProjectManager::Get().ImportProject(
                Paths::FromUtf8(m_ImportPath), projectFile, error, &migration))
        {
            RefreshData();
            m_ImportPath[0] = '\0';
            if (m_ImportOpenAfter)
                m_ChosenProject = Paths::ToUtf8(projectFile);
            else
            {
                SetMessage(migration.empty()
                               ? "Project imported: " + Paths::ToUtf8(projectFile)
                               : "Project imported and migrated: " + migration);
                m_Page = Page::List;
            }
        }
        else
            SetMessage(error, true);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Back", ImVec2(100.0f, 36.0f)))
        m_Page = Page::List;
}

void ProjectBrowser::OpenEntry(const fs::path& file)
{
    m_ChosenProject = Paths::ToUtf8(file);
}

void ProjectBrowser::DrawDescriptionDialog()
{
    if (m_DescriptionDialogRequested)
    {
        m_DescriptionDialogRequested = false;
        ImGui::OpenPopup("Edit Project Description##dialog");
    }
    if (!ImGui::BeginPopupModal("Edit Project Description##dialog", nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize |
                                ImGuiWindowFlags_NoSavedSettings))
        return;

    if (m_DescriptionError.empty())
    {
        // Seed the editor from the manifest on first use, then keep the user's
        // text across frames while the popup is open.
        static std::string s_SeededFile;
        static char s_Text[4096] = {};
        if (s_SeededFile != m_DescriptionFile)
        {
            s_SeededFile = m_DescriptionFile;
            ProjectManifestInfo info;
            std::string error;
            s_Text[0] = '\0';
            if (ProjectManager::ReadManifest(Paths::FromUtf8(m_DescriptionFile), info, error))
                std::snprintf(s_Text, sizeof(s_Text), "%s", info.description.c_str());
            else
                m_DescriptionError = error;
        }
        ImGui::TextDisabled("%s", m_DescriptionFile.c_str());
        ImGui::InputTextMultiline("##DescriptionText", s_Text, sizeof(s_Text),
                                  ImVec2(560.0f, 150.0f));
        if (!m_DescriptionError.empty())
            ImGui::TextColored(ImVec4(1.0f, 0.47f, 0.43f, 1.0f), "%s",
                               m_DescriptionError.c_str());
        if (ImGui::Button("Save", ImVec2(110.0f, 0.0f)))
        {
            std::string error;
            if (ProjectManager::Get().UpdateDescription(
                    Paths::FromUtf8(m_DescriptionFile), s_Text, error))
            {
                RefreshData();
                SetMessage("Project description saved to " + m_DescriptionFile);
                s_SeededFile.clear();
                ImGui::CloseCurrentPopup();
            }
            else
                m_DescriptionError = error;
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(110.0f, 0.0f)))
        {
            s_SeededFile.clear();
            m_DescriptionError.clear();
            ImGui::CloseCurrentPopup();
        }
    }
    else
    {
        ImGui::TextWrapped("%s", m_DescriptionError.c_str());
        if (ImGui::Button("Close", ImVec2(110.0f, 0.0f)))
        {
            m_DescriptionError.clear();
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::EndPopup();
}

} // namespace Binax
