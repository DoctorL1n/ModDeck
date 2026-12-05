// Game features. Everything here runs on Unity's main thread (from the hooks installed in Setup),
// so calling into the game is safe. Each feature checks its own classes and is skipped if any are missing.
#include "game.h"

#include <MinHook.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <unordered_map>

#include "autoplay.h"
#include "jithook.h"
#include "mono.h"
#include "state.h"

namespace fs = std::filesystem;
using namespace mono;

namespace mod::game {
namespace {

// MiniGameStates and GameStates use the same values.
constexpr int kOff = 0, kPlay = 1, kPaused = 4, kLoading = 5;

// ---------------------------------------------------------------------------------------------
// Resolved game API
// ---------------------------------------------------------------------------------------------
struct GameApi {
  // Unity
  MonoMethod *getFps = nullptr, *setFps = nullptr, *getVsync = nullptr, *setVsync = nullptr;
  MonoMethod *getLock = nullptr, *setLock = nullptr, *getVisible = nullptr, *setVisible = nullptr;
  MonoMethod *company = nullptr, *product = nullptr, *dataPath = nullptr;
  MonoMethod* frameCount = nullptr;  // Time.frameCount: autoplay runs once per frame
  MonoMethod* gfxDevice = nullptr;  // SystemInfo.get_graphicsDeviceType
  // The UI's input module and its input source, turned off while the menu is open
  MonoMethod* esCurrent = nullptr;      // EventSystem.get_current
  MonoMethod* getComponent = nullptr;   // Component.GetComponent(Type)
  MonoClass* inputModule = nullptr;     // BaseInputModule
  MonoMethod* inputOverride = nullptr;  // BaseInputModule.get_inputOverride
  MonoMethod *getEnabled = nullptr, *setEnabled = nullptr;  // Behaviour.enabled

  // Minigames
  MonoMethod* inPlay = nullptr;  // MiniGamesController.MiniGameInPlay()
  MonoMethod* mgState = nullptr;  // MiniGameData.get_State

  // Rhythm game
  MonoClass* rhythm = nullptr;  // RhythmGameController
  MonoClassField* rhythmData = nullptr;  // static RhythmGameData _data
  MonoMethod* rhythmRefresh = nullptr;  // CallOnUpdate(): redraws the HP and Ultimate bars
  int rdHp = -1, rdDefaultHp = -1, rdUlt = -1, rdUltMax = -1, rdScore = -1;

  // Save model
  MonoClass* gameCtrl = nullptr;
  MonoClassField* gameData = nullptr;  // static GameModel _data
  MonoMethod* gameState = nullptr;  // GameModel.get_State
  MonoMethod* editorIndex = nullptr;  // GameModel.GetEditorIndex(): Type -> IGameData

  // Player stats
  MonoClass* hero = nullptr;
  MonoMethod *heroNames = nullptr, *heroGet = nullptr, *heroSet = nullptr;

  // Items
  MonoClass* gameInventory = nullptr;
  MonoClassField* inventory = nullptr;  // static Inventory _inventory (the player's)
  MonoMethod *addCount = nullptr, *removeCount = nullptr, *countOf = nullptr;
  MonoMethod *presets = nullptr, *buildProbe = nullptr, *maxOf = nullptr;
  MonoClass* itemModel = nullptr;
  MonoMethod* recName = nullptr;

  // Gallery
  MonoClass* settings = nullptr;
  MonoMethod* settingsSelf = nullptr;
  int galleryOpen = -1;  // GameSettings.<IsGalleryAlwaysOpened>k__BackingField
};
GameApi A;

// ---------------------------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------------------------
bool On(Feature f) { return g_settings.on[f].load(std::memory_order_relaxed); }
void Count(Feature f) {
  EditSnapshot([f](Snapshot& s) { ++s.count[f]; });
}
void SetAvail(Feature f, Avail a) {
  EditSnapshot([&](Snapshot& s) {
    if (s.avail[f] != Avail::Missing) s.avail[f] = a;
  });
}

int CallInt(MonoMethod* m, void* o, void** args = nullptr) { return m ? InvokeValue<int>(m, o, args) : 0; }
bool CallBool(MonoMethod* m, void* o, void** args = nullptr) { return m && InvokeValue<bool>(m, o, args); }
long long CallLong(MonoMethod* m, void* o, void** args = nullptr) { return m ? InvokeValue<long long>(m, o, args) : 0; }
MonoObject* CallObj(MonoMethod* m, void* o, void** args = nullptr) { return m ? Invoke(m, o, args) : nullptr; }
template <class T>
void InvokeWith(MonoMethod* m, void* o, T value) {
  void* args[] = {&value};
  if (m) Invoke(m, o, args);
}
std::string Str(MonoObject* o) { return ToUtf8(reinterpret_cast<MonoString*>(o)); }

MonoObject* StaticObj(MonoClass* k, MonoClassField* f) {
  MonoObject* o = nullptr;
  if (k && f) StaticGet(k, f, &o);
  return o;
}

int Off(MonoClass* k, const char* field) { return FieldOffset(FindField(k, field)); }
// Offset of an auto-property's compiler-generated field.
int BackingOff(MonoClass* k, const char* prop) {
  return Off(k, ("<" + std::string(prop) + ">k__BackingField").c_str());
}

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
  A.gfxDevice = FindMethod(FindClass("UnityEngine", "SystemInfo"), "get_graphicsDeviceType", 0);
  A.esCurrent = FindMethod(FindClass("UnityEngine.EventSystems", "EventSystem"), "get_current", 0);
  A.getComponent = FindMethodArg0(FindClass("UnityEngine", "Component"), "GetComponent", 1, "System.Type");
  A.inputModule = FindClass("UnityEngine.EventSystems", "BaseInputModule");
  A.inputOverride = FindMethod(A.inputModule, "get_inputOverride", 0);
  MonoClass* behaviour = FindClass("UnityEngine", "Behaviour");
  A.getEnabled = FindMethod(behaviour, "get_enabled", 0);
  A.setEnabled = FindMethod(behaviour, "set_enabled", 1);
  LOG("unity: input guard=%d (input source %d)",
      A.esCurrent && A.getComponent && A.inputModule && A.getEnabled && A.setEnabled, !!A.inputOverride);
  LOG("unity: fps=%d cursor=%d save path=%d graphics=%d", A.setFps && A.setVsync, A.setLock && A.setVisible,
      !!A.dataPath, !!A.gfxDevice);
  Need(A.getFps && A.setFps && A.getVsync && A.setVsync, {F_FpsUnlock}, "Application.targetFrameRate");

  // Minigames
  A.inPlay = FindMethod(FindClass("Vortex.Sdk.MiniGamesSystem.MiniGames.Bus", "MiniGamesController"),
                        "MiniGameInPlay", 0);
  A.mgState = FindMethod(FindClass("Vortex.Sdk.MiniGamesSystem.MiniGames.Model", "MiniGameData"), "get_State", 0);
  Need(A.inPlay && A.mgState, {F_WinMinigame, F_AutoWin, F_AutoPlay}, "MiniGamesController.MiniGameInPlay");
  A.frameCount = FindMethod(FindClass("UnityEngine", "Time"), "get_frameCount", 0);
  Need(A.frameCount && autoplay::Resolve(), {F_AutoPlay}, "Time.frameCount");

  // Rhythm game
  A.rhythm = FindClass("RhythmGame.Controllers", "RhythmGameController");
  A.rhythmData = FindField(A.rhythm, "_data");
  A.rhythmRefresh = FindMethod(A.rhythm, "CallOnUpdate", 0);
  MonoClass* rd = FindClass("RhythmGame.Model.Game", "RhythmGameData");
  A.rdHp = BackingOff(rd, "HP");
  A.rdDefaultHp = BackingOff(rd, "DefaultHP");
  A.rdUlt = BackingOff(rd, "UltimateCounter");
  A.rdUltMax = BackingOff(rd, "UltimateCounterMax");
  A.rdScore = BackingOff(rd, "Score");
  LOG("rhythm: data=%d hp=%d/%d ult=%d/%d score=%d refresh=%d", !!A.rhythmData, A.rdHp, A.rdDefaultHp, A.rdUlt,
      A.rdUltMax, A.rdScore, !!A.rhythmRefresh);
  Need(A.rhythmData && A.rdHp >= 0 && A.rdDefaultHp >= 0, {F_NoDamage}, "RhythmGameData.HP");
  Need(A.rhythmData && A.rdUlt >= 0 && A.rdUltMax >= 0, {F_UltimateReady}, "RhythmGameData.UltimateCounter");

  // Save model and player stats
  A.gameCtrl = FindClass("Vortex.Sdk.Core.GameCore", "GameController");
  A.gameData = FindField(A.gameCtrl, "_data");
  MonoClass* model = FindClass("Vortex.Sdk.Core.GameCore", "GameModel");
  A.gameState = FindMethod(model, "get_State", 0);
  A.editorIndex = FindMethod(model, "GetEditorIndex", 0);
  A.hero = FindClass("HeroParametersSystem", "HeroParameters");
  A.heroNames = FindMethod(A.hero, "GetParameters", 0);
  A.heroGet = FindMethodArg0(A.hero, "GetValue", 1, "System.String");
  A.heroSet = FindMethodArg0(A.hero, "SetValue", 2, "System.String");

  // Items
  A.gameInventory = FindClass("SexMusicIdol", "GameInventoryController");
  A.inventory = FindField(A.gameInventory, "_inventory");
  MonoClass* invCtrl = FindClass("Vortex.Sdk.InventorySystem.Controllers", "InventoryController");
  const char* invType = "Vortex.Sdk.InventorySystem.Model.Inventory";
  A.addCount = FindMethodArg0(invCtrl, "AddCount", 3, invType);
  A.removeCount = FindMethodArg0(invCtrl, "RemoveCount", 3, invType);
  A.countOf = FindMethodArg0(invCtrl, "CountOf", 2, invType);
  A.presets = FindPlainMethod(FindClass("Vortex.Core.DatabaseSystem.Bus", "Database"), "GetMultiInstancePresets", 0);
  A.buildProbe = FindMethod(FindClass("Vortex.Sdk.ItemsSystem.Bus", "ItemsBus"), "BuildProbe", 2);
  A.itemModel = FindClass("Vortex.Sdk.ItemsSystem.Model", "ItemModel");
  A.maxOf = FindMethodArg0(FindClass("Vortex.Sdk.InventorySystem.Controllers", "StackController"), "MaxOf", 1,
                           "Vortex.Sdk.ItemsSystem.Model.ItemModel");
  A.recName = FindMethod(FindClass("Vortex.Core.DatabaseSystem.Model", "Record"), "get_Name", 0);
  LOG("player: model=%d state=%d index=%d hero=%d/%d/%d items=%d/%d/%d catalog=%d/%d/%d", !!A.gameData,
      !!A.gameState, !!A.editorIndex, !!A.heroNames, !!A.heroGet, !!A.heroSet, !!A.inventory, !!A.addCount,
      !!A.countOf, !!A.presets, !!A.buildProbe, !!A.recName);
  if (A.presets) LOG("catalog source: %s", FullName(A.presets).c_str());
  Need(A.gameData && A.gameState && A.editorIndex && A.hero && A.heroNames && A.heroGet && A.heroSet &&
           A.gameInventory && A.inventory && A.addCount && A.countOf && A.presets && A.buildProbe &&
           A.itemModel && A.recName && A.dataPath,
       {F_Player}, "player stats and items");

  // Gallery
  A.settings = FindClass("KyokoLib.GameSettingsLib", "GameSettings");
  A.settingsSelf = FindMethod(A.settings, "get_Self", 0);
  A.galleryOpen = BackingOff(A.settings, "IsGalleryAlwaysOpened");
  Need(A.settingsSelf && A.galleryOpen >= 0, {F_Gallery}, "GameSettings.IsGalleryAlwaysOpened");
}

// ---------------------------------------------------------------------------------------------
// Save backup
// ---------------------------------------------------------------------------------------------
// Before the first stat or item change of a session, the game's save folder (persistentDataPath:
// Saves\ and NaninovelData\) is copied to %LOCALAPPDATA%\ModDeck\SpdhMod\backups\save-<time>\files,
// and the game's PlayerPrefs (registry, HKCU\Software\<company>\<product>) are exported next to it as
// prefs.reg. To restore, copy the files back while the game is closed (and double-click prefs.reg).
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
  if (files <= 0) {
    LOG(files < 0 ? "backup: a save file couldn't be copied" : "backup: no save files found");
    return false;
  }
  g_backedUp = true;
  return true;
}

// ---------------------------------------------------------------------------------------------
// Minigames
// ---------------------------------------------------------------------------------------------
struct MiniGame {
  MonoObject* ctrl = nullptr;
  MonoObject* data = nullptr;
  int state = -1;
  bool rhythm = false;
  std::string name;
};

std::string MiniGameName(MonoClass* k) {
  std::string n = ClassName(k);
  if (n.size() > 10 && n.compare(n.size() - 10, 10, "Controller") == 0) n.resize(n.size() - 10);
  if (n == "Armwrestling") return "Arm Wrestling";
  std::string out;
  for (size_t i = 0; i < n.size(); ++i) {
    if (i && isupper(static_cast<unsigned char>(n[i])) && islower(static_cast<unsigned char>(n[i - 1]))) out += ' ';
    out += n[i];
  }
  return out;
}

MiniGame Current() {
  MiniGame g;
  if (!A.inPlay || !A.mgState) return g;
  g.ctrl = CallObj(A.inPlay, nullptr);
  if (!g.ctrl) return g;
  MonoClass* k = ClassOf(g.ctrl);
  g.rhythm = A.rhythm && IsSubclassOf(k, A.rhythm);
  g.name = MiniGameName(k);
  g.data = CallObj(MethodOf(g.ctrl, "GetData", 0), g.ctrl);
  g.state = g.data ? CallInt(A.mgState, g.data) : -1;
  return g;
}

bool CheatWin(const MiniGame& g) {
  bool ok = false;
  if (MonoMethod* cheat = MethodOf(g.ctrl, "CheatWin", 0)) Invoke(cheat, g.ctrl, nullptr, &ok);
  return ok;
}

// ---------------------------------------------------------------------------------------------
// Player stats and items
// ---------------------------------------------------------------------------------------------
MonoObject* Model() { return StaticObj(A.gameCtrl, A.gameData); }

bool InGame() {
  MonoObject* model = Model();
  if (!model || !A.gameState) return false;
  const int state = CallInt(A.gameState, model);
  return state != kOff && state != kLoading;
}

MonoObject* Hero() {
  MonoObject* model = Model();
  if (!model || !A.editorIndex || !A.hero) return nullptr;
  MonoObject* index = CallObj(A.editorIndex, model);
  MonoMethod* tryGet = MethodOf(index, "TryGetValue", 2);
  if (!tryGet) return nullptr;
  MonoObject* hero = nullptr;
  void* args[] = {TypeOf(A.hero), &hero};
  return CallBool(tryGet, index, args) ? hero : nullptr;
}

MonoObject* Inventory() { return StaticObj(A.gameInventory, A.inventory); }

struct Runtime {
  double lastFast = 0, lastInfo = 0, lastPlayer = 0, lastFps = 0;
  bool fpsApplied = false;
  int savedFps = -1, savedVsync = 1;
  bool cursorSaved = false;
  int savedLock = 0;
  bool savedVisible = true;
  // Auto-win: the run being watched, when it started playing, and whether it was already won.
  MonoObject* autoCtrl = nullptr;
  double playSince = 0;
  bool autoDone = false;
  // Autoplay runs every frame (Tick is called twice per frame, from two hooks).
  int lastFrame = -1;
  // Gallery flag as the game had it before the mod changed it.
  bool galleryApplied = false, galleryWas = false;
  // Every item preset (built once, the first time a save is loaded).
  bool catalogBuilt = false;
  std::vector<ItemEntry> catalog;
  int faults = 0;
  double pausedUntil = 0;
};
Runtime R;

void BuildCatalog() {
  R.catalogBuilt = true;
  MonoArray* guids = reinterpret_cast<MonoArray*>(CallObj(A.presets, nullptr));
  const uintptr_t n = ArrayLength(guids);
  MonoString** data = n ? ArrayData<MonoString*>(guids) : nullptr;
  for (uintptr_t i = 0; i < n; ++i) {
    void* args[] = {data[i], nullptr};
    MonoObject* item = CallObj(A.buildProbe, nullptr, args);
    if (!item || !IsSubclassOf(ClassOf(item), A.itemModel)) continue;
    ItemEntry e;
    e.guid = ToUtf8(data[i]);
    e.name = Str(CallObj(A.recName, item));
    if (e.guid.empty() || e.name.empty()) continue;  // presets that aren't items
    void* margs[] = {item};
    e.stackMax = A.maxOf ? std::max(1, CallInt(A.maxOf, nullptr, margs)) : 1;
    R.catalog.push_back(std::move(e));
  }
  std::sort(R.catalog.begin(), R.catalog.end(),
            [](const ItemEntry& a, const ItemEntry& b) { return a.name < b.name; });
  LOG("items: %zu items among %zu presets", R.catalog.size(), static_cast<size_t>(n));
}

void RefreshPlayer() {
  std::vector<StatEntry> stats;
  std::vector<ItemEntry> items;
  const bool inGame = InGame();
  if (inGame) {
    if (MonoObject* hero = Hero()) {
      MonoArray* names = reinterpret_cast<MonoArray*>(CallObj(A.heroNames, hero));
      const uintptr_t n = ArrayLength(names);
      MonoString** data = n ? ArrayData<MonoString*>(names) : nullptr;
      for (uintptr_t i = 0; i < n; ++i) {
        void* args[] = {data[i]};
        stats.push_back({ToUtf8(data[i]), CallInt(A.heroGet, hero, args)});
      }
    }
    if (MonoObject* inv = Inventory()) {
      if (!R.catalogBuilt) BuildCatalog();
      for (const ItemEntry& c : R.catalog) {
        ItemEntry e = c;
        void* args[] = {inv, NewString(c.guid.c_str())};
        e.owned = CallLong(A.countOf, nullptr, args);
        items.push_back(std::move(e));
      }
    }
  }
  const Avail a = !stats.empty() || !items.empty() ? Avail::Active : Avail::Idle;
  EditSnapshot([&](Snapshot& s) {
    s.inGame = inGame;
    s.stats = std::move(stats);
    s.items = std::move(items);
    if (s.avail[F_Player] != Avail::Missing) s.avail[F_Player] = a;
  });
}

// "name|value" -> name, value
bool SplitArg(const std::string& arg, std::string& name, long long& value) {
  const size_t bar = arg.rfind('|');
  if (bar == std::string::npos) return false;
  name = arg.substr(0, bar);
  value = _strtoi64(arg.c_str() + bar + 1, nullptr, 10);
  return !name.empty();
}

std::string ItemName(const std::string& guid) {
  for (const ItemEntry& e : R.catalog)
    if (e.guid == guid) return e.name;
  return guid;
}

void SetStat(const std::string& arg) {
  std::string name;
  long long value = 0;
  MonoObject* hero = InGame() ? Hero() : nullptr;
  if (!SplitArg(arg, name, value) || !hero) {
    Toast("Load a save first, then change stats.");
    return;
  }
  if (!BackupSave()) {
    Toast("Couldn't back up your save first, so nothing was changed. See the log for details.");
    return;
  }
  int v = static_cast<int>(std::clamp<long long>(value, -1000000000LL, 1000000000LL));
  MonoString* key = NewString(name.c_str());
  void* args[] = {key, &v};
  Invoke(A.heroSet, hero, args);
  void* gargs[] = {key};
  const int now = CallInt(A.heroGet, hero, gargs);
  LOG("stat %s set to %d (now %d)", name.c_str(), v, now);
  Count(F_Player);
  if (now != v) Toast(name + " is now " + std::to_string(now) + " (the game limits this stat).");
  RefreshPlayer();
}

void AddItem(const std::string& arg) {
  std::string guid;
  long long amount = 0;
  MonoObject* inv = InGame() ? Inventory() : nullptr;
  if (!SplitArg(arg, guid, amount) || amount == 0 || !inv) {
    Toast("Load a save first, then add items.");
    return;
  }
  if (!BackupSave()) {
    Toast("Couldn't back up your save first, so nothing was changed. See the log for details.");
    return;
  }
  MonoString* g = NewString(guid.c_str());
  long long n = amount < 0 ? -amount : amount;
  void* args[] = {inv, g, &n};
  bool ok = false;
  const bool done = amount > 0 ? InvokeValue<bool>(A.addCount, nullptr, args, &ok)
                               : A.removeCount && InvokeValue<bool>(A.removeCount, nullptr, args, &ok);
  const std::string name = ItemName(guid);
  LOG("item %s (%s) %+lld: %s", name.c_str(), guid.c_str(), amount, done ? "ok" : "refused");
  if (done) {
    Count(F_Player);
    Toast((amount > 0 ? "Added " : "Removed ") + std::to_string(n) + " x " + name + ".");
  } else {
    Toast(amount > 0 ? "The game didn't accept that many " + name + " (the inventory may be full)."
                     : "You don't have that many " + name + ".");
  }
  RefreshPlayer();
}

void WinMinigame() {
  const MiniGame g = Current();
  if (!g.ctrl) {
    Toast("Start a minigame first, then use Win this minigame.");
    return;
  }
  if (g.state == kPaused) {
    Toast("Unpause the minigame first.");
    return;
  }
  if (g.state != kPlay) {
    Toast("The minigame isn't running yet.");
    return;
  }
  if (CheatWin(g)) {
    Count(F_WinMinigame);
    Toast(g.name + " won.");
  } else {
    Toast("Couldn't win " + g.name + ". See the log for details.");
  }
}

void RunAction(Action a, const std::string& arg) {
  switch (a) {
    case Action::WinMinigame: WinMinigame(); break;
    case Action::AddItem: AddItem(arg); break;
    case Action::SetStat: SetStat(arg); break;
    case Action::RefreshPlayer: RefreshPlayer(); break;
  }
}

// ---------------------------------------------------------------------------------------------
// Features
// ---------------------------------------------------------------------------------------------
// Wins each minigame 1.5 s after it starts playing (once per run).
void AutoWin(double now, const MiniGame& g) {
  if (!g.ctrl || (g.state != kPlay && g.state != kPaused)) {
    R.autoCtrl = nullptr;
    R.autoDone = false;
    return;
  }
  if (g.ctrl != R.autoCtrl) {
    R.autoCtrl = g.ctrl;
    R.playSince = now;
    R.autoDone = false;
  }
  if (g.state != kPlay || R.autoDone || !On(F_AutoWin) || now - R.playSince < 1.5) return;
  if (On(F_AutoPlay) && autoplay::Supports(g.ctrl)) return;  // Autoplay is playing this one
  R.autoDone = true;
  if (CheatWin(g)) {
    Count(F_AutoWin);
    LOG("auto-win: %s won", g.name.c_str());
  }
}

// Rhythm game: keep HP full (the hooks below also block damage) and the Ultimate meter charged.
void Rhythm(const MiniGame& g, int& hp, int& hpMax, int& ult, int& ultMax, int& score) {
  hp = hpMax = ult = ultMax = score = -1;
  MonoObject* data = g.rhythm ? StaticObj(A.rhythm, A.rhythmData) : nullptr;
  if (!data) return;
  const bool live = g.state == kPlay;
  bool changed = false;
  if (A.rdHp >= 0 && A.rdDefaultHp >= 0) {
    int& h = Field<int>(data, A.rdHp);
    const int full = Field<int>(data, A.rdDefaultHp);
    if (live && On(F_NoDamage) && full > 0 && h < full) {
      h = full;
      changed = true;
    }
    hp = h;
    hpMax = full;
  }
  if (A.rdUlt >= 0 && A.rdUltMax >= 0) {
    int& u = Field<int>(data, A.rdUlt);
    const int full = Field<int>(data, A.rdUltMax);
    if (live && On(F_UltimateReady) && full > 0 && u < full) {
      u = full;
      changed = true;
    }
    ult = u;
    ultMax = full;
  }
  if (A.rdScore >= 0) score = Field<int>(data, A.rdScore);
  if (changed && A.rhythmRefresh) Invoke(A.rhythmRefresh, nullptr, nullptr);
}

// "Show the full gallery": the game's own gallery switch (a developer setting, not saved).
void Gallery() {
  if (!A.settingsSelf || A.galleryOpen < 0) return;
  const bool on = On(F_Gallery);
  if (!on && !R.galleryApplied) return;
  MonoObject* settings = CallObj(A.settingsSelf, nullptr);
  if (!settings) {
    SetAvail(F_Gallery, Avail::Idle);
    return;
  }
  bool& flag = Field<bool>(settings, A.galleryOpen);
  if (on) {
    if (!R.galleryApplied) {
      R.galleryApplied = true;
      R.galleryWas = flag;
      LOG("gallery: full gallery on");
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
  if (g_menuOpen.load()) {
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

void TickImpl(void*) {
  const double now = Now();
  Action action;
  std::string arg;
  while (PopAction(action, arg)) RunAction(action, arg);

  Cursor();
  FpsUnlock(now);
  Gallery();

  const MiniGame g = Current();
  AutoWin(now, g);
  int hp, hpMax, ult, ultMax, score;
  Rhythm(g, hp, hpMax, ult, ultMax, score);

  if (now - R.lastInfo >= 0.5) {
    R.lastInfo = now;
    const bool playing = g.ctrl && (g.state == kPlay || g.state == kPaused);
    const bool rhythm = playing && g.rhythm && hp >= 0;
    const bool inGame = InGame();
    const bool autoplay = On(F_AutoPlay);
    const bool playable = playing && autoplay::Supports(g.ctrl);
    EditSnapshot([&](Snapshot& s) {
      s.minigame = g.ctrl ? g.name : "";
      s.minigameState = g.ctrl ? g.state : -1;
      s.hp = hp;
      s.hpMax = hpMax;
      s.ultimate = ult;
      s.ultimateMax = ultMax;
      s.score = score;
      s.inGame = inGame;
      auto set = [&](Feature f, bool active) {
        if (s.avail[f] != Avail::Missing) s.avail[f] = active ? Avail::Active : Avail::Idle;
      };
      set(F_WinMinigame, playing);
      set(F_AutoWin, playing && !(autoplay && playable));
      s.note[F_AutoWin] = playing && autoplay && playable ? "Autoplay is playing " + g.name : "";
      set(F_AutoPlay, playable);
      s.note[F_AutoPlay] = playing && !playable ? "Can't play " + g.name + "; use Win or Auto-win" : "";
      set(F_NoDamage, rhythm);
      set(F_UltimateReady, rhythm);
      set(F_GameInfo, playing || inGame);
    });
  }
  // The stats and items list only matters while the menu is open.
  if (g_menuOpen.load() && now - R.lastPlayer >= 1.0) {
    R.lastPlayer = now;
    RefreshPlayer();
  }
}

// Autoplay: once per frame, so presses land on the frame a note arrives.
void FrameImpl(void*) {
  const bool on = On(F_AutoPlay);
  const MiniGame g = on ? Current() : MiniGame{};
  const int inputs = autoplay::Frame(on, g.ctrl, g.data, g.state, Now());
  if (inputs > 0) EditSnapshot([inputs](Snapshot& s) { s.count[F_AutoPlay] += inputs; });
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
  if (A.frameCount && now >= R.pausedUntil && (On(F_AutoPlay) || R.lastFrame >= 0)) {
    const int frame = CallInt(A.frameCount, nullptr);
    if (frame != R.lastFrame) {
      R.lastFrame = On(F_AutoPlay) ? frame : -1;  // one more frame after it's turned off, to let go of keys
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
using StaticFn = void (*)();
using ChangeHpFn = void (*)(void* data, int32_t value);
using SetInputFn = void (*)(void* self, float value);

UpdateFn oEventSystemUpdate = nullptr;
UpdateFn oTimeUpdate = nullptr;
ChangeHpFn oChangeHp = nullptr;
StaticFn oCheckFail = nullptr;
SetInputFn oSetInput = nullptr;

bool MenuOpen() { return g_menuOpen.load(std::memory_order_relaxed); }

// The UI's input module and input source while the menu has them turned off.
std::vector<Handle> g_inputOff;

void TurnOff(MonoObject* behaviour) {
  if (!behaviour || !CallBool(A.getEnabled, behaviour)) return;  // none, or already off (by us or the game)
  bool off = false, ok = false;
  void* args[] = {&off};
  Invoke(A.setEnabled, behaviour, args, &ok);
  if (ok) g_inputOff.push_back(Hold(behaviour));
}

// While the menu is open the game's UI input module is turned off, and so is the input source it reads.
// Skipping EventSystem.Update alone isn't enough: the game's VirtualCursorBaseInput records each button
// press and release as it happens and only forgets them once the module has run, so a click on the menu
// would press the game button under it when the menu closes. Turned off, the source stops listening and
// forgets what it holds; turned back on, it starts from the buttons' current state.
void GuardInput(bool open) {
  if (!open) {
    if (g_inputOff.empty()) return;
    for (auto it = g_inputOff.rbegin(); it != g_inputOff.rend(); ++it) {  // the source before its module
      if (MonoObject* o = Held(*it)) {
        bool on = true;
        void* args[] = {&on};
        Invoke(A.setEnabled, o, args);  // an object destroyed meanwhile throws; Invoke catches it
      }
      Drop(*it);
    }
    g_inputOff.clear();
    return;
  }
  if (!A.esCurrent || !A.getComponent || !A.inputModule || !A.getEnabled || !A.setEnabled) return;
  MonoObject* es = CallObj(A.esCurrent, nullptr);
  void* typeArgs[] = {TypeOf(A.inputModule)};
  MonoObject* module = es && typeArgs[0] ? CallObj(A.getComponent, es, typeArgs) : nullptr;
  if (!module) return;
  TurnOff(module);
  TurnOff(CallObj(A.inputOverride, module));
}

// While the menu is open the game's UI doesn't get clicks meant for the menu. Tick() still runs.
void hkEventSystemUpdate(void* self) {
  Tick();
  const bool open = MenuOpen();
  if (g_ready) GuardInput(open);
  if (!open) oEventSystemUpdate(self);
}
// The game's time system: a second tick source, for screens without an EventSystem.
void hkTimeUpdate(void* self) {
  Tick();
  if (g_ready && !MenuOpen()) GuardInput(false);  // turns the UI's input back on even if no EventSystem runs
  oTimeUpdate(self);
}
// Rhythm game damage goes through NoteController.ChangeHP(data, -amount).
void hkChangeHp(void* data, int32_t value) {
  if (value < 0 && On(F_NoDamage)) {
    EditSnapshot([](Snapshot& s) { ++s.count[F_NoDamage]; });
    return;
  }
  oChangeHp(data, value);
}
// Backup for damage that skips ChangeHP: refill HP instead of failing the song.
void hkCheckFail() {
  if (On(F_NoDamage) && A.rhythm && A.rhythmData && A.rdHp >= 0 && A.rdDefaultHp >= 0) {
    if (MonoObject* data = StaticObj(A.rhythm, A.rhythmData)) {
      int& hp = Field<int>(data, A.rdHp);
      if (hp <= 0) hp = std::max(1, Field<int>(data, A.rdDefaultHp));
      return;
    }
  }
  oCheckFail();
}
// Visual-novel input (click / Space / Enter to continue): ignored while the menu is open, so menu
// clicks don't advance the dialogue. Releases still go through so nothing stays held down.
void hkSetInput(void* self, float value) {
  if (value > 0.f && MenuOpen()) return;
  oSetInput(self, value);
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
  tick |= HookMethod(FindMethod(FindClass("Vortex.Unity.AppSystem.System.TimeSystem", "TimeController"), "Update", 0),
                     reinterpret_cast<void*>(&hkTimeUpdate), oTimeUpdate, "TimeController.Update");

  bool damage = HookMethod(FindMethod(FindClass("RhythmGame.Controllers", "NoteController"), "ChangeHP", 2),
                           reinterpret_cast<void*>(&hkChangeHp), oChangeHp, "NoteController.ChangeHP");
  damage |= HookMethod(FindMethod(A.rhythm, "CheckFailConditions", 0), reinterpret_cast<void*>(&hkCheckFail),
                       oCheckFail, "RhythmGameController.CheckFailConditions");
  if (!damage) LOG("no damage: hooks missing, falling back to refilling HP");

  HookMethod(FindMethod(FindClass("Naninovel", "InputSampler"), "SetInputValue", 1),
             reinterpret_cast<void*>(&hkSetInput), oSetInput, "Naninovel.InputSampler.SetInputValue");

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
