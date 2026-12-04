// Entry point: starts the init thread that hooks the renderer, waits for the game's Mono runtime
// and then sets up the game features.
#include <MinHook.h>

#include <cstdio>

#include "common.h"
#include "game.h"
#include "mono.h"
#include "render.h"
#include "state.h"

namespace {

using namespace mod;

// The game's main window: a visible, unowned top-level window of this process.
HWND FindGameWindow() {
  struct Ctx {
    DWORD pid;
    HWND found;
  } ctx{GetCurrentProcessId(), nullptr};
  EnumWindows(
      [](HWND h, LPARAM lp) -> BOOL {
        auto* c = reinterpret_cast<Ctx*>(lp);
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (pid != c->pid || !IsWindowVisible(h) || GetWindow(h, GW_OWNER)) return TRUE;
        c->found = h;
        return FALSE;
      },
      reinterpret_cast<LPARAM>(&ctx));
  return ctx.found;
}

void SetupGame(void* ok) { *static_cast<bool*>(ok) = game::Setup(); }

// What the game renders with. The menu needs Direct3D 11 or 12; Unity games can also run on Vulkan
// (or OpenGL), where no DXGI frame is ever presented.
std::string RendererName(double sinceWindow) {
  switch (render::ActiveApi()) {
    case 11: return "d3d11";
    case 12: return "d3d12";
    default: break;
  }
  if (render::PresentSeen() || sinceWindow < 12.0) return "starting";
  if (GetModuleHandleW(L"vulkan-1.dll")) return "vulkan";
  if (GetModuleHandleW(L"opengl32.dll")) return "opengl";
  return "unknown";
}

// %LOCALAPPDATA%\ModDeck\status\<pid>.json, read by the ModDeck app to show what the mod is doing
// (for example, a warning when the game runs on Vulkan).
void WriteStatus(const std::string& renderer, bool features) {
  static std::string last;
  const std::string key = renderer + (features ? "+" : "-");
  if (key == last) return;
  last = key;
  std::wstring dir = DataDir();
  dir = dir.substr(0, dir.find_last_of(L'\\')) + L"\\status";
  CreateDirectoryW(dir.c_str(), nullptr);
  const std::wstring path = dir + L"\\" + std::to_wstring(GetCurrentProcessId()) + L".json";
  FILE* f = _wfopen(path.c_str(), L"w");
  if (!f) return;
  const bool menu = renderer == "d3d11" || renderer == "d3d12";
  fprintf(f, "{\"mod\":\"spdh\",\"version\":\"%s\",\"pid\":%lu,\"renderer\":\"%s\",\"menu\":%s,\"features\":%s}\n",
          SPDHMOD_VERSION, GetCurrentProcessId(), renderer.c_str(), menu ? "true" : "false", features ? "true" : "false");
  fclose(f);
  if (renderer == "vulkan" || renderer == "opengl")
    LOG("renderer: the game is running on %s, so the menu can't be shown. Start it with DirectX 11 (launch option "
        "-force-d3d11) or DirectX 12 (-force-d3d12).",
        renderer == "vulkan" ? "Vulkan" : "OpenGL");
  else
    LOG("status: renderer %s, features %s", renderer.c_str(), features ? "ready" : "not ready");
}

DWORD WINAPI InitThread(LPVOID) {
  LogInit();
  LOG("SpdhMod %s loaded (process %lu)", SPDHMOD_VERSION, GetCurrentProcessId());
  LoadSettings();
  const MH_STATUS mh = MH_Initialize();
  if (mh != MH_OK && mh != MH_ERROR_ALREADY_INITIALIZED) {
    LOG("MinHook failed to start: %s", MH_StatusToString(mh));
    return 0;
  }

  // Hook the renderer once the game window is up (the graphics device exists by then).
  const double start = Now();
  while (!FindGameWindow() && Now() - start < 60.0) Sleep(250);
  Sleep(500);
  const double windowAt = Now();
  if (!render::Install()) LOG("renderer: no hooks installed, the menu won't show");
  bool featuresReady = false;
  WriteStatus(RendererName(0.0), featuresReady);

  // Wait for the Mono runtime to load the game's scripts.
  bool found = false;
  double lastInstall = Now();
  for (;;) {
    if (mono::Init()) {
      if (!found) {
        found = true;
        EditSnapshot([](Snapshot& s) { s.gameFound = true; });
        LOG("mono-2.0-bdwgc.dll found");
      }
      if (mono::RuntimeReady()) break;
    }
    if (Now() - start > 300.0) {
      LOG(found ? "gave up waiting for the game's scripts to load"
                : "mono-2.0-bdwgc.dll never loaded; is this Sex-Pop Demon Hunters?");
      return 0;
    }
    if (Now() - lastInstall > 1.0) {
      render::Install();  // Direct3D 12 may load after the window appears
      lastInstall = Now();
      WriteStatus(RendererName(Now() - windowAt), featuresReady);
    }
    Sleep(250);
  }

  LOG("game scripts loaded, setting up features");
  MonoThread* thread = mono::Attach();
  bool ok = false;
  if (!SafeCall(&SetupGame, &ok)) LOG("feature setup faulted; game features are disabled");
  mono::Detach(thread);
  EditSnapshot([](Snapshot& s) { s.runtimeReady = true; });
  LOG(ok ? "features ready" : "features unavailable (see above)");
  featuresReady = ok;
  WriteStatus(RendererName(Now() - windowAt), featuresReady);

  // Keep checking for a late Direct3D 12 device for a while, until the menu's renderer is known.
  for (int i = 0; i < 120; ++i) {
    Sleep(1000);
    render::Install();
    WriteStatus(RendererName(Now() - windowAt), featuresReady);
    if (render::ActiveApi() != 0 && i >= 30) break;
  }
  return 0;
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) {
    DisableThreadLibraryCalls(module);
    if (HANDLE h = CreateThread(nullptr, 0, &InitThread, nullptr, 0, nullptr)) CloseHandle(h);
  }
  return TRUE;
}
