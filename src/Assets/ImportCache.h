#pragma once

#include "Assets/AssetMeta.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace Binax {

// On-disk import artifact cache.  Entries are validated against their GUID,
// asset type, importer/settings/source key and payload checksum before use.
class ImportCache
{
public:
    enum class ReadResult { Miss, Hit, Corrupt };

    static std::filesystem::path EntryPath(const std::filesystem::path& cacheRoot,
                                           const AssetGuid& guid,
                                           const std::string& cacheKey);
    static ReadResult Read(const std::filesystem::path& cacheRoot,
                           const AssetGuid& guid, AssetType type,
                           const std::string& cacheKey,
                           std::vector<uint8_t>& payload, std::string& error);
    static bool Write(const std::filesystem::path& cacheRoot,
                      const AssetGuid& guid, AssetType type,
                      const std::string& cacheKey,
                      const std::vector<uint8_t>& payload, std::string& error);
};

} // namespace Binax
