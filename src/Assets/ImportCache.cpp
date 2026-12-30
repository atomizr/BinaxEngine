#include "Assets/ImportCache.h"

#include "Utils/Paths.h"

#include <cstring>
#include <fstream>
#include <limits>

namespace Binax {

namespace {

constexpr char kMagic[8] = {'B', 'X', 'C', 'I', 'M', 'P', '0', '1'};
constexpr uint32_t kCacheVersion = 1;
constexpr uint64_t kMaxArtifactBytes = 512ull * 1024ull * 1024ull;

void PutU32(std::vector<uint8_t>& out, uint32_t value)
{
    for (int i = 0; i < 4; ++i)
        out.push_back(static_cast<uint8_t>((value >> (i * 8)) & 0xFFu));
}

void PutU64(std::vector<uint8_t>& out, uint64_t value)
{
    for (int i = 0; i < 8; ++i)
        out.push_back(static_cast<uint8_t>((value >> (i * 8)) & 0xFFu));
}

bool GetU32(const std::vector<uint8_t>& data, size_t& offset, uint32_t& value)
{
    if (offset + 4 > data.size()) return false;
    value = 0;
    for (int i = 0; i < 4; ++i) value |= uint32_t(data[offset + i]) << (i * 8);
    offset += 4;
    return true;
}

bool GetU64(const std::vector<uint8_t>& data, size_t& offset, uint64_t& value)
{
    if (offset + 8 > data.size()) return false;
    value = 0;
    for (int i = 0; i < 8; ++i) value |= uint64_t(data[offset + i]) << (i * 8);
    offset += 8;
    return true;
}

} // namespace

std::filesystem::path ImportCache::EntryPath(const std::filesystem::path& cacheRoot,
                                             const AssetGuid& guid,
                                             const std::string& cacheKey)
{
    return cacheRoot / Paths::FromUtf8(guid) /
           Paths::FromUtf8(cacheKey + ".bximport");
}

ImportCache::ReadResult ImportCache::Read(const std::filesystem::path& cacheRoot,
                                          const AssetGuid& guid, AssetType type,
                                          const std::string& cacheKey,
                                          std::vector<uint8_t>& payload,
                                          std::string& error)
{
    const std::filesystem::path path = EntryPath(cacheRoot, guid, cacheKey);
    std::error_code ec;
    if (!std::filesystem::exists(path, ec) || ec)
        return ReadResult::Miss;

    std::ifstream file(path, std::ios::binary);
    if (!file.is_open())
    {
        error = "cache entry exists but cannot be opened: " + Paths::ToUtf8(path);
        return ReadResult::Corrupt;
    }
    file.seekg(0, std::ios::end);
    const std::streamoff end = file.tellg();
    file.seekg(0, std::ios::beg);
    if (end <= 0 || static_cast<uint64_t>(end) > kMaxArtifactBytes + 256)
    {
        error = "cache entry has an invalid size";
        return ReadResult::Corrupt;
    }
    std::vector<uint8_t> raw(static_cast<size_t>(end));
    file.read(reinterpret_cast<char*>(raw.data()), end);
    if (!file)
    {
        error = "short read while loading cache entry";
        return ReadResult::Corrupt;
    }

    size_t offset = 0;
    auto corrupt = [&](const std::string& why) {
        error = why + " (" + Paths::ToUtf8(path) + ")";
        payload.clear();
        return ReadResult::Corrupt;
    };
    if (raw.size() < 8 + 4 + 4 + 32 + 4 || std::memcmp(raw.data(), kMagic, 8) != 0)
        return corrupt("bad import cache magic");
    offset = 8;
    uint32_t version = 0, storedType = 0;
    if (!GetU32(raw, offset, version) || version != kCacheVersion)
        return corrupt("unsupported import cache version");
    if (!GetU32(raw, offset, storedType) || storedType != static_cast<uint32_t>(type))
        return corrupt("cache entry asset type does not match metadata");
    if (offset + 32 > raw.size())
        return corrupt("truncated cache GUID");
    const std::string storedGuid(reinterpret_cast<const char*>(raw.data() + offset), 32);
    offset += 32;
    if (storedGuid != guid)
        return corrupt("cache entry GUID does not match its directory");

    uint32_t keyLength = 0;
    if (!GetU32(raw, offset, keyLength) || keyLength == 0 || keyLength > 128 ||
        offset + keyLength > raw.size())
        return corrupt("invalid cache key");
    const std::string storedKey(reinterpret_cast<const char*>(raw.data() + offset), keyLength);
    offset += keyLength;
    if (storedKey != cacheKey)
        return corrupt("cache key mismatch");

    uint64_t size = 0, storedHash = 0;
    if (!GetU64(raw, offset, size) || !GetU64(raw, offset, storedHash) ||
        size > kMaxArtifactBytes || size != raw.size() - offset)
        return corrupt("cache payload size mismatch");

    const uint64_t hash = HashBytes64(raw.data() + offset, static_cast<size_t>(size));
    if (hash != storedHash)
        return corrupt("cache payload checksum mismatch");

    payload.assign(raw.begin() + static_cast<std::ptrdiff_t>(offset), raw.end());
    return ReadResult::Hit;
}

bool ImportCache::Write(const std::filesystem::path& cacheRoot,
                        const AssetGuid& guid, AssetType type,
                        const std::string& cacheKey,
                        const std::vector<uint8_t>& payload, std::string& error)
{
    if (!IsValidAssetGuid(guid) || cacheKey.empty() || cacheKey.size() > 128)
    {
        error = "invalid cache entry identity";
        return false;
    }
    if (payload.size() > kMaxArtifactBytes)
    {
        error = "import artifact is too large to cache";
        return false;
    }

    std::filesystem::path path = EntryPath(cacheRoot, guid, cacheKey);
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec)
    {
        error = "cannot create import cache directory: " + ec.message();
        return false;
    }

    std::vector<uint8_t> raw;
    raw.reserve(payload.size() + 128);
    raw.insert(raw.end(), kMagic, kMagic + 8);
    PutU32(raw, kCacheVersion);
    PutU32(raw, static_cast<uint32_t>(type));
    raw.insert(raw.end(), guid.begin(), guid.end());
    PutU32(raw, static_cast<uint32_t>(cacheKey.size()));
    raw.insert(raw.end(), cacheKey.begin(), cacheKey.end());
    PutU64(raw, static_cast<uint64_t>(payload.size()));
    PutU64(raw, HashBytes64(payload.data(), payload.size()));
    raw.insert(raw.end(), payload.begin(), payload.end());

    std::filesystem::path temp = path;
    temp += ".tmp";
    {
        std::ofstream file(temp, std::ios::binary | std::ios::trunc);
        if (!file.is_open())
        {
            error = "cannot write import cache entry '" + Paths::ToUtf8(path) + "'";
            return false;
        }
        file.write(reinterpret_cast<const char*>(raw.data()),
                   static_cast<std::streamsize>(raw.size()));
        file.flush();
        if (!file.good())
        {
            error = "failed while writing import cache entry";
            return false;
        }
    }
    std::filesystem::remove(path, ec);
    ec.clear();
    std::filesystem::rename(temp, path, ec);
    if (ec)
    {
        std::filesystem::remove(temp, ec);
        error = "cannot publish import cache entry: " + ec.message();
        return false;
    }
    return true;
}

} // namespace Binax
