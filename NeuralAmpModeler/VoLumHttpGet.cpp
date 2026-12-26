#include "VoLumHttpGet.h"

#ifdef _WIN32
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #include <chrono>
  #include <condition_variable>
  #include <cstdint>
  #include <memory>
  #include <mutex>
  #include <windows.h>
  #include <winhttp.h>

  #ifndef WINHTTP_OPTION_UNLOAD_NOTIFY_EVENT
    #define WINHTTP_OPTION_UNLOAD_NOTIFY_EVENT 99
  #endif

  #pragma comment(lib, "winhttp.lib")

namespace
{

struct Win32Event
{
  HANDLE value = nullptr;
  ~Win32Event()
  {
    if (value)
      CloseHandle(value);
  }
};

struct InternetHandle
{
  HINTERNET value = nullptr;
  ~InternetHandle()
  {
    if (value)
      WinHttpCloseHandle(value);
  }
};

struct AsyncState
{
  std::mutex mu;
  std::condition_variable cv;
  DWORD event = 0;
  DWORD bytesRead = 0;
  bool failed = false;
  bool closed = false;
  char chunkBuf[16384]{};
};

void CALLBACK WinHttpStatusCallback(HINTERNET, DWORD_PTR dwContext, DWORD dwInternetStatus, LPVOID,
                                    DWORD dwStatusInformationLength)
{
  if (!dwContext)
    return;
  auto* holder = reinterpret_cast<std::shared_ptr<AsyncState>*>(dwContext);
  if (dwInternetStatus == WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING)
  {
    std::unique_ptr<std::shared_ptr<AsyncState>> owned(holder);
    {
      std::lock_guard<std::mutex> lock((*owned)->mu);
      (*owned)->closed = true;
    }
    (*owned)->cv.notify_all();
    return;
  }

  auto& state = **holder;
  if (dwInternetStatus == WINHTTP_CALLBACK_STATUS_REQUEST_ERROR)
  {
    {
      std::lock_guard<std::mutex> lock(state.mu);
      state.failed = true;
      state.event = dwInternetStatus;
    }
    state.cv.notify_one();
    return;
  }

  if (dwInternetStatus == WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE
      || dwInternetStatus == WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE
      || dwInternetStatus == WINHTTP_CALLBACK_STATUS_READ_COMPLETE)
  {
    {
      std::lock_guard<std::mutex> lock(state.mu);
      state.event = dwInternetStatus;
      if (dwInternetStatus == WINHTTP_CALLBACK_STATUS_READ_COMPLETE)
        state.bytesRead = dwStatusInformationLength;
    }
    state.cv.notify_one();
  }
}

bool ParseContentLength(HINTERNET request, size_t maxBytes, bool& hasContentLength, size_t& contentLength)
{
  hasContentLength = false;
  contentLength = 0;
  wchar_t buf[64]{};
  DWORD bytes = sizeof(buf) - sizeof(wchar_t);
  DWORD headerIndex = 0;
  if (!WinHttpQueryHeaders(
        request, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, buf, &bytes, &headerIndex))
  {
    // Only treat an actually absent header as chunked/unknown length; any other
    // error (including buffer overflow on huge lengths) must fail closed.
    return GetLastError() == ERROR_WINHTTP_HEADER_NOT_FOUND;
  }

  // Reject duplicate Content-Length headers rather than trusting only the first.
  DWORD nextLen = 0;
  if (WinHttpQueryHeaders(
        request, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &nextLen, &headerIndex)
      || GetLastError() != ERROR_WINHTTP_HEADER_NOT_FOUND)
    return false;

  const size_t chars = bytes / sizeof(wchar_t);
  size_t start = 0;
  size_t end = chars;
  while (start < end && (buf[start] == L' ' || buf[start] == L'\t'))
    ++start;
  while (end > start && (buf[end - 1] == L' ' || buf[end - 1] == L'\t' || buf[end - 1] == L'\0'))
    --end;
  if (start == end)
    return false;

  uint64_t parsed = 0;
  for (size_t i = start; i < end; ++i)
  {
    const wchar_t ch = buf[i];
    if (ch < L'0' || ch > L'9')
      return false;
    const uint64_t digit = static_cast<uint64_t>(ch - L'0');
    if (parsed > (static_cast<uint64_t>(maxBytes) - digit) / 10)
      return false;
    parsed = parsed * 10 + digit;
  }

  hasContentLength = true;
  contentLength = static_cast<size_t>(parsed);
  return true;
}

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

  // Async WinHTTP lets us wait_until(deadline) on every phase (DNS, connect,
  // TLS, headers, body reads) and cancel cleanly by closing `request` on the
  // calling thread. Because VoLum runs inside a plugin DLL that a host may
  // unload as soon as this call returns, destructors unwind in strict order:
  //   1. `request`, `connection`, `session` close (cancelling in-flight I/O).
  //   2. `teardown` waits for HANDLE_CLOSING (if callback installed) and
  //      WINHTTP_OPTION_UNLOAD_NOTIFY_EVENT (if registered), ensuring zero
  //      WinHTTP worker threads remain inside WinHttpStatusCallback.
  //   3. `unloadEvent` closes only after WinHTTP has signaled it.
  Win32Event unloadEvent{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
  if (!unloadEvent.value)
    return false;

  auto state = std::make_shared<AsyncState>();
  bool callbackInstalled = false;
  bool unloadEventRegistered = false;
  struct TeardownGuard
  {
    std::shared_ptr<AsyncState>& state;
    bool& callbackInstalled;
    HANDLE unloadEvent;
    bool& unloadEventRegistered;
    ~TeardownGuard()
    {
      if (callbackInstalled)
      {
        std::unique_lock<std::mutex> lock(state->mu);
        state->cv.wait(lock, [&]() { return state->closed; });
      }
      if (unloadEventRegistered)
        WaitForSingleObject(unloadEvent, INFINITE);
    }
  } teardown{state, callbackInstalled, unloadEvent.value, unloadEventRegistered};

  InternetHandle session{WinHttpOpen(L"VoLum update notifier", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC)};
  if (!session.value || !tightenTimeouts(session.value))
    return false;

  unloadEventRegistered =
    WinHttpSetOption(session.value, WINHTTP_OPTION_UNLOAD_NOTIFY_EVENT, &unloadEvent.value, sizeof(unloadEvent.value))
    != FALSE;

  InternetHandle connection{WinHttpConnect(session.value, host.c_str(), parts.nPort, 0)};
  if (!connection.value)
    return false;

  InternetHandle request{WinHttpOpenRequest(connection.value, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                            WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)};
  if (!request.value)
    return false;

  auto* ctxHolder = new std::shared_ptr<AsyncState>(state);
  DWORD_PTR contextValue = reinterpret_cast<DWORD_PTR>(ctxHolder);
  if (!WinHttpSetOption(request.value, WINHTTP_OPTION_CONTEXT_VALUE, &contextValue, sizeof(contextValue))
      || WinHttpSetStatusCallback(request.value, WinHttpStatusCallback,
                                  WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES, 0)
           == WINHTTP_INVALID_STATUS_CALLBACK)
  {
    delete ctxHolder;
    return false;
  }
  callbackInstalled = true;

  auto waitFor = [&](DWORD expected, DWORD* outBytesRead = nullptr) -> bool {
    std::unique_lock<std::mutex> lock(state->mu);
    const bool ready =
      state->cv.wait_until(lock, deadline, [&]() { return state->event != 0 || state->failed || state->closed; });
    if (!ready || state->failed || state->closed || state->event != expected)
      return false;
    state->event = 0;
    if (outBytesRead)
      *outBytesRead = state->bytesRead;
    return true;
  };

  if (!tightenTimeouts(request.value)
      || !WinHttpSendRequest(
        request.value, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, contextValue)
      || !waitFor(WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE))
    return false;

  if (!tightenTimeouts(request.value) || !WinHttpReceiveResponse(request.value, nullptr)
      || !waitFor(WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE))
    return false;

  DWORD status = 0;
  DWORD statusSize = sizeof(status);
  if (!WinHttpQueryHeaders(request.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                           WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX)
      || status != 200)
    return false;

  constexpr size_t kMaximumBytes = 1024 * 1024;
  bool hasContentLength = false;
  size_t contentLength = 0;
  if (!ParseContentLength(request.value, kMaximumBytes, hasContentLength, contentLength))
    return false;

  std::string body;
  if (hasContentLength)
    body.reserve(contentLength);
  for (;;)
  {
    DWORD read = 0;
    if (!tightenTimeouts(request.value)
        || !WinHttpReadData(request.value, state->chunkBuf, static_cast<DWORD>(sizeof(state->chunkBuf)), nullptr)
        || !waitFor(WINHTTP_CALLBACK_STATUS_READ_COMPLETE, &read))
      return false;

    if (read == 0)
    {
      if (std::chrono::steady_clock::now() >= deadline)
        return false;
      if (hasContentLength && body.size() != contentLength)
        return false;
      out = std::move(body);
      return true;
    }
    if (read > kMaximumBytes - body.size())
      return false;
    body.append(state->chunkBuf, read);
    if (std::chrono::steady_clock::now() >= deadline)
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
