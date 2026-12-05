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
// or OpenGL, where no DXGI frame is ever presented. unityDevice is game::GraphicsDevice(): Unity's own
// answer once the game's main loop runs. Until then the answer is "starting", however long a first
// start takes. Only when Unity can't be asked do the loaded modules decide, and then only the Vulkan
// runtime counts: UnityPlayer.dll always loads opengl32.dll, whatever the game renders with.
std::string RendererName(double sinceWindow, int unityDevice) {
  switch (render::ActiveApi()) {
    case 11: return "d3d11";
    case 12: return "d3d12";
    default: break;
  }
  switch (unityDevice) {
    case -1: return "starting";
    case -2: break;
    case 2: return "d3d11";
    case 18: return "d3d12";
    case 21: return "vulkan";
    case 0: case 8: case 11: case 17: return "opengl";  // OpenGL 2, ES 2, ES 3, Core
    default: return "unknown";
  }
  if (render::PresentSeen() || sinceWindow < 12.0) return "starting";
  if (GetModuleHandleW(L"vulkan-1.dll")) return "vulkan";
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
  fprintf(f, "{\"mod\":\"squirt-game\",\"version\":\"%s\",\"pid\":%lu,\"renderer\":\"%s\",\"menu\":%s,\"features\":%s}\n",
          SQUIRTMOD_VERSION, GetCurrentProcessId(), renderer.c_str(), menu ? "true" : "false", features ? "true" : "false");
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
  LOG("SquirtGameMod %s loaded (process %lu)", SQUIRTMOD_VERSION, GetCurrentProcessId());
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
  WriteStatus(RendererName(0.0, -1), featuresReady);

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
                : "mono-2.0-bdwgc.dll never loaded; is this SQUIRT GAME?");
      WriteStatus(RendererName(Now() - windowAt, -2), featuresReady);
      return 0;
    }
    if (Now() - lastInstall > 1.0) {
      render::Install();  // Direct3D 12 may load after the window appears
      lastInstall = Now();
      WriteStatus(RendererName(Now() - windowAt, -1), featuresReady);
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
  // Unity's answer comes from the feature hooks, so without them only the loaded modules can tell.
  auto unityDevice = [&] { return featuresReady ? game::GraphicsDevice() : -2; };
  WriteStatus(RendererName(Now() - windowAt, unityDevice()), featuresReady);

  // Keep the status current until the renderer is known (a first start can take minutes before its
  // first frame), and keep checking for a late Direct3D 12 device for 30 s after that.
  for (int i = 0; i < 1800; ++i) {
    Sleep(1000);
    render::Install();
    const std::string renderer = RendererName(Now() - windowAt, unityDevice());
    WriteStatus(renderer, featuresReady);
    if ((render::ActiveApi() != 0 && i >= 30) || renderer == "vulkan" || renderer == "opengl") break;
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
