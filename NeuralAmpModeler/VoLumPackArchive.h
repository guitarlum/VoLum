#pragma once

// A `.volumpack` is a zip archive, and this is the whole zip implementation.
//
// STORE only - method 0, no compression. That is a deliberate constraint, not a
// shortcut: the payload is already-compressed `.nam` and `.wav` files plus a few KB
// of JSON, so deflate would buy almost nothing, and it would cost a compression
// dependency in a plugin that ships as a single binary on three hosts. Method 0
// needs a CRC32 and a handful of little-endian records, which fits in one header.
//
// Written to be read by anything: a Pack opens in Explorer, Finder, and every
// unzip tool, so a user whose VoLum will not start can still get their captures
// back out by hand. That is worth more than a few percent of file size.
//
// Deliberately knows nothing about VoLum content: it moves named byte blobs. The
// manifest and the library semantics are in VoLumPack.h.
//
// Tests: tests/test_volum_pack.cpp.

#include <algorithm>
#include <bit>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_set>
#include <vector>

#include "VoLumSettingsFileIO.h"

namespace volum::pack
{

// ZIP32 permits much larger counts/sizes than VoLum can safely materialize in a
// plug-in host. These ceilings still allow thousands of captures and a 1 GiB
// library while bounding the in-memory STORE parser.
inline constexpr size_t kMaxArchiveEntries = 4096;
inline constexpr uint64_t kMaxArchiveUncompressedBytes = 1024ull * 1024ull * 1024ull;
inline constexpr uint64_t kMaxArchiveFileBytes = kMaxArchiveUncompressedBytes + 32ull * 1024ull * 1024ull;

struct ArchiveEntry
{
  std::string name; // forward-slash relative path inside the archive
  std::string data;
};

// Failure injection for the archive writer. Production callers leave this null;
// Pack regression tests use it to model failure after the temporary file is
// complete but before it atomically replaces the destination.
struct ArchiveWriteTestHooks
{
  bool failAfterDestinationOpen = false;
};

// ---------------------------------------------------------------------------
// CRC32 (zip's polynomial, reflected, slicing-by-8)
// ---------------------------------------------------------------------------

namespace detail
{
struct Crc32Tables
{
  uint32_t t[8][256]{};

  Crc32Tables()
  {
    for (uint32_t i = 0; i < 256; ++i)
    {
      uint32_t c = i;
      for (int k = 0; k < 8; ++k)
        c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
      t[0][i] = c;
    }
    for (uint32_t i = 0; i < 256; ++i)
      for (int k = 1; k < 8; ++k)
        t[k][i] = (t[k - 1][i] >> 8) ^ t[0][t[k - 1][i] & 0xFFu];
  }
};

inline const Crc32Tables& GetCrc32Tables()
{
  static const Crc32Tables tables;
  return tables;
}
} // namespace detail

inline uint32_t Crc32(const void* data, size_t size, uint32_t seed = 0)
{
  const auto& t = detail::GetCrc32Tables().t;
  uint32_t crc = seed ^ 0xFFFFFFFFu;
  const auto* p = static_cast<const unsigned char*>(data);
  if (!p || size == 0)
    return crc ^ 0xFFFFFFFFu;

  if constexpr (std::endian::native == std::endian::little)
  {
    while (size >= 8)
    {
      uint32_t lo = 0;
      uint32_t hi = 0;
      std::memcpy(&lo, p, 4);
      std::memcpy(&hi, p + 4, 4);
      lo ^= crc;
      crc = t[7][lo & 0xFFu] ^ t[6][(lo >> 8) & 0xFFu] ^ t[5][(lo >> 16) & 0xFFu] ^ t[4][lo >> 24]
            ^ t[3][hi & 0xFFu] ^ t[2][(hi >> 8) & 0xFFu] ^ t[1][(hi >> 16) & 0xFFu] ^ t[0][hi >> 24];
      p += 8;
      size -= 8;
    }
  }
  while (size--)
    crc = t[0][(crc ^ *p++) & 0xFFu] ^ (crc >> 8);
  return crc ^ 0xFFFFFFFFu;
}

inline uint32_t Crc32(const std::string& data, uint32_t seed = 0)
{
  return Crc32(static_cast<const void*>(data.data()), data.size(), seed);
}

namespace detail
{
inline void PutU16(std::string& out, uint16_t v)
{
  out.push_back(static_cast<char>(v & 0xFF));
  out.push_back(static_cast<char>((v >> 8) & 0xFF));
}

inline void PutU32(std::string& out, uint32_t v)
{
  for (int i = 0; i < 4; ++i)
    out.push_back(static_cast<char>((v >> (8 * i)) & 0xFF));
}

inline uint16_t GetU16(const std::string& in, size_t at)
{
  if (at + 2 > in.size())
    return 0;
  return static_cast<uint16_t>(static_cast<unsigned char>(in[at]) | (static_cast<unsigned char>(in[at + 1]) << 8));
}

inline uint32_t GetU32(const std::string& in, size_t at)
{
  if (at + 4 > in.size())
    return 0;
  uint32_t v = 0;
  for (int i = 0; i < 4; ++i)
    v |= static_cast<uint32_t>(static_cast<unsigned char>(in[at + i])) << (8 * i);
  return v;
}

inline constexpr uint32_t kLocalSig = 0x04034b50u;
inline constexpr uint32_t kCentralSig = 0x02014b50u;
inline constexpr uint32_t kEocdSig = 0x06054b50u;

inline std::string CaseFoldEntryName(std::string name)
{
  std::transform(
    name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return name;
}

// A name that escapes the archive root, or that a filesystem would refuse. Checked
// on both write and read: an archive is a file from the internet, and "../" in an
// entry name is the oldest way to make an unzip write outside its target.
inline bool SafeEntryName(const std::string& name)
{
  if (name.empty() || name.size() > 512)
    return false;
  if (name.front() == '/' || name.front() == '\\')
    return false;
  if (name.find('\\') != std::string::npos)
    return false; // archives use '/', a backslash is a name here
  if (name.find(':') != std::string::npos)
    return false; // drive letters, NTFS streams
  size_t start = 0;
  while (start <= name.size())
  {
    const size_t slash = name.find('/', start);
    const std::string part = name.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
    if (part == ".." || part == "." || part.empty())
      return false;
    if (slash == std::string::npos)
      break;
    start = slash + 1;
  }
  return true;
}
} // namespace detail

// ---------------------------------------------------------------------------
// Write
// ---------------------------------------------------------------------------

namespace detail
{
struct ValidatedArchiveSize
{
  bool ok = false;
  size_t exactBytes = 0;
};

inline ValidatedArchiveSize ValidateArchiveEntries(const std::vector<ArchiveEntry>& entries, std::string* error)
{
  if (entries.size() > kMaxArchiveEntries)
  {
    if (error)
      *error = "Pack exceeds the 1 GiB / 4,096 files limit";
    return {};
  }
  std::unordered_set<std::string> foldedNames;
  foldedNames.reserve(entries.size());
  uint64_t totalBytes = 0;
  uint64_t exactBytes = 22;
  for (const auto& e : entries)
  {
    if (!SafeEntryName(e.name))
      return {};
    if (!foldedNames.insert(CaseFoldEntryName(e.name)).second)
      return {};
    totalBytes += static_cast<uint64_t>(e.data.size());
    if (e.data.size() > UINT32_MAX || totalBytes > kMaxArchiveUncompressedBytes)
    {
      if (error)
        *error = "Pack exceeds the 1 GiB / 4,096 files limit";
      return {};
    }
    exactBytes += 30ull + e.name.size() + e.data.size() + 46ull + e.name.size();
  }
  return {true, static_cast<size_t>(exactBytes)};
}
} // namespace detail

// Serialize entries into a STORE-method zip. Returns "" when an entry name is not
// safe to write (see SafeEntryName), because a Pack we would refuse to read is not
// a Pack worth writing.
inline std::string BuildArchive(const std::vector<ArchiveEntry>& entries, std::string* error = nullptr)
{
  using namespace detail;
  const auto valid = ValidateArchiveEntries(entries, error);
  if (!valid.ok)
    return {};

  std::string out;
  out.reserve(valid.exactBytes);
  struct Central
  {
    const std::string* name;
    uint32_t crc;
    uint32_t size;
    uint32_t offset;
  };
  std::vector<Central> central;
  central.reserve(entries.size());

  for (const auto& e : entries)
  {
    const uint32_t crc = Crc32(e.data);
    const uint32_t size = static_cast<uint32_t>(e.data.size());
    const uint32_t offset = static_cast<uint32_t>(out.size());

    PutU32(out, kLocalSig);
    PutU16(out, 20); // version needed
    PutU16(out, 0x800); // bit 11: the entry name is UTF-8
    PutU16(out, 0); // method 0 = STORE
    PutU16(out, 0); // mod time - fixed, so the same library exports byte-identical
    PutU16(out, 0); // mod date
    PutU32(out, crc);
    PutU32(out, size); // compressed
    PutU32(out, size); // uncompressed
    PutU16(out, static_cast<uint16_t>(e.name.size()));
    PutU16(out, 0); // extra len
    out += e.name;
    out += e.data;

    central.push_back({&e.name, crc, size, offset});
  }

  const uint32_t cdOffset = static_cast<uint32_t>(out.size());
  for (const auto& c : central)
  {
    PutU32(out, kCentralSig);
    PutU16(out, 20); // version made by
    PutU16(out, 20); // version needed
    PutU16(out, 0x800); // bit 11: the entry name is UTF-8
    PutU16(out, 0); // method
    PutU16(out, 0); // time
    PutU16(out, 0); // date
    PutU32(out, c.crc);
    PutU32(out, c.size);
    PutU32(out, c.size);
    PutU16(out, static_cast<uint16_t>(c.name->size()));
    PutU16(out, 0); // extra
    PutU16(out, 0); // comment
    PutU16(out, 0); // disk
    PutU16(out, 0); // internal attrs
    PutU32(out, 0); // external attrs
    PutU32(out, c.offset);
    out += *c.name;
  }
  const uint32_t cdSize = static_cast<uint32_t>(out.size()) - cdOffset;

  PutU32(out, kEocdSig);
  PutU16(out, 0); // this disk
  PutU16(out, 0); // disk with cd
  PutU16(out, static_cast<uint16_t>(central.size()));
  PutU16(out, static_cast<uint16_t>(central.size()));
  PutU32(out, cdSize);
  PutU32(out, cdOffset);
  PutU16(out, 0); // comment len
  return out;
}

// ---------------------------------------------------------------------------
// Read
// ---------------------------------------------------------------------------

struct ReadResult
{
  bool ok = false;
  std::string error;
  std::vector<ArchiveEntry> entries;

  explicit operator bool() const { return ok; }
  const std::string* Find(const std::string& name) const
  {
    for (const auto& e : entries)
      if (e.name == name)
        return &e.data;
    return nullptr;
  }
};

// Parse a STORE-method zip. Every failure is reported rather than thrown, and a
// failure means no entries at all: a half-read Pack must never look like a small
// Pack, or a truncated download would silently import as a partial library.
inline ReadResult ParseArchive(const std::string& blob)
{
  using namespace detail;
  ReadResult res;
  auto fail = [](std::string why) {
    ReadResult bad;
    bad.error = std::move(why);
    return bad;
  };
  if (blob.size() > kMaxArchiveFileBytes)
    return fail("Pack file is too large");
  if (blob.size() < 22)
    return fail("not a Pack file (too small)");

  // The end-of-central-directory record is last, but may be followed by a comment,
  // so scan backwards for its signature.
  size_t eocd = std::string::npos;
  const size_t lowest = blob.size() >= 22 + 65535 ? blob.size() - (22 + 65535) : 0;
  for (size_t i = blob.size() - 22 + 1; i-- > lowest;)
  {
    if (GetU32(blob, i) == kEocdSig)
    {
      eocd = i;
      break;
    }
  }
  if (eocd == std::string::npos)
    return fail("not a Pack file (no archive directory)");

  const uint16_t count = GetU16(blob, eocd + 10);
  const uint32_t cdSize = GetU32(blob, eocd + 12);
  const uint32_t cdOffset = GetU32(blob, eocd + 16);
  if (static_cast<size_t>(cdOffset) + cdSize > blob.size())
    return fail("Pack file is truncated");
  if (count > kMaxArchiveEntries)
    return fail("Pack contains too many files");

  size_t at = cdOffset;
  uint64_t totalBytes = 0;
  std::unordered_set<std::string> names;
  std::unordered_set<std::string> foldedNames;
  names.reserve(count);
  foldedNames.reserve(count);
  res.entries.reserve(count);
  for (uint16_t i = 0; i < count; ++i)
  {
    if (at + 46 > blob.size() || GetU32(blob, at) != kCentralSig)
      return fail("Pack directory is damaged");
    const uint16_t method = GetU16(blob, at + 10);
    const uint32_t crc = GetU32(blob, at + 16);
    const uint32_t csize = GetU32(blob, at + 20);
    const uint32_t usize = GetU32(blob, at + 24);
    const uint16_t nameLen = GetU16(blob, at + 28);
    const uint16_t extraLen = GetU16(blob, at + 30);
    const uint16_t commentLen = GetU16(blob, at + 32);
    const uint32_t localOffset = GetU32(blob, at + 42);
    const uint64_t centralRecordSize =
      static_cast<uint64_t>(46) + nameLen + static_cast<uint64_t>(extraLen) + commentLen;
    if (centralRecordSize > blob.size() - at)
      return fail("Pack directory is damaged");
    const std::string name = blob.substr(at + 46, nameLen);
    at += static_cast<size_t>(centralRecordSize);

    if (name.empty() || name.back() == '/')
      continue; // directory entry: nothing to extract
    if (method != 0)
      return fail("Pack uses an unsupported compression method");
    if (!SafeEntryName(name))
      return fail("Pack contains an unsafe file path");
    if (!names.insert(name).second)
      return fail("Pack contains a duplicate file entry");
    if (!foldedNames.insert(CaseFoldEntryName(name)).second)
      return fail("Pack contains file paths that differ only by case");
    if (csize != usize)
      return fail("Pack directory is damaged");
    totalBytes += usize;
    if (totalBytes > kMaxArchiveUncompressedBytes)
      return fail("Pack expands to too large a library");

    // The local header repeats the name; the data follows it.
    if (static_cast<size_t>(localOffset) + 30 > blob.size() || GetU32(blob, localOffset) != kLocalSig)
      return fail("Pack file is damaged");
    const uint16_t localNameLen = GetU16(blob, localOffset + 26);
    const uint16_t localExtraLen = GetU16(blob, localOffset + 28);
    const size_t dataAt = static_cast<size_t>(localOffset) + 30 + localNameLen + localExtraLen;
    if (dataAt + usize > blob.size())
      return fail("Pack file is truncated");
    if (localNameLen != nameLen || blob.compare(static_cast<size_t>(localOffset) + 30, localNameLen, name) != 0)
      return fail("Pack directory is damaged");
    if (Crc32(static_cast<const void*>(blob.data() + dataAt), static_cast<size_t>(usize)) != crc)
      return fail("Pack file is corrupt (checksum mismatch in \"" + name + "\")");
    std::string data = blob.substr(dataAt, usize);
    res.entries.push_back({name, std::move(data)});
  }

  res.ok = true;
  return res;
}

// ---------------------------------------------------------------------------
// Filesystem convenience
// ---------------------------------------------------------------------------

inline bool ReadWholeFile(const std::filesystem::path& path, std::string& out)
{
  out.clear();
  std::error_code ec;
  if (std::filesystem::is_directory(path, ec))
    return false;
  std::ifstream in(path, std::ios::binary);
  if (!in.is_open() || !in.good())
    return false;

  // Fast path for regular seekable files: size once and bulk-read into a single buffer.
  in.seekg(0, std::ios::end);
  const std::streampos endPos = in.tellg();
  if (in.good() && endPos != std::streampos(-1))
  {
    const auto rawSize = static_cast<std::streamoff>(endPos);
    if (rawSize < 0 || static_cast<uint64_t>(rawSize) > kMaxArchiveFileBytes)
      return false;
    const size_t expectedSize = static_cast<size_t>(rawSize);
    in.seekg(0, std::ios::beg);
    if (!in.good())
      return false;
    if (expectedSize > 0)
    {
      out.resize(expectedSize);
      size_t offset = 0;
      while (offset < expectedSize)
      {
        const std::streamsize toRead =
          static_cast<std::streamsize>(std::min<size_t>(expectedSize - offset, 64u * 1024u * 1024u));
        in.read(out.data() + offset, toRead);
        const std::streamsize got = in.gcount();
        if (got > 0)
          offset += static_cast<size_t>(got);
        if (in.bad())
        {
          out.clear();
          return false;
        }
        if (got < toRead || in.eof())
          break;
      }
      out.resize(offset);
      if (in.eof())
        return true;
    }
  }
  else
  {
    // Non-seekable stream (FIFO, pipe, etc.): clear seek failure and fall through to chunked reads.
    in.clear();
  }

  // Catch trailing bytes on growing files, zero-tellg virtual files, or non-seekable streams.
  char chunk[65536];
  while (!in.eof())
  {
    in.read(chunk, static_cast<std::streamsize>(sizeof(chunk)));
    const std::streamsize got = in.gcount();
    if (in.bad())
    {
      out.clear();
      return false;
    }
    if (got > 0)
    {
      const size_t n = static_cast<size_t>(got);
      if (static_cast<uint64_t>(out.size()) > kMaxArchiveFileBytes
          || n > static_cast<size_t>(kMaxArchiveFileBytes - static_cast<uint64_t>(out.size())))
      {
        out.clear();
        return false;
      }
      out.append(chunk, n);
    }
    else if (!in.eof())
    {
      break;
    }
  }
  return !in.bad();
}

inline bool WriteWholeFile(const std::filesystem::path& path, const std::string& data,
                           const ArchiveWriteTestHooks* testHooks = nullptr)
{
  std::error_code ec;
  const auto parent = path.parent_path();
  if (!parent.empty())
  {
    std::filesystem::create_directories(parent, ec);
    if (ec)
      return false;
  }
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out.good())
    return false;
  if (testHooks && testHooks->failAfterDestinationOpen)
  {
    out.close();
    return false;
  }
  out.write(data.data(), static_cast<std::streamsize>(data.size()));
  out.close();
  return out.good();
}

inline bool WriteWholeFileAtomically(const std::filesystem::path& path, const std::string& data,
                                     const ArchiveWriteTestHooks* testHooks = nullptr)
{
  std::error_code ec;
  const auto parent = path.parent_path();
  if (!parent.empty())
  {
    std::filesystem::create_directories(parent, ec);
    if (ec)
      return false;
  }
  const auto tmp = volum::MakeAtomicJsonTempPath(path);
  if (!WriteWholeFile(tmp, data))
    return false;
  if (testHooks && testHooks->failAfterDestinationOpen)
  {
    std::filesystem::remove(tmp, ec);
    return false;
  }
  if (!volum::ReplaceFileAtomically(tmp, path, ec))
  {
    std::error_code removeEc;
    std::filesystem::remove(tmp, removeEc);
    return false;
  }
  return true;
}

inline bool WriteArchiveToFile(const std::filesystem::path& path, const std::vector<ArchiveEntry>& entries,
                               const ArchiveWriteTestHooks* testHooks = nullptr, std::string* error = nullptr)
{
  using namespace detail;
  if (!ValidateArchiveEntries(entries, error).ok)
    return false;

  std::error_code ec;
  const auto parent = path.parent_path();
  if (!parent.empty())
  {
    std::filesystem::create_directories(parent, ec);
    if (ec)
      return false;
  }

  const auto tmp = volum::MakeAtomicJsonTempPath(path);
  auto cleanupTmp = [&]() {
    std::error_code removeEc;
    std::filesystem::remove(tmp, removeEc);
  };

  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out.good())
      return false;

    struct Central
    {
      const std::string* name;
      uint32_t crc;
      uint32_t size;
      uint32_t offset;
    };
    std::vector<Central> central;
    central.reserve(entries.size());

    std::string localHeader;
    localHeader.reserve(600);
    uint32_t offset = 0;
    size_t cdBytes = 22;

    for (const auto& e : entries)
    {
      const uint32_t crc = Crc32(e.data);
      const uint32_t size = static_cast<uint32_t>(e.data.size());

      localHeader.clear();
      PutU32(localHeader, kLocalSig);
      PutU16(localHeader, 20); // version needed
      PutU16(localHeader, 0x800); // bit 11: the entry name is UTF-8
      PutU16(localHeader, 0); // method 0 = STORE
      PutU16(localHeader, 0); // mod time - fixed, so the same library exports byte-identical
      PutU16(localHeader, 0); // mod date
      PutU32(localHeader, crc);
      PutU32(localHeader, size); // compressed
      PutU32(localHeader, size); // uncompressed
      PutU16(localHeader, static_cast<uint16_t>(e.name.size()));
      PutU16(localHeader, 0); // extra len
      localHeader += e.name;

      out.write(localHeader.data(), static_cast<std::streamsize>(localHeader.size()));
      if (!e.data.empty())
        out.write(e.data.data(), static_cast<std::streamsize>(e.data.size()));
      if (!out.good())
      {
        out.close();
        cleanupTmp();
        return false;
      }

      central.push_back({&e.name, crc, size, offset});
      offset += static_cast<uint32_t>(localHeader.size()) + size;
      cdBytes += 46u + e.name.size();
    }

    const uint32_t cdOffset = offset;
    std::string trailer;
    trailer.reserve(cdBytes);
    for (const auto& c : central)
    {
      PutU32(trailer, kCentralSig);
      PutU16(trailer, 20); // version made by
      PutU16(trailer, 20); // version needed
      PutU16(trailer, 0x800); // bit 11: the entry name is UTF-8
      PutU16(trailer, 0); // method
      PutU16(trailer, 0); // time
      PutU16(trailer, 0); // date
      PutU32(trailer, c.crc);
      PutU32(trailer, c.size);
      PutU32(trailer, c.size);
      PutU16(trailer, static_cast<uint16_t>(c.name->size()));
      PutU16(trailer, 0); // extra
      PutU16(trailer, 0); // comment
      PutU16(trailer, 0); // disk
      PutU16(trailer, 0); // internal attrs
      PutU32(trailer, 0); // external attrs
      PutU32(trailer, c.offset);
      trailer += *c.name;
    }
    const uint32_t cdSize = static_cast<uint32_t>(trailer.size());

    PutU32(trailer, kEocdSig);
    PutU16(trailer, 0); // this disk
    PutU16(trailer, 0); // disk with cd
    PutU16(trailer, static_cast<uint16_t>(central.size()));
    PutU16(trailer, static_cast<uint16_t>(central.size()));
    PutU32(trailer, cdSize);
    PutU32(trailer, cdOffset);
    PutU16(trailer, 0); // comment len

    out.write(trailer.data(), static_cast<std::streamsize>(trailer.size()));
    out.close();
    if (!out.good())
    {
      cleanupTmp();
      return false;
    }
  }

  if (testHooks && testHooks->failAfterDestinationOpen)
  {
    cleanupTmp();
    return false;
  }
  if (!volum::ReplaceFileAtomically(tmp, path, ec))
  {
    cleanupTmp();
    return false;
  }
  return true;
}

inline ReadResult ReadArchiveFromFile(const std::filesystem::path& path)
{
  std::error_code ec;
  const auto size = std::filesystem::file_size(path, ec);
  if (!ec && size > kMaxArchiveFileBytes)
  {
    ReadResult res;
    res.error = "Pack file is too large";
    return res;
  }
  std::string blob;
  if (!ReadWholeFile(path, blob))
  {
    ReadResult res;
    res.error = "could not read the Pack file";
    return res;
  }
  return ParseArchive(blob);
}

} // namespace volum::pack
