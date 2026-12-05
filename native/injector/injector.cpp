// ModDeck injector: loads a mod DLL into a running 64-bit game with LoadLibraryW.
//
//   injector.exe status --process "IN HEAT.exe" --dll "C:\...\InHeatMod.dll"
//   injector.exe inject --process "IN HEAT.exe" --dll "C:\...\InHeatMod.dll"
//                       [--timeout 180000] [--wait-module GameAssembly.dll] [--delay 5000]
//   injector.exe windows --process steamwebhelper.exe
//
// `windows` lists the titles of the visible top-level windows of every process with that name. ModDeck
// uses it to see whether a Steam launch window (e.g. "choose a launch option") is still open.
//
// Every line on stdout is one JSON event, read by the ModDeck app (src/main/injector.ts).

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#pragma comment(lib, "user32.lib")

namespace {

std::string Utf8(const std::wstring& w) {
  if (w.empty()) return {};
  const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
  std::string s(static_cast<size_t>(n), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
  return s;
}

std::string Json(const std::string& s) {
  std::string out = "\"";
  for (const unsigned char c : s) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof(buf), "\\u%04x", c);
          out += buf;
        } else {
          out += static_cast<char>(c);
        }
    }
  }
  return out + "\"";
}

void Emit(const char* event, const std::string& fields = {}) {
  std::printf("{\"event\":\"%s\"%s%s}\n", event, fields.empty() ? "" : ",", fields.c_str());
  std::fflush(stdout);
}

int Fail(const char* code, const std::wstring& message, DWORD win32 = 0) {
  Emit("error", std::string("\"code\":") + Json(code) + ",\"message\":" + Json(Utf8(message)) + ",\"win32\":" + std::to_string(win32));
  return 1;
}

bool IEquals(const wchar_t* a, const wchar_t* b) {
  return CompareStringOrdinal(a, -1, b, -1, TRUE) == CSTR_EQUAL;
}

std::wstring FileName(const std::wstring& path) {
  const size_t slash = path.find_last_of(L"\\/");
  return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

DWORD FindProcess(const std::wstring& exeName) {
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap == INVALID_HANDLE_VALUE) return 0;
  PROCESSENTRY32W pe{};
  pe.dwSize = sizeof(pe);
  DWORD pid = 0;
  if (Process32FirstW(snap, &pe)) {
    do {
      if (IEquals(pe.szExeFile, exeName.c_str())) {
        pid = pe.th32ProcessID;
        break;
      }
    } while (Process32NextW(snap, &pe));
  }
  CloseHandle(snap);
  return pid;
}

// Looks for a module by file name (or full path) in the target process.
bool FindModule(DWORD pid, const std::wstring& name, uintptr_t* base = nullptr) {
  HANDLE snap = INVALID_HANDLE_VALUE;
  for (int i = 0; i < 10; ++i) {
    snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snap != INVALID_HANDLE_VALUE || GetLastError() != ERROR_BAD_LENGTH) break;
    Sleep(50);
  }
  if (snap == INVALID_HANDLE_VALUE) return false;
  MODULEENTRY32W me{};
  me.dwSize = sizeof(me);
  bool found = false;
  if (Module32FirstW(snap, &me)) {
    do {
      if (IEquals(me.szModule, name.c_str()) || IEquals(me.szExePath, name.c_str())) {
        found = true;
        if (base) *base = reinterpret_cast<uintptr_t>(me.modBaseAddr);
        break;
      }
    } while (Module32NextW(snap, &me));
  }
  CloseHandle(snap);
  return found;
}

bool IsAlive(HANDLE process) {
  return WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
}

struct Args {
  std::wstring command;
  std::wstring process;
  std::wstring dll;
  std::wstring waitModule;
  DWORD timeoutMs = 180000;
  DWORD delayMs = 0;
};

bool ParseArgs(int argc, wchar_t** argv, Args& a) {
  if (argc < 2) return false;
  a.command = argv[1];
  for (int i = 2; i + 1 < argc; i += 2) {
    const std::wstring key = argv[i];
    const std::wstring value = argv[i + 1];
    if (key == L"--process") a.process = value;
    else if (key == L"--dll") a.dll = value;
    else if (key == L"--wait-module") a.waitModule = value;
    else if (key == L"--timeout") a.timeoutMs = static_cast<DWORD>(_wtoi(value.c_str()));
    else if (key == L"--delay") a.delayMs = static_cast<DWORD>(_wtoi(value.c_str()));
    else return false;
  }
  return !a.process.empty();
}

int Status(const Args& a) {
  const DWORD pid = FindProcess(a.process);
  const bool loaded = pid != 0 && !a.dll.empty() && FindModule(pid, FileName(a.dll));
  Emit("status", std::string("\"running\":") + (pid ? "true" : "false") + ",\"pid\":" + std::to_string(pid) +
                     ",\"loaded\":" + (loaded ? "true" : "false"));
  return 0;
}

struct WindowList {
  std::vector<DWORD> pids;
  std::string titles;
};

BOOL CALLBACK CollectWindow(HWND hwnd, LPARAM param) {
  auto* list = reinterpret_cast<WindowList*>(param);
  if (!IsWindowVisible(hwnd)) return TRUE;
  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  if (std::find(list->pids.begin(), list->pids.end(), pid) == list->pids.end()) return TRUE;
  wchar_t title[512];
  const int n = GetWindowTextW(hwnd, title, 512);
  if (n <= 0) return TRUE;
  if (!list->titles.empty()) list->titles += ",";
  list->titles += Json(Utf8(std::wstring(title, static_cast<size_t>(n))));
  return TRUE;
}

int Windows(const Args& a) {
  WindowList list;
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap != INVALID_HANDLE_VALUE) {
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
      do {
        if (IEquals(pe.szExeFile, a.process.c_str())) list.pids.push_back(pe.th32ProcessID);
      } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
  }
  if (!list.pids.empty()) EnumWindows(CollectWindow, reinterpret_cast<LPARAM>(&list));
  Emit("windows", "\"titles\":[" + list.titles + "]");
  return 0;
}

int Inject(const Args& a) {
  wchar_t full[MAX_PATH * 2];
  if (a.dll.empty() || GetFullPathNameW(a.dll.c_str(), MAX_PATH * 2, full, nullptr) == 0) {
    return Fail("DLL_MISSING", L"No DLL path given.");
  }
  const std::wstring dllPath = full;
  const std::wstring dllName = FileName(dllPath);
  if (GetFileAttributesW(dllPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
    return Fail("DLL_MISSING", L"The mod DLL does not exist: " + dllPath);
  }

  const ULONGLONG deadline = GetTickCount64() + a.timeoutMs;
  Emit("waiting");
  DWORD pid = 0;
  while ((pid = FindProcess(a.process)) == 0) {
    if (GetTickCount64() > deadline) return Fail("TIMEOUT_PROCESS", L"Timed out waiting for " + a.process);
    Sleep(500);
  }
  Emit("found", "\"pid\":" + std::to_string(pid));

  const DWORD access = PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION | PROCESS_VM_WRITE |
                       PROCESS_VM_READ | SYNCHRONIZE;
  HANDLE process = OpenProcess(access, FALSE, pid);
  if (!process) return Fail("OPEN_PROCESS", L"OpenProcess failed.", GetLastError());

  USHORT processMachine = IMAGE_FILE_MACHINE_UNKNOWN;
  USHORT nativeMachine = IMAGE_FILE_MACHINE_UNKNOWN;
  if (IsWow64Process2(process, &processMachine, &nativeMachine) && processMachine != IMAGE_FILE_MACHINE_UNKNOWN) {
    CloseHandle(process);
    return Fail("ARCH_MISMATCH", L"The target is a 32-bit process.");
  }

  if (FindModule(pid, dllName)) {
    CloseHandle(process);
    Emit("already-loaded", "\"pid\":" + std::to_string(pid));
    return 0;
  }

  if (!a.waitModule.empty()) {
    Emit("waiting-module", "\"module\":" + Json(Utf8(a.waitModule)));
    while (!FindModule(pid, a.waitModule)) {
      if (!IsAlive(process)) {
        CloseHandle(process);
        return Fail("GAME_EXITED", L"The game exited.");
      }
      if (GetTickCount64() > deadline) {
        CloseHandle(process);
        return Fail("TIMEOUT_MODULE", L"Timed out waiting for " + a.waitModule);
      }
      Sleep(250);
    }
    Emit("module-ready");
  }

  for (DWORD waited = 0; waited < a.delayMs; waited += 100) {
    if (!IsAlive(process)) {
      CloseHandle(process);
      return Fail("GAME_EXITED", L"The game exited.");
    }
    Sleep(100);
  }

  Emit("injecting", "\"pid\":" + std::to_string(pid));
  const SIZE_T bytes = (dllPath.size() + 1) * sizeof(wchar_t);
  void* remote = VirtualAllocEx(process, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  if (!remote) {
    const DWORD err = GetLastError();
    CloseHandle(process);
    return Fail("REMOTE_ALLOC", L"VirtualAllocEx failed.", err);
  }
  if (!WriteProcessMemory(process, remote, dllPath.c_str(), bytes, nullptr)) {
    const DWORD err = GetLastError();
    VirtualFreeEx(process, remote, 0, MEM_RELEASE);
    CloseHandle(process);
    return Fail("REMOTE_WRITE", L"WriteProcessMemory failed.", err);
  }

  // kernel32 is mapped at the same address in every process of the session.
  auto* loadLibrary = reinterpret_cast<LPTHREAD_START_ROUTINE>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW"));
  HANDLE thread = CreateRemoteThread(process, nullptr, 0, loadLibrary, remote, 0, nullptr);
  if (!thread) {
    const DWORD err = GetLastError();
    VirtualFreeEx(process, remote, 0, MEM_RELEASE);
    CloseHandle(process);
    return Fail("REMOTE_THREAD", L"CreateRemoteThread failed.", err);
  }

  const DWORD wait = WaitForSingleObject(thread, 30000);
  CloseHandle(thread);
  if (wait == WAIT_OBJECT_0) VirtualFreeEx(process, remote, 0, MEM_RELEASE);  // only free once LoadLibrary returned

  uintptr_t base = 0;
  const bool loaded = FindModule(pid, dllName, &base);
  CloseHandle(process);
  if (!loaded) return Fail("LOADLIBRARY_FAILED", L"LoadLibraryW did not load the DLL.");

  char hex[32];
  std::snprintf(hex, sizeof(hex), "0x%llx", static_cast<unsigned long long>(base));
  Emit("injected", "\"pid\":" + std::to_string(pid) + ",\"base\":" + Json(hex));
  return 0;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  Args args;
  if (!ParseArgs(argc, argv, args)) {
    return Fail("BAD_ARGS", L"usage: injector.exe <status|inject|windows> --process <exe> [--dll <path>] [--timeout ms] [--wait-module name] [--delay ms]");
  }
  if (args.command == L"status") return Status(args);
  if (args.command == L"inject") return Inject(args);
  if (args.command == L"windows") return Windows(args);
  return Fail("BAD_ARGS", L"Unknown command.");
}
