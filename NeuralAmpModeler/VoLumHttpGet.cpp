#include "VoLumHttpGet.h"

#ifdef _WIN32
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #include <chrono>
  #include <windows.h>
  #include <winhttp.h>

  #pragma comment(lib, "winhttp.lib")

namespace
{

struct InternetHandle
{
  HINTERNET value = nullptr;
  ~InternetHandle()
  {
    if (value)
      WinHttpCloseHandle(value);
  }
};

std::wstring Utf8ToWide(const char* text)
{
  if (!text || !*text)
    return {};
  const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, nullptr, 0);
  if (count <= 1)
    return {};
  std::wstring result(static_cast<size_t>(count), L'\0');
  if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, result.data(), count) == 0)
    return {};
  result.pop_back();
  return result;
}

} // namespace

bool VolumHttpGetString(const char* url, std::string& out, int timeoutMs)
{
  out.clear();
  const std::wstring wideUrl = Utf8ToWide(url);
  if (wideUrl.empty() || timeoutMs <= 0)
    return false;

  URL_COMPONENTS parts{};
  parts.dwStructSize = sizeof(parts);
  parts.dwSchemeLength = static_cast<DWORD>(-1);
  parts.dwHostNameLength = static_cast<DWORD>(-1);
  parts.dwUrlPathLength = static_cast<DWORD>(-1);
  parts.dwExtraInfoLength = static_cast<DWORD>(-1);
  if (!WinHttpCrackUrl(wideUrl.c_str(), 0, 0, &parts) || parts.nScheme != INTERNET_SCHEME_HTTPS)
    return false;

  const std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
  std::wstring path(parts.lpszUrlPath, parts.dwUrlPathLength);
  if (parts.dwExtraInfoLength)
    path.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
  if (path.empty())
    path = L"/";

  const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
  auto remainingMs = [&]() -> int {
    const auto now = std::chrono::steady_clock::now();
    if (now >= deadline)
      return 0;
    const auto rem = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
    return rem > 0 ? static_cast<int>(rem) : 1;
  };
  auto tightenTimeouts = [&](HINTERNET handle) -> bool {
    const int rem = remainingMs();
    return rem > 0 && WinHttpSetTimeouts(handle, rem, rem, rem, rem);
  };

  InternetHandle session{WinHttpOpen(
    L"VoLum update notifier", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
  if (!session.value || !tightenTimeouts(session.value))
    return false;

  InternetHandle connection{WinHttpConnect(session.value, host.c_str(), parts.nPort, 0)};
  if (!connection.value)
    return false;

  InternetHandle request{WinHttpOpenRequest(connection.value, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                            WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)};
  if (!request.value || !tightenTimeouts(request.value)
      || !WinHttpSendRequest(request.value, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)
      || !tightenTimeouts(request.value) || !WinHttpReceiveResponse(request.value, nullptr))
    return false;

  DWORD status = 0;
  DWORD statusSize = sizeof(status);
  if (!WinHttpQueryHeaders(request.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                           WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX)
      || status != 200)
    return false;

  constexpr size_t kMaximumBytes = 1024 * 1024;
  bool hasContentLength = false;
  DWORD contentLength = 0;
  DWORD contentLengthSize = sizeof(contentLength);
  if (WinHttpQueryHeaders(request.value, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                          WINHTTP_HEADER_NAME_BY_INDEX, &contentLength, &contentLengthSize, WINHTTP_NO_HEADER_INDEX))
  {
    if (contentLength > kMaximumBytes)
      return false;
    hasContentLength = true;
  }

  std::string body;
  if (hasContentLength)
    body.reserve(contentLength);
  for (;;)
  {
    if (!tightenTimeouts(request.value))
      return false;
    DWORD available = 0;
    if (!WinHttpQueryDataAvailable(request.value, &available))
      return false;
    if (available == 0)
    {
      if (hasContentLength && body.size() != static_cast<size_t>(contentLength))
        return false;
      out = std::move(body);
      return true;
    }
    if (available > kMaximumBytes - body.size())
      return false;
    if (!tightenTimeouts(request.value))
      return false;
    const size_t start = body.size();
    body.resize(start + available);
    DWORD read = 0;
    if (!WinHttpReadData(request.value, body.data() + start, available, &read))
      return false;
    body.resize(start + read);
    if (std::chrono::steady_clock::now() > deadline)
      return false;
  }
}

#elif !defined(__linux__)
// Linux defines VolumHttpGetString in VoLumHttpGetLinux.cpp (dlopen of libcurl.so.4).

bool VolumHttpGetString(const char*, std::string& out, int)
{
  out.clear();
  return false;
}

#endif
