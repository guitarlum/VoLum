#pragma once

#include <array>
#include <filesystem>
#include <fstream>
#include <system_error>

#if __has_include(<nlohmann/json.hpp>)
  #include <nlohmann/json.hpp>
#else
  #include <json.hpp>
#endif

namespace volum::ui
{
// Imports have already been validated. A file replaced or truncated on disk
// afterwards must not send malformed JSON into an audition. Remember only
// successful inspections in this editor; never hold a model or file open.
class CapturePreview
{
public:
  bool Readable(const std::filesystem::path& path)
  {
    std::error_code ec;
    const auto modified = std::filesystem::last_write_time(path, ec);
    if (ec)
      return false;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec || !size)
      return false;
    for (const auto& entry : mRecent)
      if (entry.size == size && entry.modified == modified && entry.path == path)
        return true;

    std::ifstream file(path, std::ios::binary);
    if (!file)
      return false;
    const auto document = nlohmann::json::parse(file, nullptr, false);
    if (!document.is_object() || !document.contains("version") || !document["version"].is_string()
        || !document.contains("architecture") || !document["architecture"].is_string() || !document.contains("config")
        || !document["config"].is_object())
      return false;
    mRecent[mNext] = {path, modified, size};
    mNext = (mNext + 1) % mRecent.size();
    return true;
  }

private:
  struct Stamp
  {
    std::filesystem::path path;
    std::filesystem::file_time_type modified{};
    std::uintmax_t size = 0;
  };
  std::array<Stamp, 16> mRecent{};
  std::size_t mNext = 0;
};
} // namespace volum::ui
