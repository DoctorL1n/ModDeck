// Game features. Everything here runs on Unity's main thread (from the hooks installed in Setup),
// so calling into the game is safe. Each feature checks its own classes and is skipped if any are missing.
#include "game.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <unordered_map>

#include "jithook.h"
#include "minigames.h"
#include "mono.h"
#include "state.h"

namespace fs = std::filesystem;
namespace mg = mod::minigames;
using namespace mono;

namespace mod::game {
namespace {

// A sanity limit for the hearts editor. The game has none; its heart icons show the first few.
constexpr int kMaxHearts = 99;
// How long Auto-win lets a minigame run before it takes over.
constexpr double kAutoWinDelay = 1.5;

// ---------------------------------------------------------------------------------------------
// Resolved game API
// ---------------------------------------------------------------------------------------------
struct GameApi {
  // Unity
  MonoMethod *getFps = nullptr, *setFps = nullptr, *getVsync = nullptr, *setVsync = nullptr;
  MonoMethod *getLock = nullptr, *setLock = nullptr, *getVisible = nullptr, *setVisible = nullptr;
  MonoMethod *company = nullptr, *product = nullptr, *dataPath = nullptr;
  MonoMethod *frameCount = nullptr, *deltaTime = nullptr;
  MonoMethod* gfxDevice = nullptr;  // SystemInfo.get_graphicsDeviceType
  // The UI's input module, turned off while the menu is open
  MonoMethod* esCurrent = nullptr;     // EventSystem.get_current
  MonoMethod* getComponent = nullptr;  // Component.GetComponent(Type)
  MonoClass* inputModule = nullptr;    // BaseInputModule
  MonoMethod *getEnabled = nullptr, *setEnabled = nullptr;  // Behaviour.enabled

  // Naninovel engine
  MonoMethod* initialized = nullptr;  // Engine.get_Initialized
  MonoMethod* getService = nullptr;   // Engine.GetService(Type)
  MonoMethod* getConfig = nullptr;    // Engine.GetConfiguration(Type)
  MonoClass* uiManager = nullptr;     // IUIManager
  MonoMethod* getUI = nullptr;        // UIManager.GetUI(Type)
  MonoClass *titleUI = nullptr, *loadingUI = nullptr;  // ITitleUI, ILoadingUI

  // Minigames
  MonoClass* miniGames = nullptr;  // MiniGamesManager
  int activeMiniGame = -1;         // MiniGamesManager._activeMiniGame
  int miniState = -1;              // MiniGamesManager._state (MiniGamesState): the last result
  int stateScript = -1, stateName = -1, stateResult = -1;  // currentScriptName, currentMiniGameName, miniGameResult
  MonoClass* pauseMenu = nullptr;  // MiniGamePauseMenuService (pauses minigames under the game's pause menu)
  MonoMethod *pause = nullptr, *resume = nullptr;  // its Pause() and Resume()
  int pauseUI = -1;                // its IPauseUI pauseUI

  // Gallery replays (the game throws their story state away when they end)
  MonoClass* gallery = nullptr;         // NarrativeGalleryManager
  MonoMethod* galleryReplay = nullptr;  // IsNarrativeGalleryActive()

  // Hearts and score
  MonoClass* girls = nullptr;                         // GirlParametersService
  MonoMethod *girlGet = nullptr, *girlAdd = nullptr;  // GetGirlScore(string), AddGirlScore(string, int)
  int girlState = -1, stateItems = -1, itemGirl = -1;  // state.Items[i].GirlId
  MonoClass* achievements = nullptr;                  // AchievementService
  MonoClassField* routeGirls = nullptr;               // static string[] RelationshipGirls
  MonoClass* score = nullptr;                         // PlayerScoreService
  MonoMethod *scoreGet = nullptr, *scoreAdd = nullptr;  // GetScore(), AddScore(int)

  // Gallery
  MonoClass* galleryConfig = nullptr;  // NarrativeGalleryConfiguration
  int openGallery = -1;                // its openGallery switch
};
GameApi A;

// ---------------------------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------------------------
bool On(Feature f) { return g_settings.on[f].load(std::memory_order_relaxed); }
bool MenuOpen() { return g_menuOpen.load(std::memory_order_relaxed); }
void Count(Feature f, int n = 1) {
  EditSnapshot([f, n](Snapshot& s) { s.count[f] += n; });
}
void SetAvail(Feature f, Avail a) {
  EditSnapshot([&](Snapshot& s) {
    if (s.avail[f] != Avail::Missing) s.avail[f] = a;
  });
}

int CallInt(MonoMethod* m, void* o, void** args = nullptr) { return m ? InvokeValue<int>(m, o, args) : 0; }
bool CallBool(MonoMethod* m, void* o, void** args = nullptr) { return m && InvokeValue<bool>(m, o, args); }
MonoObject* CallObj(MonoMethod* m, void* o, void** args = nullptr) { return m ? Invoke(m, o, args) : nullptr; }
template <class T>
void InvokeWith(MonoMethod* m, void* o, T value) {
  void* args[] = {&value};
  if (m) Invoke(m, o, args);
}
std::string Str(MonoObject* o) { return ToUtf8(reinterpret_cast<MonoString*>(o)); }

int Off(MonoClass* k, const char* field) { return k ? FieldOffset(FindField(k, field)) : -1; }

// Per-class method cache, for methods looked up on whatever class an object turns out to be.
MonoMethod* MethodOf(MonoObject* o, const char* name, int argc) {
  static std::unordered_map<std::string, MonoMethod*> cache;
  if (!o) return nullptr;
  MonoClass* k = ClassOf(o);
  char key[256];
  snprintf(key, sizeof(key), "%p/%s/%d", static_cast<void*>(k), name, argc);
  auto it = cache.find(key);
  if (it != cache.end()) return it->second;
  MonoMethod* m = FindMethod(k, name, argc);
  cache[key] = m;
  return m;
}

// 12500 -> "12,500"
std::string Grouped(long long v) {
  std::string d = std::to_string(v < 0 ? -v : v);
  for (int i = static_cast<int>(d.size()) - 3; i > 0; i -= 3) d.insert(static_cast<size_t>(i), ",");
  return v < 0 ? "-" + d : d;
}

// ---------------------------------------------------------------------------------------------
// Naninovel engine. Its services, configurations and UIs exist once the engine is initialized
// (before that, Engine.GetService throws).
// ---------------------------------------------------------------------------------------------
bool EngineReady() { return CallBool(A.initialized, nullptr); }

MonoObject* ByType(MonoMethod* m, MonoObject* self, MonoClass* k) {
  if (!m || !k) return nullptr;
  void* args[] = {TypeOf(k)};
  return args[0] ? CallObj(m, self, args) : nullptr;
}
MonoObject* Service(MonoClass* k) { return k && EngineReady() ? ByType(A.getService, nullptr, k) : nullptr; }
MonoObject* Config(MonoClass* k) { return k && EngineReady() ? ByType(A.getConfig, nullptr, k) : nullptr; }
MonoObject* UI(MonoClass* k) {
  MonoObject* manager = k ? Service(A.uiManager) : nullptr;
  return manager ? ByType(A.getUI, manager, k) : nullptr;
}
bool Visible(MonoObject* ui) { return ui && CallBool(MethodOf(ui, "get_Visible", 0), ui); }

// The minigame on screen, or null. It stays set while the result window shows.
MonoObject* ActiveMiniGame() {
  if (A.activeMiniGame < 0) return nullptr;
  MonoObject* manager = Service(A.miniGames);
  return manager ? Field<MonoObject*>(manager, A.activeMiniGame) : nullptr;
}

// A story is on screen: the engine is up and neither the title screen nor a loading screen shows.
bool InGame() {
  MonoObject* title = UI(A.titleUI);
  return title && !Visible(title) && !Visible(UI(A.loadingUI));
}
// A gallery replay is running.
bool Replay() {
  MonoObject* gallery = A.galleryReplay ? Service(A.gallery) : nullptr;
  return gallery && CallBool(A.galleryReplay, gallery);
}

// ---------------------------------------------------------------------------------------------
// Resolution
// ---------------------------------------------------------------------------------------------
void Need(bool ok, std::initializer_list<Feature> features, const char* what) {
  if (ok) return;
  LOG("missing: %s", what);
  EditSnapshot([&](Snapshot& s) {
    for (Feature f : features) s.avail[f] = Avail::Missing;
  });
}

void Resolve() {
  MonoClass* app = FindClass("UnityEngine", "Application");
  A.getFps = FindMethod(app, "get_targetFrameRate", 0);
  A.setFps = FindMethod(app, "set_targetFrameRate", 1);
  A.company = FindMethod(app, "get_companyName", 0);
  A.product = FindMethod(app, "get_productName", 0);
  A.dataPath = FindMethod(app, "get_persistentDataPath", 0);
  MonoClass* quality = FindClass("UnityEngine", "QualitySettings");
  A.getVsync = FindMethod(quality, "get_vSyncCount", 0);
  A.setVsync = FindMethod(quality, "set_vSyncCount", 1);
  MonoClass* cursor = FindClass("UnityEngine", "Cursor");
  A.getLock = FindMethod(cursor, "get_lockState", 0);
  A.setLock = FindMethod(cursor, "set_lockState", 1);
  A.getVisible = FindMethod(cursor, "get_visible", 0);
  A.setVisible = FindMethod(cursor, "set_visible", 1);
  MonoClass* time = FindClass("UnityEngine", "Time");
  A.frameCount = FindMethod(time, "get_frameCount", 0);
  A.deltaTime = FindMethod(time, "get_deltaTime", 0);
  A.gfxDevice = FindMethod(FindClass("UnityEngine", "SystemInfo"), "get_graphicsDeviceType", 0);
  A.esCurrent = FindMethod(FindClass("UnityEngine.EventSystems", "EventSystem"), "get_current", 0);
  A.getComponent = FindMethodArg0(FindClass("UnityEngine", "Component"), "GetComponent", 1, "System.Type");
  A.inputModule = FindClass("UnityEngine.EventSystems", "BaseInputModule");
  MonoClass* behaviour = FindClass("UnityEngine", "Behaviour");
  A.getEnabled = FindMethod(behaviour, "get_enabled", 0);
  A.setEnabled = FindMethod(behaviour, "set_enabled", 1);
  LOG("unity: input guard=%d", A.esCurrent && A.getComponent && A.inputModule && A.getEnabled && A.setEnabled);
  LOG("unity: fps=%d cursor=%d save path=%d frame=%d graphics=%d", A.setFps && A.setVsync, A.setLock && A.setVisible,
      !!A.dataPath, A.frameCount && A.deltaTime, !!A.gfxDevice);
  Need(A.getFps && A.setFps && A.getVsync && A.setVsync, {F_FpsUnlock}, "Application.targetFrameRate");

  // Naninovel engine
  MonoClass* engine = FindClass("Naninovel", "Engine");
  A.initialized = FindMethod(engine, "get_Initialized", 0);
  A.getService = FindMethodArg0(engine, "GetService", 1, "System.Type");
  A.getConfig = FindMethodArg0(engine, "GetConfiguration", 1, "System.Type");
  A.uiManager = FindClass("Naninovel", "IUIManager");
  A.getUI = FindMethodArg0(FindClass("Naninovel", "UIManager"), "GetUI", 1, "System.Type");
  A.titleUI = FindClass("Naninovel.UI", "ITitleUI");
  A.loadingUI = FindClass("Naninovel.UI", "ILoadingUI");
  const bool engineOk = A.initialized && A.getService;
  const bool screensOk = engineOk && A.uiManager && A.getUI && A.titleUI && A.loadingUI;
  LOG("naninovel: engine=%d services=%d config=%d ui=%d title=%d loading=%d", !!A.initialized, !!A.getService,
      !!A.getConfig, !!A.getUI, !!A.titleUI, !!A.loadingUI);

  // Minigames
  A.miniGames = FindClass("Naninovel.U.MiniGames", "MiniGamesManager");
  A.activeMiniGame = Off(A.miniGames, "_activeMiniGame");
  A.miniState = Off(A.miniGames, "_state");
  MonoClass* miniState = FindClass("Naninovel.U.MiniGames", "MiniGamesState");
  A.stateScript = Off(miniState, "currentScriptName");
  A.stateName = Off(miniState, "currentMiniGameName");
  A.stateResult = Off(miniState, "miniGameResult");
  const int known = mg::Resolve();
  Need(engineOk && A.activeMiniGame >= 0 && known > 0, {F_WinMinigame, F_AutoWin, F_AutoPlay, F_NoFail},
       "MiniGamesManager._activeMiniGame and the minigames");
  Need(A.frameCount && A.deltaTime, {F_AutoPlay}, "Time.frameCount");
  A.pauseMenu = FindClass("_Game.MiniGames.Common", "MiniGamePauseMenuService");
  A.pause = FindMethod(A.pauseMenu, "Pause", 0);
  A.resume = FindMethod(A.pauseMenu, "Resume", 0);
  A.pauseUI = Off(A.pauseMenu, "pauseUI");
  LOG("minigames: manager=%d results=%d, %d of 6 known, menu pause=%d", A.activeMiniGame >= 0,
      A.miniState >= 0 && A.stateScript >= 0 && A.stateName >= 0 && A.stateResult >= 0, known,
      A.pause && A.resume && A.pauseUI >= 0);
  if (!A.pause || !A.resume || A.pauseUI < 0) LOG("menu pause: missing; minigames keep running while the menu is open");

  // Gallery replays
  A.gallery = FindClass("Naninovel.U.NarrativeGallery", "NarrativeGalleryManager");
  A.galleryReplay = FindMethod(A.gallery, "IsNarrativeGalleryActive", 0);

  // Hearts and score
  const char* gp = "Naninovel.U.GirlParameters";
  A.girls = FindClass(gp, "GirlParametersService");
  A.girlGet = FindMethodArg0(A.girls, "GetGirlScore", 1, "System.String");
  A.girlAdd = FindMethodArg0(A.girls, "AddGirlScore", 2, "System.String");
  A.girlState = Off(A.girls, "state");
  A.stateItems = Off(FindClass(gp, "GirlParametersState"), "Items");
  A.itemGirl = Off(FindClass(gp, "GirlScoreItem"), "GirlId");
  A.achievements = FindClass("Naninovel.U.Achievement", "AchievementService");
  A.routeGirls = FindField(A.achievements, "RelationshipGirls");
  A.score = FindClass("Naninovel.U.PlayerScore", "PlayerScoreService");
  A.scoreGet = FindMethod(A.score, "GetScore", 0);
  A.scoreAdd = FindMethod(A.score, "AddScore", 1);
  LOG("player: screens=%d replays=%d hearts=%d/%d list=%d girls=%d score=%d/%d", screensOk, !!A.galleryReplay,
      !!A.girlGet, !!A.girlAdd, A.girlState >= 0 && A.stateItems >= 0 && A.itemGirl >= 0, !!A.routeGirls,
      !!A.scoreGet, !!A.scoreAdd);
  Need(screensOk && A.girlGet && A.girlAdd && A.scoreGet && A.scoreAdd && A.dataPath, {F_Player}, "hearts and score");

  // Gallery
  A.galleryConfig = FindClass("Naninovel.U.NarrativeGallery", "NarrativeGalleryConfiguration");
  A.openGallery = Off(A.galleryConfig, "openGallery");
  Need(engineOk && A.getConfig && A.openGallery >= 0, {F_Gallery}, "NarrativeGalleryConfiguration.openGallery");
}

// ---------------------------------------------------------------------------------------------
// Save backup
// ---------------------------------------------------------------------------------------------
// Before the first hearts or score change of a session, the game's save folder (persistentDataPath)
// is copied to %LOCALAPPDATA%\ModDeck\SquirtGameMod\backups\save-<time>\files, and the game's
// PlayerPrefs (registry, HKCU\Software\<company>\<product>) are exported next to it as prefs.reg.
// To restore, copy the files back while the game is closed (and double-click prefs.reg).
bool g_backedUp = false;

void AppendEscaped(std::wstring& out, const std::wstring& s) {
  for (wchar_t c : s) {
    if (c == L'\\' || c == L'"') out += L'\\';
    out += c;
  }
}

// Writes the PlayerPrefs key as a .reg file. Returns the number of values written.
int ExportPrefs(const fs::path& file) {
  const std::string company = Str(CallObj(A.company, nullptr)), product = Str(CallObj(A.product, nullptr));
  if (company.empty() || product.empty()) return 0;
  const std::wstring sub = L"Software\\" + Widen(company) + L"\\" + Widen(product);
  HKEY key = nullptr;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, sub.c_str(), 0, KEY_READ, &key) != ERROR_SUCCESS) return 0;
  DWORD count = 0, maxName = 0, maxData = 0;
  RegQueryInfoKeyW(key, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &count, &maxName, &maxData, nullptr,
                   nullptr);
  std::vector<wchar_t> name(maxName + 2);
  std::vector<BYTE> data(maxData + 2);
  std::wstring text = L"Windows Registry Editor Version 5.00\r\n\r\n[HKEY_CURRENT_USER\\" + sub + L"]\r\n";
  int values = 0;
  wchar_t buf[32];
  for (DWORD i = 0; i < count; ++i) {
    DWORD nameLen = static_cast<DWORD>(name.size()), dataLen = static_cast<DWORD>(data.size()), type = 0;
    if (RegEnumValueW(key, i, name.data(), &nameLen, nullptr, &type, data.data(), &dataLen) != ERROR_SUCCESS) continue;
    text += L"\"";
    AppendEscaped(text, std::wstring(name.data(), nameLen));
    text += L"\"=";
    if (type == REG_DWORD && dataLen == 4) {
      swprintf(buf, 32, L"dword:%08lx", *reinterpret_cast<DWORD*>(data.data()));
      text += buf;
    } else {
      if (type == REG_BINARY) {
        text += L"hex:";
      } else {
        swprintf(buf, 32, L"hex(%lx):", type);
        text += buf;
      }
      for (DWORD b = 0; b < dataLen; ++b) {
        swprintf(buf, 32, L"%02x", data[b]);
        text += buf;
        if (b + 1 < dataLen) {
          text += L",";
          if ((b + 1) % 25 == 0) text += L"\\\r\n  ";
        }
      }
    }
    text += L"\r\n";
    ++values;
  }
  RegCloseKey(key);
  if (values == 0) return 0;
  FILE* f = _wfopen(file.c_str(), L"wb");
  if (!f) return 0;
  const wchar_t bom = 0xFEFF;
  fwrite(&bom, sizeof(bom), 1, f);
  const size_t written = fwrite(text.data(), sizeof(wchar_t), text.size(), f);
  fclose(f);
  return written == text.size() ? values : 0;
}

// Copies the save folder. Returns the number of files copied, or -1 if a save file couldn't be copied.
int CopySaveFiles(const fs::path& dst, uintmax_t& total) {
  const std::string root = Str(CallObj(A.dataPath, nullptr));
  if (root.empty()) return 0;
  const fs::path src(Widen(root));
  std::error_code ec;
  int files = 0;
  bool failed = false;
  for (fs::recursive_directory_iterator it(src, fs::directory_options::skip_permission_denied, ec), end;
       !ec && it != end; it.increment(ec)) {
    if (it->is_directory()) {
      if (it.depth() >= 3) it.disable_recursion_pending();
      continue;
    }
    if (!it->is_regular_file()) continue;
    const std::wstring fname = it->path().filename().wstring();
    if (_wcsnicmp(fname.c_str(), L"Player", 6) == 0 && it->path().extension() == L".log") continue;  // Unity's logs
    std::error_code e;
    const uintmax_t size = fs::file_size(it->path(), e);
    if (e || size > 64ull * 1024 * 1024 || total + size > 256ull * 1024 * 1024) continue;
    const fs::path to = dst / fs::relative(it->path(), src, e);
    fs::create_directories(to.parent_path(), e);
    fs::copy_file(it->path(), to, fs::copy_options::overwrite_existing, e);
    if (e) {
      LOG("backup: couldn't copy %s", it->path().u8string().c_str());
      failed = true;
      continue;
    }
    total += size;
    ++files;
  }
  return failed ? -1 : files;
}

bool BackupSave() {
  if (g_backedUp) return true;
  SYSTEMTIME st;
  GetLocalTime(&st);
  wchar_t stamp[64];
  swprintf(stamp, 64, L"save-%04d%02d%02d-%02d%02d%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute,
           st.wSecond);
  const fs::path dir = fs::path(DataDir()) / L"backups" / stamp;
  std::error_code ec;
  fs::create_directories(dir / L"files", ec);
  if (ec) {
    LOG("backup: can't create %s", dir.u8string().c_str());
    return false;
  }
  uintmax_t total = 0;
  const int files = CopySaveFiles(dir / L"files", total);
  const int values = ExportPrefs(dir / L"prefs.reg");
  LOG("backup: %d files (%llu KB) and %d settings -> %s", files, static_cast<unsigned long long>(total / 1024), values,
      dir.u8string().c_str());
  if (files < 0) {
    LOG("backup: a save file couldn't be copied");
    return false;
  }
  if (files == 0 && values == 0) {
    // The game hasn't written anything yet (a first run), so there's nothing to lose. The next change
    // tries again, so the first saves the player makes still get backed up.
    fs::remove_all(dir, ec);
    LOG("backup: no save files or settings yet, nothing to back up");
    return true;
  }
  g_backedUp = true;
  return true;
}

// ---------------------------------------------------------------------------------------------
// Runtime state
// ---------------------------------------------------------------------------------------------
struct Runtime {
  double lastFast = 0, lastInfo = 0, lastPlayer = 0, lastFps = 0;
  bool fpsApplied = false;
  int savedFps = -1, savedVsync = 1;
  bool cursorSaved = false;
  int savedLock = 0;
  bool savedVisible = true;
  bool menuWasOpen = false;
  // The minigame run on screen, from its start until its result is in. The game reuses each minigame
  // for every run of it, so a run is the minigame object plus this span.
  MonoObject* run = nullptr;
  const char* runName = "";
  bool runLive = false;    // started, and its result isn't in yet
  double runSince = 0;
  bool autoTaken = false;  // Auto-win took it
  bool runPlayed = false;  // Autoplay gave it inputs
  int runFinishSerial = 0;  // g_finishSerial when it started
  // The run whose result the game reported. Until it leaves the screen or shows that it's over, it
  // isn't taken for a new run.
  MonoObject* reported = nullptr;
  // The run Win or Auto-win is finishing (until its result is in), and which of the two it was.
  MonoObject* winning = nullptr;
  bool winAuto = false;
  bool menuPaused = false;  // the mod paused the minigame for its menu
  bool playing = false;     // Autoplay is driving a run
  int lastFrame = -1;       // per-frame work runs once per frame
  // Gallery switch as the game had it before the mod changed it.
  bool galleryApplied = false, galleryWas = false;
  int faults = 0;
  double pausedUntil = 0;
};
Runtime R;

// ---------------------------------------------------------------------------------------------
// Hearts and score
// ---------------------------------------------------------------------------------------------
// Why hearts and score can't be changed right now, or null if they can.
const char* NotEditable() {
  if (!InGame()) return "Start or load a game first, then change hearts and score.";
  if (Replay()) return "Hearts and score can't be changed in a gallery replay. The game doesn't keep them.";
  return nullptr;
}

// The girls with hearts: the five with a route (the game's own list), then anyone else the story has
// given hearts to.
std::vector<std::string> GirlIds(MonoObject* service) {
  std::vector<std::string> ids;
  MonoObject* list = nullptr;
  if (A.routeGirls) StaticGet(A.achievements, A.routeGirls, &list);
  MonoArray* route = reinterpret_cast<MonoArray*>(list);
  const uintptr_t n = ArrayLength(route);
  for (uintptr_t i = 0; i < n && i < 32; ++i) {
    std::string id = ToUtf8(ArrayData<MonoString*>(route)[i]);
    if (!id.empty()) ids.push_back(std::move(id));
  }
  if (ids.empty()) ids = {"Cassie", "Ronnie", "Alicia", "Donna", "Jane"};
  if (A.girlState >= 0 && A.stateItems >= 0 && A.itemGirl >= 0) {
    MonoObject* state = Field<MonoObject*>(service, A.girlState);
    int count = 0;
    MonoObject** items = state ? ListRaw(Field<MonoObject*>(state, A.stateItems), &count) : nullptr;
    std::vector<std::string> extra;
    for (int i = 0; items && i < count && i < 64; ++i) {
      if (!items[i]) continue;
      std::string id = ToUtf8(Field<MonoString*>(items[i], A.itemGirl));
      if (id.empty() || std::find(ids.begin(), ids.end(), id) != ids.end() ||
          std::find(extra.begin(), extra.end(), id) != extra.end())
        continue;
      extra.push_back(std::move(id));
    }
    std::sort(extra.begin(), extra.end());
    ids.insert(ids.end(), extra.begin(), extra.end());
  }
  return ids;
}

void RefreshPlayer() {
  std::vector<GirlEntry> girls;
  int score = -1;
  const bool inGame = InGame();
  const bool replay = inGame && Replay();
  if (inGame && !replay) {
    MonoObject* gp = A.girlGet ? Service(A.girls) : nullptr;
    if (gp) {
      for (const std::string& id : GirlIds(gp)) {
        void* args[] = {NewString(id.c_str())};
        const int hearts = CallInt(A.girlGet, gp, args);
        girls.push_back({id, hearts});
      }
    }
    if (MonoObject* ps = A.scoreGet ? Service(A.score) : nullptr) score = CallInt(A.scoreGet, ps);
  }
  const Avail a = !girls.empty() || score >= 0 ? Avail::Active : Avail::Idle;
  EditSnapshot([&](Snapshot& s) {
    s.inGame = inGame;
    s.replay = replay;
    s.girls = std::move(girls);
    s.score = score;
    if (s.avail[F_Player] != Avail::Missing) s.avail[F_Player] = a;
  });
}

// "id|value" -> id, value
bool SplitArg(const std::string& arg, std::string& id, long long& value) {
  const size_t bar = arg.rfind('|');
  if (bar == std::string::npos) return false;
  id = arg.substr(0, bar);
  value = _strtoi64(arg.c_str() + bar + 1, nullptr, 10);
  return !id.empty();
}

void AddHearts(const std::string& arg) {
  std::string id;
  long long amount = 0;
  if (!SplitArg(arg, id, amount) || amount == 0) return;
  if (const char* why = NotEditable()) {
    Toast(why);
    return;
  }
  MonoObject* gp = Service(A.girls);
  if (!gp) {
    Toast("The game's hearts aren't ready yet. Try again in a moment.");
    return;
  }
  MonoString* key = NewString(id.c_str());
  void* getArgs[] = {key};
  const int before = CallInt(A.girlGet, gp, getArgs);
  // The game doesn't stop hearts at 0, so the mod does (and at kMaxHearts). A count the story already
  // took past either limit is only moved back toward it.
  long long target = before + amount;
  target = amount < 0 ? std::max<long long>(target, std::min(before, 0))
                      : std::min<long long>(target, std::max(before, kMaxHearts));
  int delta = static_cast<int>(target - before);
  if (delta == 0) {
    Toast(amount < 0 ? id + " has no hearts to take away." : id + " already has " + std::to_string(before) + " hearts.");
    return;
  }
  if (!BackupSave()) {
    Toast("Couldn't back up your save first, so nothing was changed. See the log for details.");
    return;
  }
  void* args[] = {key, &delta};
  bool ok = false;
  Invoke(A.girlAdd, gp, args, &ok);
  const int after = CallInt(A.girlGet, gp, getArgs);
  LOG("hearts: %s %+d (%d -> %d)%s", id.c_str(), delta, before, after, ok ? "" : ", failed");
  if (ok) {
    Count(F_Player);
    Toast(id + ": " + std::to_string(after) + (after == 1 ? " heart." : " hearts."));
  } else {
    Toast("Couldn't change " + id + "'s hearts. See the log for details.");
  }
  RefreshPlayer();
}

void AddScore(const std::string& arg) {
  const long long amount = _strtoi64(arg.c_str(), nullptr, 10);
  if (amount == 0) return;
  if (const char* why = NotEditable()) {
    Toast(why);
    return;
  }
  MonoObject* ps = Service(A.score);
  if (!ps) {
    Toast("The game's score isn't ready yet. Try again in a moment.");
    return;
  }
  const int before = CallInt(A.scoreGet, ps);
  long long target = before + amount;
  target = amount < 0 ? std::max(0LL, target) : std::min<long long>(target, std::max(before, 1000000000));
  int delta = static_cast<int>(target - before);
  if (delta == 0) {
    Toast(amount < 0 ? "Your score is already 0." : "Your score can't go any higher.");
    return;
  }
  if (!BackupSave()) {
    Toast("Couldn't back up your save first, so nothing was changed. See the log for details.");
    return;
  }
  void* args[] = {&delta};
  bool ok = false;
  Invoke(A.scoreAdd, ps, args, &ok);
  const int after = CallInt(A.scoreGet, ps);
  LOG("score: %+d (%d -> %d)%s", delta, before, after, ok ? "" : ", failed");
  if (ok) {
    Count(F_Player);
    Toast("Score: " + Grouped(after) + ".");
  } else {
    Toast("Couldn't change your score. See the log for details.");
  }
  RefreshPlayer();
}

// ---------------------------------------------------------------------------------------------
// Minigames
// ---------------------------------------------------------------------------------------------
bool CanLose(mg::Kind k) { return k == mg::Kind::TugOfWar || k == mg::Kind::RedLight || k == mg::Kind::Marbles; }

// Win or Auto-win takes over a run: from here on it's filled up to the win, one story point at a time.
void StartWin(MonoObject* g, const mg::State& st, bool automatic) {
  R.winning = g;
  R.winAuto = automatic;
  LOG("%s: winning %s", automatic ? "auto-win" : "win", st.name);
}

void WinMinigame() {
  MonoObject* g = ActiveMiniGame();
  const mg::State st = mg::Inspect(g);
  if (!g) {
    Toast("Start a minigame first, then use Win this minigame.");
    return;
  }
  if (!st.known) {
    Toast("The mod doesn't know this minigame, so it can't win it.");
    return;
  }
  if (st.finished) {
    Toast(std::string(st.name) + (st.won ? " is already won." : " is already over."));
    return;
  }
  if (R.winning == g) {
    Toast(std::string("Already winning ") + st.name + ".");
    return;
  }
  StartWin(g, st, false);
  // The four minigames with a timer stay paused while the menu is open.
  Toast(std::string("Winning ") + st.name + (st.paused ? ". Close the menu to watch." : "."));
}

// While the mod's menu is open, the minigame on screen is paused the way the game's own pause menu
// pauses it: its timers stop and it ignores clicks.
void MenuPause(MonoObject* g) {
  if (!A.pause || !A.resume || A.pauseUI < 0) return;
  if (MenuOpen()) {
    if (!g) return;
    MonoObject* svc = Service(A.pauseMenu);
    bool ok = false;
    if (svc) Invoke(A.pause, svc, nullptr, &ok);  // only pauses minigames that aren't paused yet
    if (ok) R.menuPaused = true;
    return;
  }
  if (!R.menuPaused) return;
  R.menuPaused = false;
  MonoObject* svc = Service(A.pauseMenu);
  if (!svc) return;
  // The game's own pause menu is open: it resumes the minigame when it closes.
  if (Visible(Field<MonoObject*>(svc, A.pauseUI))) return;
  Invoke(A.resume, svc, nullptr);
}

// Each minigame result as the game hands it to its listeners (hkMiniGameFinished): how many have come
// in, and the last one. Main thread only. The tick runs every 45 ms, and the game clears a won run
// within a frame or two of its result (after a replay, its whole record), so the tick alone can miss it.
int g_finishSerial = 0;
bool g_finishWin = false;

// The result the game recorded for the minigame that just left the screen, for a run whose result
// didn't come through the hook (it isn't installed, or the run was skipped or stopped): 1 won,
// 0 not won, -1 none. A won minigame leaves the screen in the frame its result comes in (only a lost
// one stays, under the result window), so its own fields rarely show the win. The game keeps the last
// result and clears the minigame's name once it has handled it. A minigame it stops (title screen,
// loading a save) records nothing: its name stays, or the whole record is reset, script name included.
// The record is reset at the end of a replay too, often before the tick reads it.
int RecordedResult() {
  if (A.miniState < 0 || A.stateScript < 0 || A.stateName < 0 || A.stateResult < 0) return -1;
  MonoObject* manager = Service(A.miniGames);
  MonoObject* state = manager ? Field<MonoObject*>(manager, A.miniState) : nullptr;
  if (!state) return -1;
  auto empty = [](MonoString* s) { return !s || s->length <= 0; };
  if (!empty(Field<MonoString*>(state, A.stateName)) || empty(Field<MonoString*>(state, A.stateScript))) return -1;
  return Field<bool>(state, A.stateResult) ? 1 : 0;
}

// The run's result is in (result as RecordedResult): logged for Win, Auto-win and Autoplay.
void EndRun(int result) {
  R.runLive = false;
  const char* how = result > 0 ? "won" : result == 0 ? "ended without a win" : "closed before its result";
  if (R.winning && R.winning == R.run) {
    LOG("%s: %s %s", R.winAuto ? "auto-win" : "win", R.runName, how);
    if (result > 0) Count(R.winAuto ? F_AutoWin : F_WinMinigame);
    R.winning = nullptr;
  } else if (R.runPlayed) {
    LOG("autoplay: %s %s", R.runName, how);
  }
}

// Run tracking, Win, Auto-win and No fail, every tick.
void Minigames(double now, MonoObject* g, const mg::State& st) {
  // The run's result is in: the game handed it out, or the run left the screen (a won run leaves at
  // once; the game's record tells), or it's still there with its result (a lost run, under the result
  // window).
  if (R.runLive && g_finishSerial != R.runFinishSerial) {
    EndRun(g_finishWin ? 1 : 0);
    R.reported = R.run;
  } else if (R.runLive && g != R.run) {
    EndRun(RecordedResult());
  } else if (R.runLive && st.finished) {
    EndRun(st.won ? 1 : 0);
  }
  if (R.reported && (g != R.reported || st.finished)) R.reported = nullptr;
  // A new run: another minigame, or the same one started again (from the result window, or later on).
  const bool playing = g && st.known && !st.finished && g != R.reported;
  if (playing && !R.runLive) {
    R.run = g;
    R.runName = st.name;
    R.runLive = true;
    R.runSince = now;
    R.autoTaken = false;
    R.runPlayed = false;
    R.runFinishSerial = g_finishSerial;
  }
  if (R.winning && R.winning != R.run) R.winning = nullptr;  // a run that's gone
  if (!playing) return;
  // Autoplay plays every minigame the mod knows, so Auto-win leaves it to Autoplay while that's on.
  if (!R.winning && !R.autoTaken && On(F_AutoWin) && !On(F_AutoPlay) && now - R.runSince >= kAutoWinDelay) {
    R.autoTaken = true;
    StartWin(g, st, true);
  }
  if (R.winning == g) mg::WinStep(g);
  if (On(F_NoFail)) mg::NoFailStep(g);
}

// Shares what's on screen with the menu and the overlays. Reads the minigame after this tick's changes
// (No fail takes a miss back in the tick the game counts it).
void Publish(double now, MonoObject* g) {
  if (now - R.lastInfo < 0.25) return;
  R.lastInfo = now;
  const mg::State st = mg::Inspect(g);
  const bool inGame = InGame();
  const bool replay = inGame && Replay();
  int score = -1;
  if (inGame && !replay && A.scoreGet) {
    if (MonoObject* ps = Service(A.score)) score = CallInt(A.scoreGet, ps);
  }
  const bool playing = g && st.known && !st.finished;
  const bool autoplay = On(F_AutoPlay);
  int state = kMgNone;
  if (g) state = st.finished ? kMgDone : st.paused ? kMgPaused : kMgPlaying;
  const std::string name = g ? st.name : "";
  const std::string unknown = g && !st.known ? "The mod doesn't know this minigame" : "";
  const bool losable = playing && CanLose(st.kind);
  EditSnapshot([&](Snapshot& s) {
    s.inGame = inGame;
    s.replay = replay;
    s.minigame = name;
    s.minigameState = state;
    s.won = g && st.won;
    s.storyPause = g && st.storyPause;
    s.winning = g && R.winning == g;
    s.progress = g ? st.progress : -1.f;
    s.detail = g ? st.detail : "";
    s.score = score;
    auto set = [&](Feature f, bool active, const std::string& note) {
      if (s.avail[f] == Avail::Missing) return;
      s.avail[f] = active ? Avail::Active : Avail::Idle;
      s.note[f] = note;
    };
    set(F_WinMinigame, playing, unknown);
    set(F_AutoWin, playing && (!autoplay || (s.winning && R.winAuto)),
        playing && autoplay ? "Autoplay is playing " + name : unknown);
    set(F_AutoPlay, playing, unknown);
    set(F_NoFail, losable, playing && !losable ? name + " can't be lost" : unknown);
    set(F_GameInfo, inGame || g, "");
  });
}

// ---------------------------------------------------------------------------------------------
// Gallery, FPS and cursor
// ---------------------------------------------------------------------------------------------
// "Open the whole gallery": the game's own switch (a developer setting, not saved). The gallery
// reads it when it opens.
void Gallery() {
  if (A.openGallery < 0) return;
  const bool on = On(F_Gallery);
  if (!on && !R.galleryApplied) return;
  MonoObject* config = Config(A.galleryConfig);
  if (!config) {
    if (on) SetAvail(F_Gallery, Avail::Idle);
    return;
  }
  bool& flag = Field<bool>(config, A.openGallery);
  if (on) {
    if (!R.galleryApplied) {
      R.galleryApplied = true;
      R.galleryWas = flag;
      LOG("gallery: everything open (the game had %d)", R.galleryWas);
    }
    flag = true;
    SetAvail(F_Gallery, Avail::Active);
  } else {
    flag = R.galleryWas;
    R.galleryApplied = false;
    LOG("gallery: restored");
  }
}

void FpsUnlock(double now) {
  if (!A.setFps || !A.setVsync) return;
  if (On(F_FpsUnlock)) {
    if (!R.fpsApplied) {
      R.savedFps = CallInt(A.getFps, nullptr);
      R.savedVsync = CallInt(A.getVsync, nullptr);
      R.fpsApplied = true;
      R.lastFps = 0;
      LOG("fps unlock on (was target %d, vsync %d)", R.savedFps, R.savedVsync);
    }
    if (now - R.lastFps >= 1.0) {  // the game may reset these, so keep re-applying
      R.lastFps = now;
      int target = g_settings.fpsTarget.load();
      if (target <= 0) target = -1;
      InvokeWith(A.setVsync, nullptr, 0);
      InvokeWith(A.setFps, nullptr, target);
    }
  } else if (R.fpsApplied) {
    InvokeWith(A.setVsync, nullptr, R.savedVsync);
    InvokeWith(A.setFps, nullptr, R.savedFps);
    R.fpsApplied = false;
    LOG("fps unlock off (restored target %d, vsync %d)", R.savedFps, R.savedVsync);
  }
}

// While the menu is open the cursor must be free and visible.
void Cursor() {
  if (!A.getLock || !A.setLock || !A.getVisible || !A.setVisible) return;
  if (MenuOpen()) {
    if (!R.cursorSaved) {
      R.savedLock = CallInt(A.getLock, nullptr);
      R.savedVisible = CallBool(A.getVisible, nullptr);
      R.cursorSaved = true;
    }
    if (CallInt(A.getLock, nullptr) != 0) InvokeWith(A.setLock, nullptr, 0);
    if (!CallBool(A.getVisible, nullptr)) InvokeWith(A.setVisible, nullptr, true);
  } else if (R.cursorSaved) {
    R.cursorSaved = false;
    InvokeWith(A.setLock, nullptr, R.savedLock);
    InvokeWith(A.setVisible, nullptr, R.savedVisible);
  }
}

// ---------------------------------------------------------------------------------------------
// Ticks
// ---------------------------------------------------------------------------------------------
void RunAction(Action a, const std::string& arg) {
  switch (a) {
    case Action::WinMinigame: WinMinigame(); break;
    case Action::AddHearts: AddHearts(arg); break;
    case Action::AddScore: AddScore(arg); break;
    case Action::RefreshPlayer: RefreshPlayer(); break;
  }
}

void TickImpl(void*) {
  const double now = Now();
  Action action;
  std::string arg;
  while (PopAction(action, arg)) RunAction(action, arg);

  Cursor();
  FpsUnlock(now);
  Gallery();

  MonoObject* g = ActiveMiniGame();
  const mg::State st = mg::Inspect(g);
  MenuPause(g);
  Minigames(now, g, st);
  Publish(now, g);

  // The hearts and score list only matters while the menu is open.
  const bool open = MenuOpen();
  if (open && (!R.menuWasOpen || now - R.lastPlayer >= 1.0)) {
    R.lastPlayer = now;
    RefreshPlayer();
  }
  R.menuWasOpen = open;
}

// Autoplay: once per frame, so its inputs keep up with the minigame. It stops while the menu is open
// and while Win finishes the run.
void FrameImpl(void*) {
  MonoObject* g = On(F_AutoPlay) && !MenuOpen() ? ActiveMiniGame() : nullptr;
  if (!g || g == R.winning) {
    if (R.playing) {
      mg::StopPlaying();
      R.playing = false;
    }
    return;
  }
  R.playing = true;
  const float dt = InvokeValue<float>(A.deltaTime, nullptr);
  const int inputs = mg::PlayFrame(g, Now(), dt);
  if (inputs <= 0) return;
  Count(F_AutoPlay, inputs);
  if (g == R.run) R.runPlayed = true;
}

std::atomic<bool> g_inTick{false};
bool g_ready = false;
std::atomic<int> g_gfxDevice{-1};  // see GraphicsDevice()

// Unity's graphics API, for the renderer status ModDeck shows. Read once, on the main thread.
void ReadGraphicsDevice() {
  bool ok = true;
  const int type = InvokeValue<int>(A.gfxDevice, nullptr, nullptr, &ok);
  g_gfxDevice = ok ? type : -2;
  LOG(ok ? "unity: graphics device type %d" : "unity: graphics device type unknown (%d)", type);
}

void Tick() {
  if (!g_ready || g_inTick.exchange(true)) return;
  const double now = Now();
  if (A.frameCount && A.deltaTime && now >= R.pausedUntil && (On(F_AutoPlay) || R.lastFrame >= 0)) {
    const int frame = CallInt(A.frameCount, nullptr);
    if (frame != R.lastFrame) {
      R.lastFrame = On(F_AutoPlay) ? frame : -1;  // one more frame after it's turned off, to let go
      if (!SafeCall(FrameImpl, nullptr)) {
        ++R.faults;
        R.pausedUntil = now + 2.0;
        LOG("autoplay faulted (%d, %s); pausing features for 2 s", R.faults, LastFault().c_str());
      }
    }
  }
  if (now - R.lastFast >= 0.045 && now >= R.pausedUntil) {
    R.lastFast = now;
    static bool first = true;
    if (first) {
      first = false;
      LOG("main thread is ticking (thread %lu)", GetCurrentThreadId());
      EditSnapshot([](Snapshot& s) { s.mainThread = true; });
      ReadGraphicsDevice();
    }
    if (!SafeCall(TickImpl, nullptr)) {
      ++R.faults;
      R.pausedUntil = now + 2.0;
      LOG("feature tick faulted (%d, %s); pausing features for 2 s", R.faults, LastFault().c_str());
    }
  }
  g_inTick = false;
}

// ---------------------------------------------------------------------------------------------
// Hooks (on the JIT-compiled code of managed methods; Mono passes no hidden method argument)
// ---------------------------------------------------------------------------------------------
using UpdateFn = void (*)(void* self);
using SetInputFn = void (*)(void* self, float value);
using FinishedFn = void (*)(void* self, intptr_t win);  // a managed bool, in the register's low byte

UpdateFn oEventSystemUpdate = nullptr;
UpdateFn oRuntimeUpdate = nullptr;
SetInputFn oSetInput = nullptr;
FinishedFn oMiniGameFinished = nullptr;

// Input modules turned off while the menu is open.
std::vector<Handle> g_inputOff;

// While the menu is open the game's UI input module is turned off. Skipping EventSystem.Update alone
// isn't enough: the Input System's module keeps the clicks it is sent and acts on them as soon as it
// runs again, so a click on the menu would press the game button under it when the menu closes.
// Turning the module off drops what it holds, and it starts clean when it's turned back on.
void GuardInput(bool open) {
  if (!open) {
    if (g_inputOff.empty()) return;
    for (Handle h : g_inputOff) {
      if (MonoObject* module = Held(h)) {
        bool on = true;
        void* args[] = {&on};
        Invoke(A.setEnabled, module, args);  // a module destroyed meanwhile throws; Invoke catches it
      }
      Drop(h);
    }
    g_inputOff.clear();
    return;
  }
  if (!A.esCurrent || !A.getComponent || !A.inputModule || !A.getEnabled || !A.setEnabled) return;
  MonoObject* es = CallObj(A.esCurrent, nullptr);
  void* typeArgs[] = {TypeOf(A.inputModule)};
  MonoObject* module = es && typeArgs[0] ? CallObj(A.getComponent, es, typeArgs) : nullptr;
  if (!module || !CallBool(A.getEnabled, module)) return;  // none, or already off (by us or the game)
  bool off = false, ok = false;
  void* args[] = {&off};
  Invoke(A.setEnabled, module, args, &ok);
  if (ok) g_inputOff.push_back(Hold(module));
}

// While the menu is open the game's UI doesn't get clicks meant for the menu. Tick() still runs.
void hkEventSystemUpdate(void* self) {
  Tick();
  const bool open = MenuOpen();
  if (g_ready) GuardInput(open);
  if (!open) oEventSystemUpdate(self);
}
// Naninovel's per-frame behaviour: a second tick source, for screens without an EventSystem.
void hkRuntimeUpdate(void* self) {
  Tick();
  if (g_ready && !MenuOpen()) GuardInput(false);  // turns the UI's input back on even if no EventSystem runs
  oRuntimeUpdate(self);
}
// Visual-novel input (click / Space / Enter to continue, Escape for the pause menu): ignored while the
// menu is open, so menu clicks don't advance the story. Releases still go through so nothing stays held.
void hkSetInput(void* self, float value) {
  if (value > 0.f && MenuOpen()) return;
  oSetInput(self, value);
}
// The game hands each minigame result to its listeners the moment it comes in; this one is the
// achievements'. The hook notes the result for run tracking (see Minigames) and passes the call on
// unchanged. The call is its last statement, so it compiles to a jump: no native frame stays between
// the game's managed frames, and an exception the game throws there unwinds as it would without the mod.
void hkMiniGameFinished(void* self, intptr_t win) {
  g_finishWin = (win & 0xFF) != 0;
  ++g_finishSerial;
  oMiniGameFinished(self, win);
}

template <class T>
bool HookMethod(MonoMethod* m, void* detour, T& original, const char* what) {
  if (!m) {
    LOG("hook %s: method not found", what);
    return false;
  }
  void* target = CompileMethod(m);
  if (!target) {
    LOG("hook %s: couldn't compile %s", what, FullName(m).c_str());
    return false;
  }
  std::string how;
  const bool ok = jithook::Install(target, detour, reinterpret_cast<void**>(&original), &how);
  LOG("hook %s at %p: %s", what, target, how.c_str());
  return ok;
}

}  // namespace

bool Setup() {
  Resolve();
  bool tick = false;
  tick |= HookMethod(FindMethod(FindClass("UnityEngine.EventSystems", "EventSystem"), "Update", 0),
                     reinterpret_cast<void*>(&hkEventSystemUpdate), oEventSystemUpdate, "EventSystem.Update");
  tick |= HookMethod(FindMethod(FindClass("Naninovel", "RuntimeBehaviour"), "Update", 0),
                     reinterpret_cast<void*>(&hkRuntimeUpdate), oRuntimeUpdate, "Naninovel.RuntimeBehaviour.Update");
  HookMethod(FindMethod(FindClass("Naninovel", "InputSampler"), "SetInputValue", 1),
             reinterpret_cast<void*>(&hkSetInput), oSetInput, "Naninovel.InputSampler.SetInputValue");
  // Minigame results as they come in. Without it, run tracking reads the game's record instead.
  HookMethod(FindMethod(FindClass("Naninovel.U.Achievement", "AchievementService"), "HandleMiniGameFinished", 1),
             reinterpret_cast<void*>(&hkMiniGameFinished), oMiniGameFinished,
             "AchievementService.HandleMiniGameFinished");

  if (!tick || !A.gfxDevice) g_gfxDevice = -2;  // nothing will ask Unity for it
  if (!tick) {
    LOG("no main-thread hook could be installed; game features are disabled");
    EditSnapshot([](Snapshot& s) {
      for (auto& a : s.avail) a = Avail::Missing;
    });
    return false;
  }
  g_ready = true;
  return true;
}

int GraphicsDevice() { return g_gfxDevice.load(); }

}  // namespace mod::game
