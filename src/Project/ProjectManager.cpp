#include "Project/ProjectManager.h"

#include "Assets/AssetProject.h"
#include "Assets/AssetSystem.h"
#include "Project/ProjectLayout.h"
#include "Project/ProjectMigration.h"
#include "Utils/AssetPaths.h"
#include "Utils/Log.h"
#include "Utils/Paths.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string_view>

namespace Binax
{
namespace
{
namespace fs = std::filesystem;
using json = nlohmann::json;

constexpr const char* kEngineVersion = "1.0.0";

std::string LowerAscii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

bool EndsWithNoCase(std::string value, std::string suffix)
{
    return LowerAscii(std::move(value)).ends_with(LowerAscii(std::move(suffix)));
}

int64_t NowUnix()
{
    return std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

std::string NormalizePathString(const fs::path& path)
{
    std::error_code ec;
    fs::path absolute = fs::absolute(path, ec);
    if (ec)
        absolute = path;
    const fs::path generic = absolute.lexically_normal().generic_u8string();
    return Paths::ToUtf8(generic);
}

bool IsAbsoluteSafePath(const std::string& value)
{
    const fs::path p = Paths::FromUtf8(value);
    if (value.empty() || p.is_absolute() || p.has_root_name() ||
        p.has_root_directory() || value.find('\\') != std::string::npos)
        return false;
    for (const auto& part : p)
        if (part == "..")
            return false;
    return true;
}

bool ReadFile(const fs::path& path, std::string& text)
{
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open())
        return false;
    std::ostringstream buffer;
    buffer << file.rdbuf();
    if (file.bad())
        return false;
    text = buffer.str();
    return true;
}

bool WriteFileAtomic(const fs::path& path, std::string_view text, std::string& error)
{
    std::error_code ec;
    if (path.has_parent_path())
        fs::create_directories(path.parent_path(), ec);
    if (ec)
    {
        error = "cannot create directory '" + Paths::ToUtf8(path.parent_path()) +
                "': " + ec.message();
        return false;
    }
    fs::path temp = path;
    temp += ".tmp";
    {
        std::ofstream file(temp, std::ios::binary | std::ios::trunc);
        if (!file.is_open())
        {
            error = "cannot write '" + Paths::ToUtf8(path) + "'";
            return false;
        }
        file.write(text.data(), static_cast<std::streamsize>(text.size()));
        file.flush();
        if (!file.good())
        {
            error = "failed while writing '" + Paths::ToUtf8(path) + "'";
            return false;
        }
    }
    fs::remove(path, ec);
    ec.clear();
    fs::rename(temp, path, ec);
    if (ec)
    {
        fs::remove(temp, ec);
        error = "cannot publish '" + Paths::ToUtf8(path) + "': " + ec.message();
        return false;
    }
    return true;
}

bool IsDirectoryEmpty(const fs::path& path)
{
    std::error_code ec;
    if (!fs::exists(path, ec))
        return true;
    if (!fs::is_directory(path, ec) || ec)
        return false;
    return fs::directory_iterator(path, ec) == fs::directory_iterator();
}

bool WriteIfMissing(const fs::path& path, std::string_view text)
{
    std::error_code ec;
    if (fs::exists(path, ec))
        return true;
    std::string error;
    return WriteFileAtomic(path, text, error);
}

} // namespace

ProjectManager& ProjectManager::Get()
{
    static ProjectManager instance;
    return instance;
}

ProjectManager::ProjectManager()
    : m_ConfigFile(GetDefaultConfigFile())
{
    std::string ignored;
    LoadConfig(ignored);
}

ProjectManager::~ProjectManager()
{
    for (auto& thread : m_SizeThreads)
        if (thread.joinable())
            thread.join();
}

fs::path ProjectManager::GetDefaultConfigFile()
{
#ifdef _WIN32
    if (const char* appData = std::getenv("APPDATA"); appData && *appData)
        return fs::path(Paths::FromUtf8(appData)) / "BinaxEngine" / "projects.json";
    return Paths::GetExecutableDir() / "BinaxEngine" / "projects.json";
#else
    fs::path base;
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg)
        base = Paths::FromUtf8(xdg);
    else
    {
        const char* home = std::getenv("HOME");
        base = fs::path(Paths::FromUtf8(home ? home : ".")) / ".config";
    }
    return base / "BinaxEngine" / "projects.json";
#endif
}

std::string ProjectManager::PathKey(const fs::path& path)
{
    std::string key = NormalizePathString(path);
#ifdef _WIN32
    key = LowerAscii(key);
#endif
    return key;
}

bool ProjectManager::LoadConfig(std::string& error)
{
    m_Records.clear();
    std::error_code ec;
    if (!fs::exists(m_ConfigFile, ec))
        return true;

    std::string text;
    if (!ReadFile(m_ConfigFile, text))
    {
        error = "cannot read editor project list '" + Paths::ToUtf8(m_ConfigFile) + "'";
        return false;
    }
    json root = json::parse(text, nullptr, false);
    if (root.is_discarded() || !root.is_object())
    {
        error = "editor project list is not valid JSON: '" +
                Paths::ToUtf8(m_ConfigFile) + "'";
        return false;
    }
    if (!root.contains("projects") || !root["projects"].is_array())
        return true;

    for (const auto& item : root["projects"])
    {
        if (!item.is_object() || !item.contains("path") || !item["path"].is_string())
            continue;
        const std::string pathText = item["path"].get<std::string>();
        if (pathText.empty())
            continue;
        fs::path file = Paths::FromUtf8(pathText);
        if (file.is_relative())
            file = fs::absolute(file, ec);
        file = file.lexically_normal();
        RecentProjectRecord record;
        record.path = NormalizePathString(file);
        record.name = item.value("name", std::string("Untitled Project"));
        record.favorite = item.value("favorite", false);
        record.addedUnix = item.value("addedUnix", static_cast<int64_t>(0));
        record.lastOpenedUnix = item.value("lastOpenedUnix", static_cast<int64_t>(0));
        const std::string key = PathKey(Paths::FromUtf8(record.path));
        const bool duplicate = std::any_of(m_Records.begin(), m_Records.end(),
            [&](const RecentProjectRecord& existing) {
                return PathKey(Paths::FromUtf8(existing.path)) == key;
            });
        if (!duplicate)
            m_Records.push_back(std::move(record));
    }
    return true;
}

bool ProjectManager::SaveConfig(std::string& error) const
{
    json projects = json::array();
    for (const RecentProjectRecord& record : m_Records)
    {
        projects.push_back({
            {"path", record.path},
            {"name", record.name},
            {"favorite", record.favorite},
            {"addedUnix", record.addedUnix},
            {"lastOpenedUnix", record.lastOpenedUnix}
        });
    }
    const json root = {
        {"format", "bxprojects"},
        {"version", 1},
        {"projects", std::move(projects)}
    };
    return WriteFileAtomic(m_ConfigFile, root.dump(2) + "\n", error);
}

RecentProjectRecord* ProjectManager::FindRecord(const fs::path& projectFile)
{
    const std::string key = PathKey(projectFile);
    for (auto& record : m_Records)
        if (PathKey(Paths::FromUtf8(record.path)) == key)
            return &record;
    return nullptr;
}

const RecentProjectRecord* ProjectManager::FindRecord(const fs::path& projectFile) const
{
    const std::string key = PathKey(projectFile);
    for (const auto& record : m_Records)
        if (PathKey(Paths::FromUtf8(record.path)) == key)
            return &record;
    return nullptr;
}

bool ProjectManager::AddRecord(const fs::path& projectFile, const std::string& name,
                               bool touchOpened)
{
    const fs::path normalized = fs::absolute(projectFile).lexically_normal();
    RecentProjectRecord* existing = FindRecord(normalized);
    if (!existing)
    {
        RecentProjectRecord record;
        record.path = NormalizePathString(normalized);
        record.name = name.empty() ? normalized.stem().string() : name;
        record.addedUnix = NowUnix();
        m_Records.push_back(std::move(record));
        existing = &m_Records.back();
    }
    else if (!name.empty())
    {
        existing->name = name;
    }
    if (touchOpened)
        existing->lastOpenedUnix = NowUnix();
    return true;
}

bool ProjectManager::ValidateProjectName(const std::string& name, std::string& error)
{
    if (name.empty())
    {
        error = "Project name cannot be empty";
        return false;
    }
    if (name.size() > 120)
    {
        error = "Project name is too long (maximum 120 characters)";
        return false;
    }
    if (name == "." || name == "..")
    {
        error = "Project name cannot be '.' or '..'";
        return false;
    }
    if (name.front() == ' ' || name.back() == ' ' || name.back() == '.')
    {
        error = "Project name cannot start with a space or end with a space or dot";
        return false;
    }
    static constexpr const char* forbidden = "<>:\"/\\|?*";
    for (unsigned char c : name)
    {
        if (c < 32)
        {
            error = "Project name contains a control character";
            return false;
        }
        if (std::strchr(forbidden, static_cast<int>(c)))
        {
            error = std::string("Project name contains a reserved character: ") +
                    static_cast<char>(c);
            return false;
        }
    }
    std::string stem = name;
    const size_t dot = stem.find('.');
    if (dot != std::string::npos)
        stem.resize(dot);
    stem = LowerAscii(stem);
    static constexpr std::array<const char*, 22> reserved = {
        "con", "prn", "aux", "nul", "com1", "com2", "com3", "com4", "com5", "com6",
        "com7", "com8", "com9", "lpt1", "lpt2", "lpt3", "lpt4", "lpt5", "lpt6",
        "lpt7", "lpt8", "lpt9"
    };
    for (const char* value : reserved)
        if (stem == value)
        {
            error = "Project name is reserved by the operating system: " + name;
            return false;
        }
    return true;
}

bool ProjectManager::ReadManifest(const fs::path& projectFile,
                                  ProjectManifestInfo& out, std::string& error)
{
    std::string text;
    if (!ReadFile(projectFile, text))
    {
        error = "Project file not found: '" + Paths::ToUtf8(projectFile) + "'";
        return false;
    }
    json root = json::parse(text, nullptr, false);
    if (root.is_discarded() || !root.is_object())
    {
        error = "Project file is not valid JSON";
        return false;
    }
    if (root.value("format", std::string{}) != "bxproj")
    {
        error = "Not a Binax project (format must be 'bxproj')";
        return false;
    }
    const int version = root.value("version", 0);
    if (version != 1)
    {
        error = "Unsupported project version " + std::to_string(version) +
                " (this editor supports version 1)";
        return false;
    }
    if (!root.contains("project") || !root["project"].is_object() ||
        !root.contains("assets") || !root["assets"].is_object())
    {
        error = "Project file is missing the project or assets section";
        return false;
    }
    out.root = projectFile.parent_path();
    out.name = root["project"].value("name", std::string{});
    if (out.name.empty())
        out.name = projectFile.stem().string();
    out.description = root["project"].value("description", std::string{});
    out.engineVersion = "unknown";
    if (root.contains("engine") && root["engine"].is_object())
        out.engineVersion = root["engine"].value("version", std::string("unknown"));
    return true;
}

void ProjectManager::LoadManifestInfo(const RecentProjectRecord& record,
                                      ProjectEntry& out) const
{
    out.name = record.name;
    out.favorite = record.favorite;
    out.addedUnix = record.addedUnix;
    out.lastOpenedUnix = record.lastOpenedUnix;
    out.file = Paths::FromUtf8(record.path).lexically_normal();
    out.root = out.file.parent_path();

    std::error_code ec;
    if (!fs::is_regular_file(out.file, ec) || ec)
    {
        out.missing = true;
        out.valid = false;
        out.error = "Project file not found";
        return;
    }
    out.missing = false;
    out.modifiedUnix = 0;
    const auto writeTime = fs::last_write_time(out.file, ec);
    if (!ec)
    {
        // file_clock has no portable to_sys() on all C++20 standard libraries.
        // Anchor its epoch once against system_clock; both tick at the same
        // rate, so the offset remains valid within this process.
        const auto adjusted = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
            writeTime - std::filesystem::file_time_type::clock::now() +
            std::chrono::system_clock::now());
        out.modifiedUnix = std::chrono::duration_cast<std::chrono::seconds>(
                               adjusted.time_since_epoch())
                               .count();
    }
    ProjectManifestInfo info;
    std::string error;
    if (ReadManifest(out.file, info, error))
    {
        out.valid = true;
        out.name = info.name;
        out.description = info.description;
        out.engineVersion = info.engineVersion;
    }
    else
    {
        out.valid = false;
        out.error = error;
    }
}

const std::vector<ProjectEntry>& ProjectManager::Refresh()
{
    std::string error;
    if (!LoadConfig(error) && !error.empty())
        BINAX_LOG_WARN("ProjectManager: {}", error);

    m_Projects.clear();
    m_Projects.reserve(m_Records.size());
    for (const RecentProjectRecord& record : m_Records)
    {
        ProjectEntry entry;
        LoadManifestInfo(record, entry);
        entry.size = GetSizeState(Paths::FromUtf8(record.path));
        m_Projects.push_back(std::move(entry));
    }
    return m_Projects;
}

bool ProjectManager::ToggleFavorite(const fs::path& projectFile, std::string& error)
{
    RecentProjectRecord* record = FindRecord(projectFile);
    if (!record)
    {
        error = "Project is not in the recent list";
        return false;
    }
    record->favorite = !record->favorite;
    if (!SaveConfig(error))
        return false;
    Refresh();
    return true;
}

bool ProjectManager::RemoveFromList(const fs::path& projectFile, std::string& error)
{
    const std::string key = PathKey(projectFile);
    const auto oldSize = m_Records.size();
    std::erase_if(m_Records, [&](const RecentProjectRecord& record) {
        return PathKey(Paths::FromUtf8(record.path)) == key;
    });
    if (m_Records.size() == oldSize)
    {
        error = "Project is not in the recent list";
        return false;
    }
    if (!SaveConfig(error))
        return false;
    Refresh();
    return true;
}

bool ProjectManager::UpdateDescription(const fs::path& projectFile,
                                       const std::string& description, std::string& error)
{
    const fs::path absolute = fs::absolute(projectFile).lexically_normal();
    std::string text;
    if (!ReadFile(absolute, text))
    {
        error = "Project file not found: '" + Paths::ToUtf8(absolute) + "'";
        return false;
    }
    json root = json::parse(text, nullptr, false);
    if (root.is_discarded() || !root.is_object() ||
        root.value("format", std::string{}) != "bxproj" ||
        root.value("version", 0) != 1 ||
        !root.contains("project") || !root["project"].is_object())
    {
        error = "Project file is not a valid version 1 bxproj document";
        return false;
    }
    root["project"]["description"] = description;
    if (!WriteFileAtomic(absolute, root.dump(4) + "\n", error))
        return false;
    if (RecentProjectRecord* record = FindRecord(absolute))
    {
        record->name = root["project"].value("name", record->name);
        SaveConfig(error);
    }
    Refresh();
    return true;
}

bool ProjectManager::Rebind(const fs::path& oldFile, const fs::path& newFile,
                            std::string& error)
{
    const fs::path target = fs::absolute(newFile).lexically_normal();
    ProjectManifestInfo info;
    if (!ReadManifest(target, info, error))
        return false;
    if (!fs::is_directory(target.parent_path() / "Assets"))
    {
        error = "The selected project has no Assets/ folder";
        return false;
    }

    RecentProjectRecord* oldRecord = FindRecord(oldFile);
    if (!oldRecord)
    {
        error = "Project is not in the recent list";
        return false;
    }
    const std::string oldKey = PathKey(Paths::FromUtf8(oldRecord->path));
    const std::string newKey = PathKey(target);
    std::vector<RecentProjectRecord> merged;
    for (RecentProjectRecord& record : m_Records)
    {
        if (PathKey(Paths::FromUtf8(record.path)) == newKey &&
            newKey != oldKey)
            continue;
        if (PathKey(Paths::FromUtf8(record.path)) == oldKey)
        {
            record.path = NormalizePathString(target);
            record.name = info.name;
            oldRecord = &record;
        }
        merged.push_back(std::move(record));
    }
    m_Records = std::move(merged);
    if (!SaveConfig(error))
        return false;
    Refresh();
    return true;
}

bool ProjectManager::RebuildCache(const fs::path& projectFile, std::string& error)
{
    const fs::path absolute = fs::absolute(projectFile).lexically_normal();
    if (!fs::is_regular_file(absolute))
    {
        error = "Project file not found: '" + Paths::ToUtf8(absolute) + "'";
        return false;
    }
    if (m_OpenProject && PathKey(m_OpenProjectFile) == PathKey(absolute))
    {
        error = "Close the project before rebuilding its cache";
        return false;
    }
    ProjectManifestInfo info;
    if (!ReadManifest(absolute, info, error))
        return false;
    std::error_code ec;
    fs::remove_all(absolute.parent_path() / "Cache", ec);
    if (ec)
    {
        error = "Cannot clear Cache/: " + ec.message();
        return false;
    }
    if (!EnsureProjectTree(absolute.parent_path(), absolute.stem().string(),
                           info.engineVersion, error, false))
        return false;
    InvalidateSize(absolute);
    Refresh();
    BINAX_LOG_INFO("ProjectManager: rebuilt cache for '{}'",
                   Paths::ToUtf8(absolute));
    return true;
}

bool ProjectManager::EnsureProjectTree(const fs::path& root,
                                       const std::string& projectStem,
                                       const std::string& engineVersion,
                                       std::string& error,
                                       bool createStarterFiles)
{
    std::error_code ec;
    const std::array<const char*, 9> assetsDirs = {
        "Scenes", "Prefabs", "Materials", "Textures",
        "Models", "Audio", "Scripts", "Shaders", "Cinematics"};
    for (const char* dir : assetsDirs)
        fs::create_directories(root / "Assets" / dir, ec);
    fs::create_directories(root / "Config", ec);
    fs::create_directories(root / "Cache" / "Imported", ec);
    fs::create_directories(root / "Cache" / "Shaders", ec);
    fs::create_directories(root / "Cache" / "Baked", ec);
    fs::create_directories(root / "Cache" / "Thumbnails", ec);
    fs::create_directories(root / "Cache" / "Temp", ec);
    fs::create_directories(root / "User", ec);
    fs::create_directories(root / "Build", ec);
    if (ec)
    {
        error = "Cannot create project directory '" + Paths::ToUtf8(root) +
                "': " + ec.message();
        return false;
    }

    WriteIfMissing(root / "Cache" / "version",
                   std::string(engineVersion.empty() ? kEngineVersion : engineVersion) + "\n");
    WriteIfMissing(root / "Cache" / "asset_db.bin", "BXADB1\n");
    WriteIfMissing(root / "User" / "editor.log", "");
    if (!fs::exists(root / "User" / "layout.ini", ec))
    {
        if (!WriteFileAtomic(root / "User" / "layout.ini",
                             ProjectLayout::DefaultIni(), error))
            return false;
    }

    if (createStarterFiles)
    {
        bool hasScene = false;
        if (fs::is_directory(root / "Assets" / "Scenes", ec))
        {
            for (const auto& entry : fs::directory_iterator(root / "Assets" / "Scenes", ec))
                if (entry.is_regular_file(ec) && entry.path().extension() == ".bxlvl")
                {
                    hasScene = true;
                    break;
                }
        }
        if (!hasScene)
        {
            const std::string stem = projectStem.empty() ? std::string("Main") : projectStem;
            WriteIfMissing(root / "Assets" / "Scenes" / (stem + ".bxlvl"),
                           "{\n    \"version\": 4,\n    \"entities\": []\n}\n");
        }
    }
    return true;
}

std::vector<std::string> ProjectManager::ListTemplates() const
{
    std::vector<std::string> result;
    std::error_code ec;
    const fs::path templates = Paths::GetTemplatesDir();
    if (!fs::is_directory(templates, ec) || ec)
        return result;
    for (const auto& entry : fs::directory_iterator(templates, ec))
    {
        if (ec)
            break;
        if (!entry.is_directory(ec) || ec)
            continue;
        if (!fs::is_directory(entry.path() / "Assets", ec) ||
            !fs::is_directory(entry.path() / "Config", ec))
            continue;
        result.push_back(Paths::ToUtf8(entry.path().filename()));
    }
    std::sort(result.begin(), result.end());
    return result;
}

bool ProjectManager::CreateProject(const fs::path& baseDir,
                                   const std::string& name,
                                   const std::string& description,
                                   const std::string& requestedTemplate,
                                   fs::path& outProjectFile, std::string& error)
{
    outProjectFile.clear();
    error.clear();
    if (!ValidateProjectName(name, error))
        return false;
    if (baseDir.empty())
    {
        error = "Choose a base directory";
        return false;
    }
    std::error_code ec;
    const fs::path base = fs::absolute(baseDir, ec).lexically_normal();
    if (ec || !fs::is_directory(base, ec) || ec)
    {
        error = "Base directory does not exist: '" + Paths::ToUtf8(baseDir) + "'";
        return false;
    }
    const std::string templateName =
        requestedTemplate.empty() ? std::string("Default") : requestedTemplate;
    if (!IsAbsoluteSafePath(templateName) || templateName.find('/') != std::string::npos)
    {
        error = "Invalid template name";
        return false;
    }
    const fs::path templateDir = Paths::GetTemplatesDir() / Paths::FromUtf8(templateName);
    if (!fs::is_directory(templateDir / "Assets", ec) || ec ||
        !fs::is_directory(templateDir / "Config", ec) || ec)
    {
        error = "Template '" + templateName + "' was not found in '" +
                Paths::ToUtf8(Paths::GetTemplatesDir()) +
                "' (expected Assets/ and Config/ inside it)";
        return false;
    }

    const fs::path target = base / Paths::FromUtf8(name);
    const bool targetExisted = fs::exists(target, ec) && !ec;
    if (targetExisted)
    {
        if (!fs::is_directory(target, ec) || ec)
        {
            error = "Target path already exists and is not a directory: '" +
                    Paths::ToUtf8(target) + "'";
            return false;
        }
        if (!IsDirectoryEmpty(target))
        {
            error = "Target folder is not empty (another project or files occupy '" +
                    Paths::ToUtf8(target) + "')";
            return false;
        }
    }
    else
    {
        fs::create_directories(target, ec);
        if (ec)
        {
            error = "Cannot create project folder '" + Paths::ToUtf8(target) +
                    "': " + ec.message();
            return false;
        }
    }

    auto fail = [&](std::string message) {
        error = std::move(message);
        std::error_code cleanupEc;
        if (targetExisted)
        {
            // The target was an empty directory supplied by the user: remove
            // only the content created by this failed attempt.
            for (const char* child : {"Assets", "Config", "Cache", "User", "Build"})
                fs::remove_all(target / child, cleanupEc);
        }
        else
        {
            fs::remove_all(target, cleanupEc);
        }
        return false;
    };

    const auto copyTree = [&](const fs::path& from, const fs::path& to) {
        std::error_code copyEc;
        fs::copy(from, to, fs::copy_options::recursive |
                           fs::copy_options::copy_symlinks, copyEc);
        if (copyEc)
        {
            error = "Cannot copy template folder '" + Paths::ToUtf8(from) +
                    "' to '" + Paths::ToUtf8(to) + "': " + copyEc.message();
            return false;
        }
        return true;
    };
    if (!copyTree(templateDir / "Assets", target / "Assets") ||
        !copyTree(templateDir / "Config", target / "Config"))
        return fail(error);

    if (!EnsureProjectTree(target, name, kEngineVersion, error, true))
        return fail(error);

    fs::path projectFile = target / Paths::FromUtf8(name);
    projectFile += ".bxproj";
    if (!AssetProject::Create(projectFile, name, error, description))
        return fail(error);

    // Register the copied template assets now, so the first editor session
    // already has their .bxspec sidecars and GUIDs without a manual rescan.
    {
        AssetProject created;
        if (!created.Load(projectFile, error) ||
            !created.Refresh(error) ||
            !created.Save(error))
            return fail(error);
    }

    AddRecord(projectFile, name, false);
    if (!SaveConfig(error))
        return fail(error);

    outProjectFile = projectFile;
    Refresh();
    BINAX_LOG_INFO("ProjectManager: created project '{}' from template '{}'",
                   Paths::ToUtf8(projectFile), templateName);
    return true;
}

bool ProjectManager::PrepareProjectForOpen(const fs::path& projectFile,
                                           fs::path& resolvedFile,
                                           std::string& error,
                                           std::string* migrationSummary)
{
    std::error_code ec;
    resolvedFile = fs::absolute(projectFile, ec).lexically_normal();
    if (ec || !fs::is_regular_file(resolvedFile, ec) || ec)
    {
        error = "Project file not found: '" + Paths::ToUtf8(projectFile) + "'";
        return false;
    }
    LegacyMigrationReport scan;
    if (!ScanLegacyProject(resolvedFile, scan, error))
        return false;
    if (scan.HasWork())
    {
        LegacyMigrationReport report;
        if (!MigrateLegacyProject(resolvedFile, report, error))
            return false;
        if (migrationSummary)
            *migrationSummary = report.Summary();
        BINAX_LOG_INFO("ProjectManager: migrated legacy project '{}' ({})",
                       Paths::ToUtf8(resolvedFile), report.Summary());
    }
    else if (migrationSummary)
    {
        migrationSummary->clear();
    }
    return true;
}

bool ProjectManager::ImportProject(const fs::path& source, fs::path& outProjectFile,
                                   std::string& error, std::string* migrationSummary)
{
    outProjectFile.clear();
    error.clear();
    std::error_code ec;
    const fs::path input = fs::absolute(source, ec).lexically_normal();
    fs::path manifest = input;
    if (fs::is_directory(input, ec) && !ec)
    {
        manifest.clear();
        std::vector<fs::path> candidates;
        for (const auto& entry : fs::directory_iterator(
                 input, fs::directory_options::skip_permission_denied, ec))
        {
            if (!ec && entry.is_regular_file(ec) &&
                LowerAscii(Paths::ToUtf8(entry.path().extension())) == ".bxproj")
                candidates.push_back(entry.path());
        }
        if (candidates.empty())
        {
            error = "No .bxproj file was found in the selected folder";
            return false;
        }
        if (candidates.size() > 1)
        {
            error = "The selected folder contains more than one .bxproj file; "
                    "choose the project file explicitly";
            return false;
        }
        manifest = candidates.front();
    }
    if (LowerAscii(Paths::ToUtf8(manifest.extension())) != ".bxproj")
    {
        error = "Choose a .bxproj file or a folder that contains one";
        return false;
    }
    if (!fs::is_regular_file(manifest, ec) || ec)
    {
        error = "Project file not found: '" + Paths::ToUtf8(manifest) + "'";
        return false;
    }

    fs::path resolved;
    if (!PrepareProjectForOpen(manifest, resolved, error, migrationSummary))
        return false;

    ProjectManifestInfo info;
    if (!ReadManifest(resolved, info, error))
        return false;
    if (!fs::is_directory(resolved.parent_path() / "Assets", ec) || ec)
    {
        error = "Invalid project structure: Assets/ folder is missing";
        return false;
    }
    if (!fs::is_directory(resolved.parent_path() / "Config", ec) || ec)
    {
        error = "Invalid project structure: Config/ folder is missing";
        return false;
    }
    if (!EnsureProjectTree(resolved.parent_path(), resolved.stem().string(),
                           info.engineVersion, error, false))
        return false;

    AddRecord(resolved, info.name, false);
    if (!SaveConfig(error))
        return false;
    outProjectFile = resolved;
    Refresh();
    BINAX_LOG_INFO("ProjectManager: imported '{}'", Paths::ToUtf8(resolved));
    return true;
}

bool ProjectManager::OpenProject(const fs::path& projectFile, std::string& error)
{
    error.clear();
    fs::path resolved;
    if (!PrepareProjectForOpen(projectFile, resolved, error))
        return false;
    ProjectManifestInfo info;
    if (!ReadManifest(resolved, info, error))
        return false;
    std::error_code ec;
    if (!fs::is_directory(resolved.parent_path() / "Assets", ec) || ec ||
        !fs::is_directory(resolved.parent_path() / "Config", ec) || ec)
    {
        error = "Invalid project structure: Assets/ and Config/ are required. "
                "Import the project to migrate it.";
        return false;
    }

    AssetSystem& assets = AssetSystem::Get();
    if (!assets.OpenProject(resolved, error))
        return false;

    Paths::SetProjectRoot(info.root);
    if (!ProjectLayout::PrepareFile(info.root / "User" / "layout.ini", error))
        BINAX_LOG_WARN("ProjectManager: {}", error);

    const auto tempDir = info.root / "Cache" / "Temp";
    fs::remove_all(tempDir, ec);
    ec.clear();
    fs::create_directories(tempDir, ec);
    fs::create_directories(info.root / "Cache" / "Imported", ec);
    fs::create_directories(info.root / "Cache" / "Baked", ec);
    fs::create_directories(info.root / "User", ec);

    Log::SetProjectLogFile(info.root / "User" / "editor.log");
    BINAX_LOG_INFO("ProjectManager: opened project '{}' at '{}'",
                   info.name, Paths::ToUtf8(info.root));

    AddRecord(resolved, info.name, true);
    std::string configError;
    if (!SaveConfig(configError))
        BINAX_LOG_WARN("ProjectManager: {}", configError);
    m_OpenProject = true;
    m_OpenProjectFile = resolved;
    Refresh();
    return true;
}

void ProjectManager::CloseProject()
{
    if (!m_OpenProject)
        return;
    BINAX_LOG_INFO("ProjectManager: closing project '{}'", Paths::ToUtf8(m_OpenProjectFile));
    AssetSystem::Get().Shutdown();
    Paths::ClearProjectRoot();
    Log::SetProjectLogFile({});
    m_OpenProject = false;
    m_OpenProjectFile.clear();
}

std::shared_ptr<ProjectSizeState> ProjectManager::GetSizeState(const fs::path& projectFile)
{
    const std::string key = PathKey(projectFile);
    std::lock_guard<std::mutex> lock(m_SizeMutex);
    auto it = m_Sizes.find(key);
    if (it != m_Sizes.end())
        return it->second;
    auto state = std::make_shared<ProjectSizeState>();
    m_Sizes.emplace(key, state);
    return state;
}

void ProjectManager::InvalidateSize(const fs::path& projectFile)
{
    const std::string key = PathKey(projectFile);
    std::lock_guard<std::mutex> lock(m_SizeMutex);
    m_Sizes[key] = std::make_shared<ProjectSizeState>();
}

void ProjectManager::RequestSize(const fs::path& projectFile)
{
    const fs::path root = fs::absolute(projectFile).lexically_normal().parent_path();
    auto state = GetSizeState(projectFile);
    {
        std::lock_guard<std::mutex> lock(m_SizeMutex);
        if (state->scanning || state->ready)
            return;
        state->scanning = true;
        state->error.clear();
    }
    m_SizeThreads.emplace_back([this, state, root]() {
        uint64_t total = 0;
        uint64_t withoutCache = 0;
        std::string error;
        std::error_code ec;
        if (!fs::is_directory(root, ec) || ec)
        {
            error = "Project folder is missing";
        }
        else
        {
            fs::recursive_directory_iterator it(
                root, fs::directory_options::skip_permission_denied, ec);
            const fs::recursive_directory_iterator end;
            for (; it != end; it.increment(ec))
            {
                if (ec)
                {
                    error = "Folder scan stopped: " + ec.message();
                    ec.clear();
                    break;
                }
                std::error_code fec;
                if (!it->is_regular_file(fec) || fec)
                    continue;
                const uint64_t size = it->file_size(fec);
                if (fec)
                    continue;
                total += size;
                const fs::path relative = it->path().lexically_relative(root);
                const std::string first = relative.empty()
                    ? std::string{}
                    : Paths::ToUtf8(*relative.begin());
                if (first != "Cache")
                    withoutCache += size;
            }
            if (ec && error.empty())
                error = "Folder scan stopped: " + ec.message();
        }
        std::lock_guard<std::mutex> lock(m_SizeMutex);
        state->totalBytes = total;
        state->withoutCacheBytes = withoutCache;
        state->cacheBytes = total >= withoutCache ? total - withoutCache : 0;
        state->error = std::move(error);
        state->scanning = false;
        state->ready = true;
    });
}

std::string ProjectManager::FormatBytes(uint64_t bytes)
{
    static constexpr const char* units[] = {"B", "KB", "MB", "GB", "TB"};
    double value = static_cast<double>(bytes);
    int unit = 0;
    while (value >= 1024.0 && unit < 4)
    {
        value /= 1024.0;
        ++unit;
    }
    std::ostringstream out;
    out << std::fixed << std::setprecision(unit == 0 ? 0 : 1) << value << ' ' << units[unit];
    return out.str();
}

} // namespace Binax
