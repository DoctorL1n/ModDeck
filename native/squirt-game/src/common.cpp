#include "common.h"

#include <shlobj.h>
#include <share.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <deque>

namespace mod {

static std::mutex g_logMutex;
static FILE* g_log = nullptr;
static std::deque<std::string> g_recent;

const std::wstring& DataDir() {
  static const std::wstring dir = [] {
    std::wstring d;
    wchar_t* base = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base))) d = base;
    if (base) CoTaskMemFree(base);
    if (d.empty()) d = L".";
    d += L"\\ModDeck";
    CreateDirectoryW(d.c_str(), nullptr);
    d += L"\\SquirtGameMod";
    CreateDirectoryW(d.c_str(), nullptr);
    return d;
  }();
  return dir;
}

void LogInit() {
  std::lock_guard<std::mutex> lock(g_logMutex);
  if (g_log) return;
  const std::wstring path = DataDir() + L"\\SquirtGameMod.log";
  g_log = _wfsopen(path.c_str(), L"w", _SH_DENYWR);
}

void Log(const char* fmt, ...) {
  char msg[1024];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(msg, sizeof(msg), fmt, ap);
  va_end(ap);

  SYSTEMTIME st;
  GetLocalTime(&st);
  char line[1100];
  snprintf(line, sizeof(line), "[%02d:%02d:%02d.%03d] %s", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, msg);

  std::lock_guard<std::mutex> lock(g_logMutex);
  g_recent.emplace_back(line);
  while (g_recent.size() > 60) g_recent.pop_front();
  if (g_log) {
    fputs(line, g_log);
    fputc('\n', g_log);
    fflush(g_log);
  }
}

std::vector<std::string> RecentLog(size_t max) {
  std::lock_guard<std::mutex> lock(g_logMutex);
  const size_t n = g_recent.size() < max ? g_recent.size() : max;
  return std::vector<std::string>(g_recent.end() - static_cast<std::ptrdiff_t>(n), g_recent.end());
}

double Now() {
  static const double inv = [] {
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    return 1.0 / static_cast<double>(f.QuadPart);
  }();
  LARGE_INTEGER c;
  QueryPerformanceCounter(&c);
  return static_cast<double>(c.QuadPart) * inv;
}

std::string Narrow(const std::wstring& w) {
  if (w.empty()) return {};
  const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
  std::string s(static_cast<size_t>(n), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
  return s;
}

std::wstring Widen(const std::string& s) {
  if (s.empty()) return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
  std::wstring w(static_cast<size_t>(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
  return w;
}

namespace {
thread_local DWORD g_faultCode = 0;
thread_local void* g_faultAddress = nullptr;

int RecordFault(EXCEPTION_POINTERS* e) {
  g_faultCode = e->ExceptionRecord->ExceptionCode;
  g_faultAddress = e->ExceptionRecord->ExceptionAddress;
  return EXCEPTION_EXECUTE_HANDLER;
}
}  // namespace

bool SafeCall(void (*fn)(void*), void* ctx) {
  __try {
    fn(ctx);
    return true;
  } __except (RecordFault(GetExceptionInformation())) {
    return false;
  }
}

std::string LastFault() {
  char text[MAX_PATH + 64];
  HMODULE mod = nullptr;
  char path[MAX_PATH] = {};
  if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                         static_cast<const char*>(g_faultAddress), &mod) &&
      GetModuleFileNameA(mod, path, MAX_PATH)) {
    const char* name = strrchr(path, '\\');
    snprintf(text, sizeof(text), "exception 0x%08lX at %s+0x%llX", g_faultCode, name ? name + 1 : path,
             static_cast<unsigned long long>(static_cast<const char*>(g_faultAddress) - reinterpret_cast<const char*>(mod)));
  } else {
    snprintf(text, sizeof(text), "exception 0x%08lX at %p", g_faultCode, g_faultAddress);
  }
  return text;
}

}  // namespace mod
