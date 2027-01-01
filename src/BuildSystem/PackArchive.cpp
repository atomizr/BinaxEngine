#include "BuildSystem/PackArchive.h"

#include "Utils/Paths.h"

#include <zlib.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <memory>
#include <mutex>
#include <system_error>
#include <unordered_set>

namespace Binax::Pack
{
namespace fs = std::filesystem;

namespace
{
constexpr std::array<uint8_t, 8> kMagic = {
    'B', 'X', 'P', 'K', '\r', '\n', 0x1A, '\n'};
constexpr uint64_t kMaxEntryBytes = 0xFFFFFFFFull;
constexpr uint32_t kMaxEntries = 1000000u;

uint64_t MakeUniqueId()
{
    static std::atomic<uint64_t> counter{0};
    const uint64_t now = static_cast<uint64_t>(
        std::chrono::high_resolution_clock::now().time_since_epoch().count());
    return now ^ (++counter * 0x9E3779B97F4A7C15ull);
}

void WriteU16(std::vector<uint8_t>& out, uint16_t value)
{
    out.push_back(static_cast<uint8_t>(value & 0xFF));
    out.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
}

void WriteU32(std::vector<uint8_t>& out, uint32_t value)
{
    for (int i = 0; i < 4; ++i)
        out.push_back(static_cast<uint8_t>((value >> (i * 8)) & 0xFF));
}

void WriteU64(std::vector<uint8_t>& out, uint64_t value)
{
    for (int i = 0; i < 8; ++i)
        out.push_back(static_cast<uint8_t>((value >> (i * 8)) & 0xFF));
}

uint16_t ReadU16(const uint8_t* p)
{
    return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

uint32_t ReadU32(const uint8_t* p)
{
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

uint64_t ReadU64(const uint8_t* p)
{
    uint64_t value = 0;
    for (int i = 0; i < 8; ++i)
        value |= static_cast<uint64_t>(p[i]) << (i * 8);
    return value;
}

bool AddWithoutOverflow(uint64_t a, uint64_t b, uint64_t& out)
{
    if (a > std::numeric_limits<uint64_t>::max() - b)
        return false;
    out = a + b;
    return true;
}

uint32_t Crc32(const uint8_t* data, size_t size)
{
    uLong crc = crc32(0L, Z_NULL, 0);
    const uint8_t* cursor = data;
    size_t remaining = size;
    while (remaining > 0)
    {
        const size_t chunk = std::min<size_t>(
            remaining, static_cast<size_t>(std::numeric_limits<uInt>::max()));
        crc = crc32(crc, cursor, static_cast<uInt>(chunk));
        cursor += chunk;
        remaining -= chunk;
    }
    return static_cast<uint32_t>(crc);
}

uint64_t Fnv1a(uint64_t hash, const void* data, size_t size)
{
    const auto* bytes = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < size; ++i)
    {
        hash ^= bytes[i];
        hash *= 1099511628211ull;
    }
    return hash;
}

bool ReadWholeFile(const fs::path& path, std::vector<uint8_t>& out,
                   std::string& error)
{
    std::error_code ec;
    const uintmax_t size = fs::file_size(path, ec);
    if (ec)
    {
        error = "cannot read file size for '" + Paths::ToUtf8(path) +
                "': " + ec.message();
        return false;
    }
    if (size > kMaxEntryBytes || size > static_cast<uintmax_t>(
            std::numeric_limits<size_t>::max()))
    {
        error = "file is too large for .bxpack (limit is 4 GiB): '" +
                Paths::ToUtf8(path) + "'";
        return false;
    }
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open())
    {
        error = "cannot open '" + Paths::ToUtf8(path) + "'";
        return false;
    }
    out.resize(static_cast<size_t>(size));
    if (size > 0)
        file.read(reinterpret_cast<char*>(out.data()),
                  static_cast<std::streamsize>(out.size()));
    if (!file)
    {
        error = "cannot read '" + Paths::ToUtf8(path) + "'";
        return false;
    }
    return true;
}

bool ReplaceFile(const fs::path& temp, const fs::path& destination,
                 std::string& error)
{
    std::error_code ec;
    fs::remove(destination, ec);
    ec.clear();
    fs::rename(temp, destination, ec);
    if (ec)
    {
        error = "cannot publish '" + Paths::ToUtf8(destination) +
                "': " + ec.message();
        return false;
    }
    return true;
}

bool WriteWholeFile(const fs::path& path, const void* data, size_t size,
                    std::string& error)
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
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file.is_open())
    {
        error = "cannot write '" + Paths::ToUtf8(path) + "'";
        return false;
    }
    if (size > 0)
        file.write(static_cast<const char*>(data),
                   static_cast<std::streamsize>(size));
    file.flush();
    if (!file)
    {
        error = "cannot write '" + Paths::ToUtf8(path) + "'";
        return false;
    }
    return true;
}
} // namespace

std::string Archive::NormalizeEntryPath(const std::string& path)
{
    std::string normalized = path;
    std::replace(normalized.begin(), normalized.end(), '\\', '/');
    while (normalized.rfind("./", 0) == 0)
        normalized.erase(0, 2);
    return normalized;
}

bool Archive::IsSafeEntryPath(const std::string& path)
{
    if (path.empty() || path.size() > 65535 || path.front() == '/' ||
        path.back() == '/' || path.find('\\') != std::string::npos ||
        path.find(':') != std::string::npos)
        return false;
    size_t start = 0;
    while (start <= path.size())
    {
        const size_t slash = path.find('/', start);
        const size_t end = slash == std::string::npos ? path.size() : slash;
        const std::string_view part(path.data() + start, end - start);
        if (part.empty() || part == "." || part == "..")
            return false;
        if (slash == std::string::npos)
            break;
        start = slash + 1;
    }
    return true;
}

Writer::Writer(const fs::path& outputPath)
    : m_OutputPath(outputPath)
{
    std::error_code ec;
    if (m_OutputPath.has_parent_path())
        fs::create_directories(m_OutputPath.parent_path(), ec);
    if (ec)
        return;

    m_TempPath = m_OutputPath;
    m_TempPath += ".tmp-" + std::to_string(MakeUniqueId());
    auto* stream = new std::ofstream(m_TempPath,
                                     std::ios::binary | std::ios::trunc);
    if (!stream->is_open())
    {
        delete stream;
        return;
    }
    const std::array<uint8_t, kHeaderSize> zero{};
    stream->write(reinterpret_cast<const char*>(zero.data()),
                  static_cast<std::streamsize>(zero.size()));
    if (!*stream)
    {
        stream->close();
        delete stream;
        fs::remove(m_TempPath, ec);
        return;
    }
    m_Stream = stream;
    m_WriteOffset = kHeaderSize;
    m_Open = true;
    m_Finished = false;
}

Writer::~Writer()
{
    Abort();
}

void Writer::Abort()
{
    if (m_Stream)
    {
        auto* stream = static_cast<std::ofstream*>(m_Stream);
        if (stream->is_open())
            stream->close();
        delete stream;
        m_Stream = nullptr;
    }
    if (!m_Finished && !m_TempPath.empty())
    {
        std::error_code ec;
        fs::remove(m_TempPath, ec);
    }
    m_Open = false;
}

bool Writer::AddFile(const fs::path& sourceFile, const std::string& archivePath,
                     int compressionLevel, std::string& error)
{
    std::vector<uint8_t> bytes;
    if (!ReadWholeFile(sourceFile, bytes, error))
        return false;
    return AddBytes(archivePath, bytes.data(), bytes.size(),
                    compressionLevel, error);
}

bool Writer::AddBytes(const std::string& archivePath, const void* data,
                      size_t size, int compressionLevel, std::string& error)
{
    if (!m_Open || !m_Stream || m_Finished)
    {
        error = "pack archive is not open for writing";
        return false;
    }
    return WriteFileRecord(archivePath, static_cast<const uint8_t*>(data),
                           size, compressionLevel, error);
}

bool Writer::WriteFileRecord(const std::string& archivePath,
                             const uint8_t* data, size_t size,
                             int compressionLevel, std::string& error)
{
    const std::string normalized = Archive::NormalizeEntryPath(archivePath);
    if (!Archive::IsSafeEntryPath(normalized))
    {
        error = "unsafe path in .bxpack: '" + archivePath + "'";
        return false;
    }
    if (m_Entries.size() >= kMaxEntries)
    {
        error = "too many files for a .bxpack archive";
        return false;
    }
    if (size > kMaxEntryBytes)
    {
        error = "file is too large for .bxpack (limit is 4 GiB): '" +
                normalized + "'";
        return false;
    }
    for (const Entry& existing : m_Entries)
    {
        if (existing.path == normalized)
        {
            error = "duplicate file in .bxpack: '" + normalized + "'";
            return false;
        }
    }

    const uLong sourceSize = static_cast<uLong>(size);
    uLongf compressedSize = compressBound(sourceSize);
    std::vector<uint8_t> compressed(static_cast<size_t>(compressedSize));
    const int level = std::clamp(compressionLevel, 1, 9);
    static const uint8_t kEmptySource = 0;
    const Bytef* source = data ? data : &kEmptySource;
    const int zr = compress2(compressed.data(), &compressedSize,
                             source, sourceSize, level);
    if (zr != Z_OK)
    {
        error = "zlib could not compress '" + normalized + "' (error " +
                std::to_string(zr) + ")";
        return false;
    }
    compressed.resize(static_cast<size_t>(compressedSize));

    auto* stream = static_cast<std::ofstream*>(m_Stream);
    stream->write(reinterpret_cast<const char*>(compressed.data()),
                  static_cast<std::streamsize>(compressed.size()));
    if (!*stream)
    {
        error = "cannot write payload for '" + normalized + "'";
        return false;
    }

    Entry entry;
    entry.path = normalized;
    entry.compression = static_cast<uint8_t>(kZlibCompression);
    entry.offset = m_WriteOffset;
    entry.storedSize = compressed.size();
    entry.originalSize = size;
    entry.checksum = Crc32(data, size);
    m_Entries.push_back(std::move(entry));
    m_WriteOffset += compressed.size();
    return true;
}

bool Writer::Finish(std::string& error, ArchiveStats* stats)
{
    if (!m_Open || !m_Stream || m_Finished)
    {
        error = "pack archive is not open for writing";
        return false;
    }
    auto* stream = static_cast<std::ofstream*>(m_Stream);

    std::vector<uint8_t> toc;
    toc.reserve(m_Entries.size() * 40);
    for (const Entry& entry : m_Entries)
    {
        WriteU16(toc, static_cast<uint16_t>(entry.path.size()));
        toc.push_back(entry.compression);
        toc.push_back(0);
        WriteU64(toc, entry.offset);
        WriteU64(toc, entry.storedSize);
        WriteU64(toc, entry.originalSize);
        WriteU32(toc, entry.checksum);
        toc.insert(toc.end(), entry.path.begin(), entry.path.end());
    }
    if (toc.size() > 0xFFFFFFFFull)
    {
        error = "pack table of contents is too large";
        return false;
    }

    const uint64_t tocOffset = m_WriteOffset;
    stream->write(reinterpret_cast<const char*>(toc.data()),
                  static_cast<std::streamsize>(toc.size()));
    if (!*stream)
    {
        error = "cannot write the .bxpack table of contents";
        return false;
    }

    std::array<uint8_t, kHeaderSize> header{};
    std::copy(kMagic.begin(), kMagic.end(), header.begin());
    auto put32 = [&](size_t offset, uint32_t value) {
        for (int i = 0; i < 4; ++i)
            header[offset + i] = static_cast<uint8_t>((value >> (i * 8)) & 0xFF);
    };
    auto put64 = [&](size_t offset, uint64_t value) {
        for (int i = 0; i < 8; ++i)
            header[offset + i] = static_cast<uint8_t>((value >> (i * 8)) & 0xFF);
    };
    put32(8, kFormatVersion);
    put32(12, kFlagZlib);
    put32(16, static_cast<uint32_t>(m_Entries.size()));
    put32(20, Crc32(toc.data(), toc.size()));
    put64(24, tocOffset);
    put64(32, toc.size());
    put64(40, kHeaderSize);

    stream->seekp(0, std::ios::beg);
    stream->write(reinterpret_cast<const char*>(header.data()),
                  static_cast<std::streamsize>(header.size()));
    stream->flush();
    if (!*stream)
    {
        error = "cannot write the .bxpack header";
        return false;
    }
    stream->close();
    delete stream;
    m_Stream = nullptr;
    m_Open = false;

    if (!ReplaceFile(m_TempPath, m_OutputPath, error))
        return false;
    m_Finished = true;
    if (stats)
    {
        stats->entryCount = m_Entries.size();
        stats->originalBytes = 0;
        stats->storedBytes = 0;
        for (const Entry& entry : m_Entries)
        {
            stats->originalBytes += entry.originalSize;
            stats->storedBytes += entry.storedSize;
        }
        stats->tocBytes = toc.size();
        stats->archiveBytes = kHeaderSize + stats->storedBytes + toc.size();
    }
    return true;
}

void Archive::Close()
{
    m_Entries.clear();
    m_Path.clear();
    m_ContentOffset = kHeaderSize;
    m_ArchiveBytes = 0;
    m_OriginalBytes = 0;
    m_StoredBytes = 0;
    m_Fingerprint = 0;
    m_Open = false;
}

bool Archive::Open(const fs::path& path, std::string& error)
{
    Close();
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open())
    {
        error = "cannot open .bxpack '" + Paths::ToUtf8(path) + "'";
        return false;
    }
    std::error_code ec;
    const uintmax_t archiveSize = fs::file_size(path, ec);
    if (ec || archiveSize < kHeaderSize)
    {
        error = "not a valid .bxpack archive (file is too small): '" +
                Paths::ToUtf8(path) + "'";
        return false;
    }

    std::array<uint8_t, kHeaderSize> header{};
    file.read(reinterpret_cast<char*>(header.data()),
              static_cast<std::streamsize>(header.size()));
    if (!file || !std::equal(kMagic.begin(), kMagic.end(), header.begin()))
    {
        error = "not a valid .bxpack archive (bad magic): '" +
                Paths::ToUtf8(path) + "'";
        return false;
    }
    const uint32_t version = ReadU32(header.data() + 8);
    const uint32_t flags = ReadU32(header.data() + 12);
    const uint32_t count = ReadU32(header.data() + 16);
    const uint32_t tocChecksum = ReadU32(header.data() + 20);
    const uint64_t tocOffset = ReadU64(header.data() + 24);
    const uint64_t tocSize = ReadU64(header.data() + 32);
    const uint64_t contentOffset = ReadU64(header.data() + 40);
    if (version != kFormatVersion)
    {
        error = "unsupported .bxpack version " + std::to_string(version) +
                " (expected " + std::to_string(kFormatVersion) + ")";
        return false;
    }
    if ((flags & kFlagZlib) == 0)
    {
        error = "unsupported .bxpack flags: zlib compression is required";
        return false;
    }
    if (count > kMaxEntries || contentOffset < kHeaderSize ||
        tocOffset < contentOffset || tocSize > archiveSize ||
        tocOffset > archiveSize - tocSize || tocSize > 512ull * 1024 * 1024)
    {
        error = "corrupt .bxpack header (table of contents is out of bounds)";
        return false;
    }

    std::vector<uint8_t> toc(static_cast<size_t>(tocSize));
    file.seekg(static_cast<std::streamoff>(tocOffset), std::ios::beg);
    if (tocSize > 0)
        file.read(reinterpret_cast<char*>(toc.data()),
                  static_cast<std::streamsize>(toc.size()));
    if (!file || Crc32(toc.data(), toc.size()) != tocChecksum)
    {
        error = "corrupt .bxpack table of contents (checksum mismatch)";
        return false;
    }

    std::vector<Entry> entries;
    entries.reserve(count);
    std::unordered_set<std::string> paths;
    size_t cursor = 0;
    uint64_t originalBytes = 0;
    uint64_t storedBytes = 0;
    for (uint32_t i = 0; i < count; ++i)
    {
        if (cursor + 32 > toc.size())
        {
            error = "corrupt .bxpack table of contents (truncated entry)";
            return false;
        }
        const uint8_t* p = toc.data() + cursor;
        Entry entry;
        const uint16_t pathLength = ReadU16(p);
        entry.compression = p[2];
        entry.offset = ReadU64(p + 4);
        entry.storedSize = ReadU64(p + 12);
        entry.originalSize = ReadU64(p + 20);
        entry.checksum = ReadU32(p + 28);
        cursor += 32;
        if (pathLength == 0 || cursor + pathLength > toc.size())
        {
            error = "corrupt .bxpack table of contents (invalid path length)";
            return false;
        }
        entry.path.assign(reinterpret_cast<const char*>(toc.data() + cursor),
                          pathLength);
        cursor += pathLength;
        if (entry.compression != kZlibCompression)
        {
            error = "unsupported compression in .bxpack entry '" + entry.path + "'";
            return false;
        }
        if (!IsSafeEntryPath(entry.path))
        {
            error = "unsafe path in .bxpack: '" + entry.path + "'";
            return false;
        }
        uint64_t end = 0;
        if (entry.originalSize > kMaxEntryBytes || entry.storedSize > kMaxEntryBytes ||
            entry.offset < contentOffset || entry.offset > tocOffset ||
            !AddWithoutOverflow(entry.offset, entry.storedSize, end) ||
            end > tocOffset)
        {
            error = "corrupt .bxpack entry bounds for '" + entry.path + "'";
            return false;
        }
        if (!paths.insert(entry.path).second)
        {
            error = "duplicate path in .bxpack: '" + entry.path + "'";
            return false;
        }
        originalBytes += entry.originalSize;
        storedBytes += entry.storedSize;
        entries.push_back(std::move(entry));
    }
    if (cursor != toc.size())
    {
        error = "corrupt .bxpack table of contents (trailing bytes)";
        return false;
    }

    m_Path = fs::absolute(path, ec).lexically_normal();
    m_Entries = std::move(entries);
    m_ContentOffset = contentOffset;
    m_ArchiveBytes = archiveSize;
    m_OriginalBytes = originalBytes;
    m_StoredBytes = storedBytes;
    m_Open = true;

    uint64_t fingerprint = 1469598103934665603ull;
    fingerprint = Fnv1a(fingerprint, header.data(), header.size());
    fingerprint = Fnv1a(fingerprint, toc.data(), toc.size());
    const uint64_t archiveSizeValue = archiveSize;
    fingerprint = Fnv1a(fingerprint, &archiveSizeValue, sizeof(archiveSizeValue));
    m_Fingerprint = fingerprint;
    return true;
}

std::string Archive::GetFingerprintHex() const
{
    static constexpr char hex[] = "0123456789abcdef";
    std::string out(16, '0');
    uint64_t value = m_Fingerprint;
    for (int i = 15; i >= 0; --i)
    {
        out[static_cast<size_t>(i)] = hex[value & 0xF];
        value >>= 4;
    }
    return out;
}

const Entry* Archive::Find(const std::string& archivePath) const
{
    const std::string normalized = NormalizeEntryPath(archivePath);
    for (const Entry& entry : m_Entries)
        if (entry.path == normalized)
            return &entry;
    return nullptr;
}

bool Archive::ReadFile(const std::string& archivePath,
                       std::vector<uint8_t>& out, std::string& error) const
{
    const Entry* entry = Find(archivePath);
    if (!entry)
    {
        error = "file is not in the .bxpack archive: '" + archivePath + "'";
        return false;
    }
    return ReadFile(*entry, out, error);
}

bool Archive::ReadFile(const Entry& entry, std::vector<uint8_t>& out,
                       std::string& error) const
{
    if (!m_Open)
    {
        error = "pack archive is not open";
        return false;
    }
    if (entry.compression != kZlibCompression)
    {
        error = "unsupported compression for '" + entry.path + "'";
        return false;
    }
    if (entry.offset < kHeaderSize || entry.storedSize > kMaxEntryBytes ||
        entry.originalSize > kMaxEntryBytes)
    {
        error = "invalid .bxpack entry: '" + entry.path + "'";
        return false;
    }

    std::ifstream file(m_Path, std::ios::binary);
    if (!file.is_open())
    {
        error = "cannot open .bxpack '" + Paths::ToUtf8(m_Path) + "'";
        return false;
    }
    std::vector<uint8_t> compressed(static_cast<size_t>(entry.storedSize));
    file.seekg(static_cast<std::streamoff>(entry.offset), std::ios::beg);
    if (entry.storedSize > 0)
        file.read(reinterpret_cast<char*>(compressed.data()),
                  static_cast<std::streamsize>(compressed.size()));
    if (!file)
    {
        error = "cannot read .bxpack payload for '" + entry.path + "'";
        return false;
    }

    const size_t originalSize = static_cast<size_t>(entry.originalSize);
    out.assign(std::max<size_t>(1, originalSize), 0);
    uLongf outputSize = static_cast<uLongf>(out.size());
    const int zr = uncompress(out.data(), &outputSize, compressed.data(),
                              static_cast<uLong>(compressed.size()));
    if (zr != Z_OK || outputSize != originalSize)
    {
        error = "zlib could not decompress '" + entry.path + "' (error " +
                std::to_string(zr) + ")";
        out.clear();
        return false;
    }
    out.resize(originalSize);
    if (Crc32(out.data(), out.size()) != entry.checksum)
    {
        error = "CRC32 mismatch in .bxpack entry '" + entry.path + "'";
        out.clear();
        return false;
    }
    return true;
}

bool Archive::Verify(std::string& error, const ProgressCallback& progress) const
{
    if (!m_Open)
    {
        error = "pack archive is not open";
        return false;
    }
    std::vector<uint8_t> bytes;
    for (size_t i = 0; i < m_Entries.size(); ++i)
    {
        if (!ReadFile(m_Entries[i], bytes, error))
            return false;
        if (progress)
        {
            progress(m_Entries.empty()
                         ? 1.0f
                         : static_cast<float>(i + 1) /
                               static_cast<float>(m_Entries.size()),
                     "Verifying " + m_Entries[i].path);
        }
    }
    return true;
}

bool Archive::ExtractTo(const Entry& entry, const fs::path& destination,
                        std::string& error) const
{
    if (!IsSafeEntryPath(entry.path))
    {
        error = "unsafe path in .bxpack: '" + entry.path + "'";
        return false;
    }
    std::vector<uint8_t> bytes;
    if (!ReadFile(entry, bytes, error))
        return false;
    const fs::path target = destination / Paths::FromUtf8(entry.path);
    const fs::path temp = target.string() + ".tmp-" +
                          std::to_string(MakeUniqueId());
    if (!WriteWholeFile(temp, bytes.data(), bytes.size(), error))
        return false;
    std::error_code ec;
    fs::remove(target, ec);
    ec.clear();
    fs::rename(temp, target, ec);
    if (ec)
    {
        error = "cannot extract '" + entry.path + "': " + ec.message();
        fs::remove(temp, ec);
        return false;
    }
    return true;
}

bool Archive::ExtractAll(const fs::path& destination, std::string& error,
                         const ProgressCallback& progress) const
{
    if (!m_Open)
    {
        error = "pack archive is not open";
        return false;
    }
    std::error_code ec;
    fs::create_directories(destination, ec);
    if (ec)
    {
        error = "cannot create extraction directory '" +
                Paths::ToUtf8(destination) + "': " + ec.message();
        return false;
    }
    for (size_t i = 0; i < m_Entries.size(); ++i)
    {
        if (!ExtractTo(m_Entries[i], destination, error))
            return false;
        if (progress)
        {
            progress(static_cast<float>(i + 1) /
                         static_cast<float>(std::max<size_t>(1, m_Entries.size())),
                     "Extracting " + m_Entries[i].path);
        }
    }
    return true;
}

fs::path GetRuntimeCacheBase()
{
    if (const char* overrideDir = std::getenv("BINAX_GAME_CACHE"))
    {
        if (overrideDir && *overrideDir)
            return Paths::FromUtf8(overrideDir);
    }
    std::error_code ec;
#ifdef _WIN32
    if (const char* local = std::getenv("LOCALAPPDATA"))
    {
        if (local && *local)
            return Paths::FromUtf8(local) / "BinaxEngine" / "GameCache";
    }
    return fs::temp_directory_path(ec) / "BinaxEngine" / "GameCache";
#else
    if (const char* cache = std::getenv("XDG_CACHE_HOME"))
    {
        if (cache && *cache)
            return Paths::FromUtf8(cache) / "BinaxEngine" / "GameCache";
    }
    if (const char* home = std::getenv("HOME"))
    {
        if (home && *home)
            return Paths::FromUtf8(home) / ".cache" / "BinaxEngine" / "GameCache";
    }
    return fs::temp_directory_path(ec) / "BinaxEngine" / "GameCache";
#endif
}

bool MountForRuntime(const fs::path& packPath, fs::path& outContentRoot,
                     std::string& error, const ProgressCallback& progress)
{
    outContentRoot.clear();
    Archive archive;
    if (!archive.Open(packPath, error))
        return false;

    const fs::path base = GetRuntimeCacheBase();
    const std::string id = "v1-" + archive.GetFingerprintHex() + "-" +
                           std::to_string(archive.GetEntryCount());
    const fs::path contentRoot = base / ("bxpack-" + id);
    const fs::path marker = contentRoot / ".bxpack-complete";
    const std::string markerText = id + "\n" +
        std::to_string(archive.GetArchiveBytes()) + "\n";
    std::error_code ec;
    {
        std::ifstream existing(marker, std::ios::binary);
        std::string existingText((std::istreambuf_iterator<char>(existing)),
                                 std::istreambuf_iterator<char>());
        if (existingText == markerText)
        {
            outContentRoot = contentRoot;
            return true;
        }
    }

    fs::create_directories(base, ec);
    if (ec)
    {
        error = "cannot create runtime cache '" + Paths::ToUtf8(base) +
                "': " + ec.message();
        return false;
    }
    const fs::path staging = base / (contentRoot.filename().string() +
                                     ".partial-" + std::to_string(MakeUniqueId()));
    if (!archive.ExtractAll(staging, error, progress))
    {
        fs::remove_all(staging, ec);
        return false;
    }
    if (!WriteWholeFile(staging / ".bxpack-complete", markerText.data(),
                        markerText.size(), error))
    {
        fs::remove_all(staging, ec);
        return false;
    }

    // Publish the fully verified extraction.  If another process won the race,
    // both directories contain the same content and either one is valid.
    fs::remove_all(contentRoot, ec);
    ec.clear();
    fs::rename(staging, contentRoot, ec);
    if (ec)
    {
        std::ifstream winner(marker, std::ios::binary);
        std::string winnerText((std::istreambuf_iterator<char>(winner)),
                               std::istreambuf_iterator<char>());
        if (winnerText == markerText)
        {
            fs::remove_all(staging, ec);
            outContentRoot = contentRoot;
            return true;
        }
        fs::remove_all(staging, ec);
        error = "cannot publish extracted game content at '" +
                Paths::ToUtf8(contentRoot) + "'";
        return false;
    }
    outContentRoot = contentRoot;
    return true;
}

namespace
{
struct RuntimeArchiveState
{
    std::mutex Mutex;
    std::unique_ptr<Archive> Packed;
};

RuntimeArchiveState& RuntimeArchive()
{
    static RuntimeArchiveState state;
    return state;
}
} // namespace

bool SetRuntimeArchive(const fs::path& packPath, std::string& error)
{
    auto opened = std::make_unique<Archive>();
    if (!opened->Open(packPath, error))
        return false;
    RuntimeArchiveState& state = RuntimeArchive();
    std::lock_guard<std::mutex> lock(state.Mutex);
    state.Packed = std::move(opened);
    return true;
}

void ClearRuntimeArchive()
{
    RuntimeArchiveState& state = RuntimeArchive();
    std::lock_guard<std::mutex> lock(state.Mutex);
    state.Packed.reset();
}

bool HasRuntimeArchive()
{
    RuntimeArchiveState& state = RuntimeArchive();
    std::lock_guard<std::mutex> lock(state.Mutex);
    return state.Packed != nullptr;
}

bool TryMapRuntimeFile(const std::string& filePath, std::string& archivePath)
{
    RuntimeArchiveState& state = RuntimeArchive();
    std::lock_guard<std::mutex> lock(state.Mutex);
    if (!state.Packed)
        return false;

    std::string candidate = filePath;
    std::replace(candidate.begin(), candidate.end(), '\\', '/');
    candidate = Archive::NormalizeEntryPath(candidate);
    if (const Entry* direct = state.Packed->Find(candidate))
    {
        archivePath = direct->path;
        return true;
    }

    const fs::path asPath = Paths::FromUtf8(filePath);
    if (asPath.is_absolute())
    {
        std::error_code ec;
        const fs::path relative = asPath.lexically_relative(Paths::GetProjectRoot());
        if (ec || relative.empty() || *relative.begin() == "..")
            return false;
        std::string mapped = Paths::ToUtf8(relative);
        std::replace(mapped.begin(), mapped.end(), '\\', '/');
        mapped = Archive::NormalizeEntryPath(mapped);
        if (const Entry* found = state.Packed->Find(mapped))
        {
            archivePath = found->path;
            return true;
        }
    }
    return false;
}

bool ReadRuntimeFile(const std::string& archivePath, std::vector<uint8_t>& out,
                     std::string& error)
{
    RuntimeArchiveState& state = RuntimeArchive();
    std::lock_guard<std::mutex> lock(state.Mutex);
    if (!state.Packed)
    {
        error = "no runtime .bxpack is mounted";
        return false;
    }
    return state.Packed->ReadFile(archivePath, out, error);
}
} // namespace Binax::Pack
