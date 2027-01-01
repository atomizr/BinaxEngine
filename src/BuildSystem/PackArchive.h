#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

namespace Binax::Pack
{
// .bxpack layout (all integers are little-endian)
//   header (48 bytes): magic[8], version, flags, entryCount, tocChecksum,
//                      tocOffset, tocSize, contentOffset
//   payload:           zlib streams, one per file
//   table of contents: [pathLength u16, compression u8, reserved u8,
//                       offset u64, storedSize u64, originalSize u64,
//                       crc32 u32, path bytes] * entryCount
//
// Every payload is compressed with zlib.  The CRC32 stored in the table of
// contents belongs to the uncompressed bytes, so a damaged archive is rejected
// before extracted content is used.
inline constexpr uint32_t kFormatVersion = 1;
inline constexpr uint32_t kFlagZlib = 1u << 0;
inline constexpr uint32_t kNoCompression = 0;
inline constexpr uint32_t kZlibCompression = 1;
inline constexpr size_t kHeaderSize = 48;

struct Entry
{
    std::string path;
    uint8_t compression = static_cast<uint8_t>(kZlibCompression);
    uint64_t offset = 0;
    uint64_t storedSize = 0;
    uint64_t originalSize = 0;
    uint32_t checksum = 0;
};

struct ArchiveStats
{
    size_t entryCount = 0;
    uint64_t originalBytes = 0;
    uint64_t storedBytes = 0;
    uint64_t archiveBytes = 0;
    uint64_t tocBytes = 0;
};

using ProgressCallback = std::function<void(float fraction, const std::string& label)>;

// Serializes files into a .bxpack.  Files are written as they are added, so
// large projects do not need to fit in memory at once.  Call Finish() to write
// the table of contents and atomically publish the archive.  Destroying an
// unfinished writer removes the temporary file.
class Writer
{
public:
    explicit Writer(const std::filesystem::path& outputPath);
    ~Writer();

    Writer(const Writer&) = delete;
    Writer& operator=(const Writer&) = delete;

    bool IsOpen() const { return m_Open; }
    bool AddFile(const std::filesystem::path& sourceFile,
                 const std::string& archivePath,
                 int compressionLevel,
                 std::string& error);
    bool AddBytes(const std::string& archivePath, const void* data,
                  size_t size, int compressionLevel, std::string& error);
    bool Finish(std::string& error, ArchiveStats* stats = nullptr);
    void Abort();

private:
    bool WriteFileRecord(const std::string& archivePath, const uint8_t* data,
                         size_t size, int compressionLevel, std::string& error);

    std::filesystem::path m_OutputPath;
    std::filesystem::path m_TempPath;
    std::vector<Entry> m_Entries;
    uint64_t m_WriteOffset = 0;
    bool m_Open = false;
    bool m_Finished = false;
    std::ofstream* m_Stream = nullptr;
};

class Archive
{
public:
    Archive() = default;
    ~Archive() = default;

    bool Open(const std::filesystem::path& path, std::string& error);
    void Close();

    bool IsOpen() const { return m_Open; }
    const std::filesystem::path& GetPath() const { return m_Path; }
    const std::vector<Entry>& GetEntries() const { return m_Entries; }
    size_t GetEntryCount() const { return m_Entries.size(); }
    uint64_t GetArchiveBytes() const { return m_ArchiveBytes; }
    uint64_t GetOriginalBytes() const { return m_OriginalBytes; }
    uint64_t GetStoredBytes() const { return m_StoredBytes; }
    uint64_t GetFingerprint() const { return m_Fingerprint; }
    std::string GetFingerprintHex() const;
    const Entry* Find(const std::string& archivePath) const;

    bool ReadFile(const std::string& archivePath, std::vector<uint8_t>& out,
                  std::string& error) const;
    bool ReadFile(const Entry& entry, std::vector<uint8_t>& out,
                  std::string& error) const;
    // Recompresses nothing: inflates every entry and verifies sizes and CRC32.
    bool Verify(std::string& error, const ProgressCallback& progress = {}) const;
    bool ExtractAll(const std::filesystem::path& destination, std::string& error,
                    const ProgressCallback& progress = {}) const;
    bool ExtractTo(const Entry& entry, const std::filesystem::path& destination,
                   std::string& error) const;

    static std::string NormalizeEntryPath(const std::string& path);
    static bool IsSafeEntryPath(const std::string& path);

private:
    std::filesystem::path m_Path;
    std::vector<Entry> m_Entries;
    uint64_t m_ContentOffset = kHeaderSize;
    uint64_t m_ArchiveBytes = 0;
    uint64_t m_OriginalBytes = 0;
    uint64_t m_StoredBytes = 0;
    uint64_t m_Fingerprint = 0;
    bool m_Open = false;
};

// Extracts a pack into a content-addressed cache and returns the directory
// that can be used as the runtime project root.  Existing complete caches are
// reused; an interrupted or outdated extraction is replaced.  Set
// BINAX_GAME_CACHE to override the cache base directory.
bool MountForRuntime(const std::filesystem::path& packPath,
                     std::filesystem::path& outContentRoot,
                     std::string& error,
                     const ProgressCallback& progress = {});

std::filesystem::path GetRuntimeCacheBase();

// Read-only virtual filesystem used by the standalone runtime.  While a pack
// is mounted here, shader sources (including their #include graph) are read
// directly from archive entries instead of loose files on disk.  The editor
// never activates this mount, so its live shader editing keeps working.
bool SetRuntimeArchive(const std::filesystem::path& packPath, std::string& error);
void ClearRuntimeArchive();
bool HasRuntimeArchive();
// Maps an absolute project/runtime path (or an archive-relative path) to a
// path stored inside the active .bxpack.  Returns false when no entry matches.
bool TryMapRuntimeFile(const std::string& filePath, std::string& archivePath);
bool ReadRuntimeFile(const std::string& archivePath, std::vector<uint8_t>& out,
                     std::string& error);
} // namespace Binax::Pack
