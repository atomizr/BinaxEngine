#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace Binax
{
struct ProjectSizeState
{
    bool scanning = false;
    bool ready = false;
    uint64_t totalBytes = 0;
    uint64_t withoutCacheBytes = 0;
    uint64_t cacheBytes = 0;
    std::string error;
};

struct RecentProjectRecord
{
    std::string path;
    std::string name;
    bool favorite = false;
    int64_t addedUnix = 0;
    int64_t lastOpenedUnix = 0;
};

struct ProjectEntry
{
    std::filesystem::path file;
    std::filesystem::path root;
    std::string name;
    std::string description;
    std::string engineVersion;
    std::string error;
    bool missing = false;
    bool valid = false;
    bool favorite = false;
    int64_t addedUnix = 0;
    int64_t lastOpenedUnix = 0;
    int64_t modifiedUnix = 0;
    std::shared_ptr<ProjectSizeState> size;
};

struct ProjectManifestInfo
{
    std::string name;
    std::string description;
    std::string engineVersion;
    std::filesystem::path root;
};

// Owns the editor-local recent-project list, project creation/import, opening
// and the asynchronous folder-size cache.  The recent list deliberately lives
// outside every project so the Project Browser can always start.
class ProjectManager
{
public:
    static ProjectManager& Get();

    ProjectManager();
    ~ProjectManager();

    const std::filesystem::path& GetConfigFile() const { return m_ConfigFile; }
    const std::vector<ProjectEntry>& GetProjects() const { return m_Projects; }

    // Re-reads the editor config and manifests, refreshes paths/flags and
    // returns the list in stored order.  Sorting is a UI concern.
    const std::vector<ProjectEntry>& Refresh();

    bool ToggleFavorite(const std::filesystem::path& projectFile, std::string& error);
    bool RemoveFromList(const std::filesystem::path& projectFile, std::string& error);
    bool UpdateDescription(const std::filesystem::path& projectFile,
                           const std::string& description, std::string& error);
    bool Rebind(const std::filesystem::path& oldFile,
                const std::filesystem::path& newFile, std::string& error);
    bool RebuildCache(const std::filesystem::path& projectFile, std::string& error);

    // Project creation copies Assets/ and Config/ from templates/<template>/,
    // writes the manifest and the clean layout, and creates the canonical tree.
    bool CreateProject(const std::filesystem::path& baseDir,
                       const std::string& name,
                       const std::string& description,
                       const std::string& templateName,
                       std::filesystem::path& outProjectFile,
                       std::string& error);

    // source may be a .bxproj file or a directory containing one.  Legacy
    // projects are migrated here before the normal runtime ever sees them.
    bool ImportProject(const std::filesystem::path& source,
                       std::filesystem::path& outProjectFile,
                       std::string& error,
                       std::string* migrationSummary = nullptr);

    bool OpenProject(const std::filesystem::path& projectFile, std::string& error);
    void CloseProject();
    bool IsProjectOpen() const { return m_OpenProject; }
    const std::filesystem::path& GetOpenProjectFile() const { return m_OpenProjectFile; }

    // Shared helpers used by the browser and by the headless self-test.
    static bool ValidateProjectName(const std::string& name, std::string& error);
    static bool ReadManifest(const std::filesystem::path& projectFile,
                             ProjectManifestInfo& out, std::string& error);
    std::vector<std::string> ListTemplates() const;
    static std::string FormatBytes(uint64_t bytes);

    // Asynchronous folder sizing.  Call RequestSize while drawing a visible
    // entry; the worker only updates the shared state under a mutex.
    std::shared_ptr<ProjectSizeState> GetSizeState(const std::filesystem::path& projectFile);
    void RequestSize(const std::filesystem::path& projectFile);
    void InvalidateSize(const std::filesystem::path& projectFile);

    // Creates/repairs the canonical project directory tree.  Existing template
    // files and user files are never overwritten.
    static bool EnsureProjectTree(const std::filesystem::path& root,
                                  const std::string& projectStem,
                                  const std::string& engineVersion,
                                  std::string& error,
                                  bool createStarterFiles);

private:
    static std::filesystem::path GetDefaultConfigFile();
    static std::string PathKey(const std::filesystem::path& path);
    bool LoadConfig(std::string& error);
    bool SaveConfig(std::string& error) const;
    RecentProjectRecord* FindRecord(const std::filesystem::path& projectFile);
    const RecentProjectRecord* FindRecord(const std::filesystem::path& projectFile) const;
    bool AddRecord(const std::filesystem::path& projectFile,
                   const std::string& name, bool touchOpened);
    bool PrepareProjectForOpen(const std::filesystem::path& projectFile,
                               std::filesystem::path& resolvedFile, std::string& error,
                               std::string* migrationSummary = nullptr);
    void LoadManifestInfo(const RecentProjectRecord& record, ProjectEntry& out) const;

    std::filesystem::path m_ConfigFile;
    std::vector<RecentProjectRecord> m_Records;
    std::vector<ProjectEntry> m_Projects;

    bool m_OpenProject = false;
    std::filesystem::path m_OpenProjectFile;

    mutable std::mutex m_SizeMutex;
    std::map<std::string, std::shared_ptr<ProjectSizeState>> m_Sizes;
    std::vector<std::thread> m_SizeThreads;
};

} // namespace Binax
