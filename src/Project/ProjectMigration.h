#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace Binax
{
struct LegacyMigrationReport
{
    std::size_t renamedFiles = 0;
    std::size_t rewrittenFiles = 0;
    bool movedAssets = false;
    std::vector<std::pair<std::filesystem::path, std::filesystem::path>> renames;
    std::vector<std::string> warnings;

    bool HasWork() const
    {
        return renamedFiles != 0 || rewrittenFiles != 0 || movedAssets ||
               !renames.empty();
    }
    std::string Summary() const;
};

// Checks for legacy extensions / JSON format names and the legacy resources/
// layout without changing anything.
bool ScanLegacyProject(const std::filesystem::path& projectFile,
                       LegacyMigrationReport& report,
                       std::string& error);

// Import-time migration.  It renames legacy files, rewrites JSON format values
// and references, moves the old resources/ content to Assets/Config/Cache and
// writes canonical paths into the manifest.  The main runtime only implements
// the new formats; this function is the single compatibility boundary.
bool MigrateLegacyProject(const std::filesystem::path& projectFile,
                          LegacyMigrationReport& report,
                          std::string& error);
}
