// Game features. Everything here runs on Unity's main thread (from the hooks installed in Setup),
// so calling into the game is safe. Each feature checks its own classes and is skipped if any are missing.
#include "game.h"

#include <MinHook.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <unordered_map>

#include "il2cpp.h"
#include "state.h"

namespace fs = std::filesystem;
using namespace il2cpp;

namespace mod::game {
namespace {

// ---------------------------------------------------------------------------------------------
// Resolved game API
// ---------------------------------------------------------------------------------------------
struct GameApi {
  // Unity
  int cachedPtr = -1;
  const MethodInfo* findByType = nullptr;  // Object.FindObjectsByType(Type, FindObjectsSortMode)
  const MethodInfo* findOfType = nullptr;  // Object.FindObjectsOfType(Type)
  const MethodInfo* findAll = nullptr;     // Resources.FindObjectsOfTypeAll(Type)
  const MethodInfo* getName = nullptr;
  const MethodInfo* getComponent = nullptr;  // Component.GetComponent(Type)
  const MethodInfo *getFps = nullptr, *setFps = nullptr, *getVsync = nullptr, *setVsync = nullptr;
  const MethodInfo *getLock = nullptr, *setLock = nullptr, *getVisible = nullptr, *setVisible = nullptr;
  const MethodInfo* dataPath = nullptr;
  const MethodInfo* gfxDevice = nullptr;  // SystemInfo.get_graphicsDeviceType

  // Sanity
  FieldInfo* sanityInstance = nullptr;
  int remainingSanity = -1;
  const MethodInfo* setSanity = nullptr;

  // Arcade resources (energy / psych / corruption)
  Il2CppClass* resources = nullptr;
  const MethodInfo *getEnergy = nullptr, *setEnergy = nullptr, *getPsych = nullptr, *setPsych = nullptr;
  const MethodInfo *getCorruption = nullptr, *setCorruption = nullptr;
  const MethodInfo *getNoise = nullptr, *setNoise = nullptr;
  const MethodInfo *fuseBroken = nullptr, *fuseFixed = nullptr, *switchFuseBreaking = nullptr;
  int allowFuseBreaking = -1;

  // Microgames (hazards, fuse boxes, bombs, arcade machines)
  FieldInfo* microgames = nullptr;
  const MethodInfo *mgActive = nullptr, *mgType = nullptr, *mgEnd = nullptr;
  Il2CppClass* bombMicrogame = nullptr;
  const MethodInfo* bombResult = nullptr;
  Il2CppClass* jailbreak = nullptr;
  const MethodInfo* jailbreakWon = nullptr;
  std::unordered_map<int, Feature> mgFeature;

  // Security office microwave
  Il2CppClass* microwave = nullptr;
  int mwUses = -1;

  // Nightclub customer patience and staff excitement
  int custPatienceLeft = -1, custTotalPatience = -1;
  Il2CppClass* excitement = nullptr;
  const MethodInfo *exGet = nullptr, *exSet = nullptr;

  // Player input (skipped while the menu is open)
  const MethodInfo* rwControllers = nullptr;  // Rewired.ReInput.get_controllers

  // Minigames (attacks)
  Il2CppClass* minigame = nullptr;
  int mnActive = -1;
  const MethodInfo *mnType = nullptr, *mnEnd = nullptr;
  std::unordered_map<int, Feature> mnFeature;

  // Plushie bomb
  const MethodInfo *bombInstance = nullptr, *bombActive = nullptr, *bombDisarm = nullptr;

  // Security office doors and characters
  const MethodInfo *leftDoor = nullptr, *rightDoor = nullptr, *doorOpen = nullptr, *doorSetOpen = nullptr;
  Il2CppClass* advDoor = nullptr;
  const MethodInfo* doorBlocked = nullptr;
  Il2CppClass* soChar = nullptr;
  int soCharPos = -1;
  int posLeft[2] = {-1, -1}, posRight[2] = {-1, -1};
  bool posFlags = false;

  // Nightclub rooms, customers and characters
  FieldInfo* rooms = nullptr;
  const MethodInfo *roomDirty = nullptr, *roomClean = nullptr, *roomBroken = nullptr, *roomPowerFixed = nullptr;
  const MethodInfo *roomReady = nullptr, *roomInUse = nullptr, *roomHacked = nullptr, *roomDestroyed = nullptr;
  const MethodInfo *roomPosition = nullptr, *roomAssignCustomer = nullptr, *roomAssignCharacter = nullptr;
  const MethodInfo *roomBoth = nullptr, *roomActivate = nullptr;
  int roomCustomer = -1, roomCharExt = -1;
  Il2CppClass* customer = nullptr;
  const MethodInfo *custActive = nullptr, *custRoom = nullptr, *custPref = nullptr, *custAllow = nullptr,
                   *custPatience = nullptr;
  int custBusy = -1;
  Il2CppClass* charExt = nullptr;
  const MethodInfo *extCanAssign = nullptr, *extAssigned = nullptr, *extBusy = nullptr;
  Il2CppClass* charCtrl = nullptr;
  const MethodInfo *charGet = nullptr, *charCompatible = nullptr;

  // Level info
  Il2CppClass* levelMgr = nullptr;
  const MethodInfo *lvlLevel = nullptr, *lvlConfig = nullptr, *lvlRunning = nullptr;
  std::vector<std::pair<std::string, int>> levelNames;
  Il2CppClass* levelConfig = nullptr;
  int cfgNumber = -1, cfgSpecial = -1, cfgUseSpecial = -1, cfgGroup = -1, cfgGuid = -1, cfgAlways = -1, cfgHidden = -1;
  const MethodInfo* cfgCustom = nullptr;
  Il2CppClass* timeMgr = nullptr;
  int tmElapsed = -1, tmDuration = -1, tmRunning = -1;
  const MethodInfo *tmHour = nullptr, *tmTotalHours = nullptr, *tmNextHour = nullptr;

  // Save data
  const MethodInfo *unlockLevel = nullptr, *unlockDate = nullptr, *unlockMedia = nullptr, *addItem = nullptr;
  const MethodInfo *isLevelUnlocked = nullptr, *isLevelCompleted = nullptr, *isDateUnlocked = nullptr;
  const MethodInfo *isMediaUnlocked = nullptr, *isItemUnlocked = nullptr, *getSave = nullptr, *saveState = nullptr;
  FieldInfo *configPath = nullptr, *legacyPath = nullptr;
  int ssUnlockedLevels = -1, ssCompletedLevels = -1, ssScores = -1;
  Il2CppClass* dateConfig = nullptr;
  int dateGuid = -1;
  Il2CppClass* unlockable = nullptr;
  int unlockableGuid = -1;
  Il2CppClass* itemData = nullptr;
  int itemGuid = -1, itemType = -1, plushieType = -1;
};
GameApi A;

// ---------------------------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------------------------
bool Alive(Il2CppObject* o) { return o && (A.cachedPtr < 0 || Field<void*>(o, A.cachedPtr) != nullptr); }

// o may be null for static methods; callers check Alive() before instance calls.
bool CallBool(const MethodInfo* m, Il2CppObject* o) { return m && InvokeValue<bool>(m, o); }
int CallInt(const MethodInfo* m, Il2CppObject* o) { return m ? InvokeValue<int>(m, o) : 0; }
float CallFloat(const MethodInfo* m, Il2CppObject* o) { return m ? InvokeValue<float>(m, o) : 0.f; }
Il2CppObject* CallObj(const MethodInfo* m, Il2CppObject* o, void** args = nullptr) { return m ? Invoke(m, o, args) : nullptr; }
void CallVoid(const MethodInfo* m, Il2CppObject* o, void** args = nullptr) {
  if (m) Invoke(m, o, args);
}

std::vector<Il2CppObject*> ArrayToVector(Il2CppArray* arr) {
  std::vector<Il2CppObject*> out;
  const uintptr_t n = ArrayLength(arr);
  Il2CppObject** data = n ? ArrayData<Il2CppObject*>(arr) : nullptr;
  for (uintptr_t i = 0; i < n; ++i)
    if (Alive(data[i])) out.push_back(data[i]);
  return out;
}

// Scene objects (MonoBehaviours) of a class, including subclasses.
std::vector<Il2CppObject*> FindObjects(Il2CppClass* k) {
  if (!k) return {};
  Il2CppObject* type = TypeOf(k);
  Il2CppArray* arr = nullptr;
  if (A.findByType) {
    int sortNone = 0;
    void* args[] = {type, &sortNone};
    arr = reinterpret_cast<Il2CppArray*>(Invoke(A.findByType, nullptr, args));
  } else if (A.findOfType) {
    void* args[] = {type};
    arr = reinterpret_cast<Il2CppArray*>(Invoke(A.findOfType, nullptr, args));
  }
  return ArrayToVector(arr);
}

// Loaded assets (ScriptableObjects) of a class, including ones not in the scene.
std::vector<Il2CppObject*> FindAssets(Il2CppClass* k) {
  if (!k || !A.findAll) return {};
  void* args[] = {TypeOf(k)};
  return ArrayToVector(reinterpret_cast<Il2CppArray*>(Invoke(A.findAll, nullptr, args)));
}

std::string NameOf(Il2CppObject* o) {
  return A.getName && o ? ToUtf8(reinterpret_cast<Il2CppString*>(Invoke(A.getName, o, nullptr))) : std::string();
}

std::string StringField(Il2CppObject* o, int off) { return o && off >= 0 ? ToUtf8(Field<Il2CppString*>(o, off)) : ""; }

std::string Pretty(std::string s) {
  std::replace(s.begin(), s.end(), '_', ' ');
  return s;
}

// Values like sanity may be 0-1 or 0-100. Pick the full value from the highest one seen.
float FullValue(float peak) {
  if (peak <= 1.0001f) return 1.f;
  if (peak <= 100.f) return 100.f;
  return peak;
}

void Count(Feature f) {
  EditSnapshot([f](Snapshot& s) { ++s.count[f]; });
}
bool On(Feature f) { return g_settings.on[f].load(std::memory_order_relaxed); }

// Remembers when an object first needed handling, so we act after a short, human-looking delay
// (and never in the same frame the game started something).
struct Debounce {
  std::unordered_map<Il2CppObject*, double> seen;
  bool Ready(Il2CppObject* o, double now, double delay) {
    auto it = seen.find(o);
    if (it == seen.end()) {
      seen[o] = now;
      return false;
    }
    return now - it->second >= delay;
  }
  void Hold(Il2CppObject* o, double until) { seen[o] = until; }
  void Forget(Il2CppObject* o) { seen.erase(o); }
  void Prune(double now) {
    for (auto it = seen.begin(); it != seen.end();)
      it = now - it->second > 30.0 ? seen.erase(it) : std::next(it);
  }
};

// ---------------------------------------------------------------------------------------------
// Resolution
// ---------------------------------------------------------------------------------------------
int Off(Il2CppClass* k, const char* field) { return FieldOffset(FindField(k, field)); }

void Need(bool ok, std::initializer_list<Feature> features, const char* what) {
  if (ok) return;
  LOG("missing: %s", what);
  EditSnapshot([&](Snapshot& s) {
    for (Feature f : features) s.avail[f] = Avail::Missing;
  });
}

void Resolve() {
  Il2CppClass* uobject = FindClass("UnityEngine", "Object");
  A.cachedPtr = Off(uobject, "m_CachedPtr");
  A.findByType = FindMethod(uobject, "FindObjectsByType", 2);
  if (!A.findByType) A.findOfType = FindMethodArg0(uobject, "FindObjectsOfType", 1, "System.Type");
  A.findAll = FindMethodArg0(FindClass("UnityEngine", "Resources"), "FindObjectsOfTypeAll", 1, "System.Type");
  A.getName = FindMethod(uobject, "get_name", 0);
  A.getComponent = FindMethodArg0(FindClass("UnityEngine", "Component"), "GetComponent", 1, "System.Type");
  Il2CppClass* app = FindClass("UnityEngine", "Application");
  A.getFps = FindMethod(app, "get_targetFrameRate", 0);
  A.setFps = FindMethod(app, "set_targetFrameRate", 1);
  A.dataPath = FindMethod(app, "get_persistentDataPath", 0);
  Il2CppClass* quality = FindClass("UnityEngine", "QualitySettings");
  A.getVsync = FindMethod(quality, "get_vSyncCount", 0);
  A.setVsync = FindMethod(quality, "set_vSyncCount", 1);
  Il2CppClass* cursor = FindClass("UnityEngine", "Cursor");
  A.getLock = FindMethod(cursor, "get_lockState", 0);
  A.setLock = FindMethod(cursor, "set_lockState", 1);
  A.getVisible = FindMethod(cursor, "get_visible", 0);
  A.setVisible = FindMethod(cursor, "set_visible", 1);
  A.gfxDevice = FindMethod(FindClass("UnityEngine", "SystemInfo"), "get_graphicsDeviceType", 0);
  LOG("unity: cachedPtr=%d findByType=%d findAll=%d getComponent=%d fps=%d cursor=%d graphics=%d", A.cachedPtr,
      !!A.findByType, !!A.findAll, !!A.getComponent, A.setFps && A.setVsync, A.setLock && A.setVisible, !!A.gfxDevice);
  Need((A.findByType || A.findOfType) && A.cachedPtr >= 0,
       {F_AutoThreats, F_AutoDoors, F_InfEnergy, F_InfPsych, F_AntiCorruption, F_SmartAssign, F_GameInfo,
        F_UnlimitedMicrowave, F_InfPatience, F_CalmStaff, F_NoNoise, F_ArcadeFuses},
       "Object.FindObjectsByType");
  Need(A.setFps && A.setVsync, {F_FpsUnlock}, "Application.targetFrameRate");

  // Sanity
  Il2CppClass* sanity = FindClass("MonsterBox.Runtime.Gameplay.Sanity", "SanityManager");
  A.sanityInstance = FindField(sanity, "Instance");
  A.remainingSanity = Off(sanity, "_remainingSanity");
  A.setSanity = FindMethod(sanity, "SetSanity", 1);
  Need(A.sanityInstance && A.remainingSanity >= 0 && A.setSanity, {F_InfSanity}, "SanityManager");

  // Arcade resources
  A.resources = FindClass("MonsterBox.Runtime.Gameplay.Arcade.Level", "ArcadeResourceManager");
  A.getEnergy = FindMethod(A.resources, "get_Energy", 0);
  A.setEnergy = FindMethod(A.resources, "SetEnergy", 1);
  A.getPsych = FindMethod(A.resources, "get_Psych", 0);
  A.setPsych = FindMethod(A.resources, "SetPsych", 1);
  A.getCorruption = FindMethod(A.resources, "get_Corruption", 0);
  A.setCorruption = FindMethod(A.resources, "SetCorruption", 1);
  A.getNoise = FindMethod(A.resources, "get_Noise", 0);
  A.setNoise = FindMethod(A.resources, "set_Noise", 1);
  A.fuseBroken = FindMethod(A.resources, "get_FuseBroken", 0);
  A.fuseFixed = FindMethod(A.resources, "OnFuseBoxFixed", 0);
  A.switchFuseBreaking = FindMethod(A.resources, "SwitchFuseBreaking", 1);
  A.allowFuseBreaking = Off(A.resources, "_allowFuseBreaking");
  Need(A.getEnergy && A.setEnergy, {F_InfEnergy}, "ArcadeResourceManager energy");
  Need(A.getPsych && A.setPsych, {F_InfPsych}, "ArcadeResourceManager psych");
  Need(A.getCorruption && A.setCorruption, {F_AntiCorruption}, "ArcadeResourceManager corruption");
  Need(A.getNoise && A.setNoise, {F_NoNoise}, "ArcadeResourceManager noise");

  // Microgames. The enum prefix says the mode: SO_ Security Office, NC_ Nightclub, A_ Arcade.
  Il2CppClass* mg = FindClass("MonsterBox.Runtime.Gameplay.Microgames", "MicrogameBase");
  A.microgames = FindField(mg, "Microgames");
  A.mgActive = FindMethod(mg, "get_IsActive", 0);
  A.mgType = FindMethod(mg, "get_Microgame", 0);
  A.mgEnd = FindMethod(mg, "EndMicrogame", 1);
  A.bombMicrogame = FindClass("MonsterBox.Runtime.Gameplay.Arcade.Microgames.Bomb", "BombMicrogame");
  A.bombResult = FindMethod(A.bombMicrogame, "OnGameResult", 1);
  A.jailbreak = FindClass("MonsterBox.Runtime.Gameplay.Nightclub.Microgames.Jailbreak", "JailbreakMicrogame");
  A.jailbreakWon = FindMethod(A.jailbreak, "OnGameWon", 0);
  std::vector<std::pair<std::string, int>> values;
  EnumValues(FindClass("MonsterBox.Runtime.Gameplay.Enums", "Microgame"), values);
  for (auto& [name, v] : values) {
    const bool arcade = name.rfind("A_", 0) == 0;
    if (name.rfind("SO_", 0) == 0) A.mgFeature[v] = F_AutoHazards;
    else if (name.find("FuseBox") != std::string::npos) A.mgFeature[v] = arcade ? F_ArcadeFuses : F_AutoFuse;
    else if (name.find("Jailbreak") != std::string::npos) A.mgFeature[v] = F_AutoBomb;
    else if (arcade && name.find("Bomb") != std::string::npos) A.mgFeature[v] = F_ArcadeBomb;
    else A.mgFeature[v] = F_AutoMinigames;  // the arcade machines
    LOG("microgame %s -> feature %d", name.c_str(), static_cast<int>(A.mgFeature[v]));
  }
  const bool mgOk = A.microgames && A.mgActive && A.mgType && A.mgEnd && !values.empty();
  Need(mgOk, {F_AutoHazards, F_AutoFuse, F_AutoBomb, F_AutoMinigames}, "MicrogameBase");

  // Minigames (attacks)
  A.minigame = FindClass("MonsterBox.Runtime.Gameplay.Minigames", "MinigameBase");
  A.mnActive = Off(A.minigame, "Active");
  A.mnType = FindMethod(A.minigame, "get_Minigame", 0);
  A.mnEnd = FindMethod(A.minigame, "EndMinigame", 1);
  EnumValues(FindClass("MonsterBox.Runtime.Gameplay.Enums", "Minigame"), values);
  for (auto& [name, v] : values) A.mnFeature[v] = name.rfind("SO_", 0) == 0 ? F_AutoThreats : F_ArcadeAttacks;
  const bool mnOk = A.minigame && A.mnActive >= 0 && A.mnType && A.mnEnd && !values.empty();
  Need(mnOk, {F_AutoThreats, F_ArcadeAttacks}, "MinigameBase");

  // Arcade fuses and bombs
  Need(mgOk || (A.fuseBroken && A.fuseFixed) || (A.switchFuseBreaking && A.allowFuseBreaking >= 0), {F_ArcadeFuses},
       "ArcadeResourceManager fuses");
  Il2CppClass* plushBomb = FindClass("MonsterBox.Runtime.Gameplay.Interactables", "PlushieBomb");
  A.bombInstance = FindMethod(plushBomb, "get_Instance", 0);
  A.bombActive = FindMethod(plushBomb, "get_BombActive", 0);
  A.bombDisarm = FindMethod(plushBomb, "Disarm", 0);
  Need((A.bombInstance && A.bombActive && A.bombDisarm) || (mgOk && A.bombResult), {F_ArcadeBomb}, "PlushieBomb");

  // Security office microwave
  A.microwave = FindClass("MonsterBox.Runtime.Gameplay.SecurityOffice.Interactables", "Microwave");
  A.mwUses = Off(A.microwave, "_uses");
  Need(A.microwave && A.mwUses >= 0, {F_UnlimitedMicrowave}, "Microwave");

  // Player input
  A.rwControllers = FindMethod(FindClass("Rewired", "ReInput"), "get_controllers", 0);
  LOG("input: Rewired controllers %s", A.rwControllers ? "found" : "not found");

  // Doors
  Il2CppClass* soDoor = FindClass("MonsterBox.Runtime.Gameplay.SecurityOffice.Interactables", "SecurityOfficeSecurityDoor");
  A.leftDoor = FindMethod(soDoor, "get_LeftDoor", 0);
  A.rightDoor = FindMethod(soDoor, "get_RightDoor", 0);
  A.doorOpen = FindMethod(soDoor, "get_DoorOpen", 0);
  A.doorSetOpen = FindMethod(soDoor, "SetOpenState", 1);
  A.advDoor = FindClass("MonsterBox.Runtime.Gameplay.Interactables", "AdvancedSecurityDoorBase");
  A.doorBlocked = FindMethod(A.advDoor, "get_Blocked", 0);
  A.soChar = FindClass("MonsterBox.Runtime.Gameplay.SecurityOffice.Character", "SecurityOfficeCharacterController");
  A.soCharPos = Off(A.soChar, "currentPosition");
  Il2CppClass* soPos = FindClass("MonsterBox.Runtime.Gameplay.SecurityOffice.Enums", "SecurityOfficePositions");
  EnumValues(soPos, values);
  int nonPow2 = 0;
  for (auto& [name, v] : values) {
    if (v != 0 && (v & (v - 1)) != 0) ++nonPow2;
    if (name == "HallwayLeft") A.posLeft[0] = v;
    if (name == "WindowLeft") A.posLeft[1] = v;
    if (name == "HallwayRight") A.posRight[0] = v;
    if (name == "WindowRight") A.posRight[1] = v;
  }
  A.posFlags = values.size() > 4 && nonPow2 == 0 && A.posLeft[0] > 0;
  LOG("security office positions: %zu values, flags=%d", values.size(), A.posFlags);
  Need(A.leftDoor && A.rightDoor && A.doorOpen && A.doorSetOpen && A.soCharPos >= 0 && A.posLeft[0] >= 0 &&
           A.posRight[0] >= 0,
       {F_AutoDoors}, "SecurityOfficeSecurityDoor");

  // Rooms
  Il2CppClass* room = FindClass("MonsterBox.Runtime.Gameplay.Room", "RoomController");
  A.rooms = FindField(room, "Rooms");
  A.roomDirty = FindMethod(room, "get_IsDirty", 0);
  A.roomClean = FindMethod(room, "CleanRoom", 1);
  A.roomBroken = FindMethod(room, "get_IsBroken", 0);
  A.roomPowerFixed = FindMethod(room, "OnPowerFixed", 0);
  A.roomReady = FindMethod(room, "get_IsReady", 0);
  A.roomInUse = FindMethod(room, "get_InUse", 0);
  A.roomHacked = FindMethod(room, "get_IsHacked", 0);
  A.roomDestroyed = FindMethod(room, "get_IsDestroyed", 0);
  A.roomPosition = FindMethod(room, "get_Position", 0);
  A.roomAssignCustomer = FindMethod(room, "TryAssignCustomer", 1);
  A.roomAssignCharacter = FindMethod(room, "TryAssignCharacter", 1);
  A.roomBoth = FindMethod(room, "get_BothAssigned", 0);
  A.roomActivate = FindMethod(room, "ActivateRoom", 0);
  A.roomCustomer = Off(room, "_customer");
  A.roomCharExt = Off(room, "_characterExt");
  Need(A.rooms && A.roomDirty && A.roomClean, {F_AutoClean}, "RoomController cleaning");
  Need((A.rooms && A.roomBroken && A.roomPowerFixed) || mgOk, {F_AutoFuse}, "RoomController power");

  // Customers and characters
  A.customer = FindClass("MonsterBox.Runtime.Gameplay.Customer", "CustomerControllerBase");
  A.custActive = FindMethod(A.customer, "get_IsActive", 0);
  A.custRoom = FindMethod(A.customer, "get_AssignedRoom", 0);
  A.custPref = FindMethod(A.customer, "get_CharacterPreference", 0);
  A.custAllow = FindMethod(A.customer, "AllowAssignment", 2);
  A.custPatience = FindMethod(A.customer, "get_PatiencePercentage", 0);
  A.custBusy = Off(A.customer, "IsBusy");
  A.charExt = FindClass("MonsterBox.Runtime.Gameplay.Character.Extensions", "CharacterRoomExtension");
  A.extCanAssign = FindMethod(A.charExt, "get_CanAssign", 0);
  A.extAssigned = FindMethod(A.charExt, "get_IsAssigned", 0);
  A.extBusy = FindMethod(A.charExt, "get_IsBusy", 0);
  A.charCtrl = FindClass("MonsterBox.Runtime.Gameplay.Character", "CharacterControllerBase");
  A.charGet = FindMethod(A.charCtrl, "get_Character", 0);
  A.charCompatible = FindMethod(A.charCtrl, "IsCompatibleWith", 1);
  Need(A.rooms && A.roomAssignCustomer && A.roomAssignCharacter && A.roomReady && A.roomPosition && A.custActive &&
           A.custRoom && A.custPref && A.custAllow && A.custBusy >= 0 && A.extCanAssign && A.extAssigned &&
           A.charGet && A.getComponent,
       {F_SmartAssign}, "customer assignment");
  A.custPatienceLeft = Off(A.customer, "_patience");
  A.custTotalPatience = Off(A.customer, "TotalPatience");
  Need(A.custActive && A.custPatienceLeft >= 0 && A.custTotalPatience >= 0, {F_InfPatience}, "customer patience");
  A.excitement = FindClass("MonsterBox.Runtime.Gameplay.Character.Extensions", "CharacterExcitementExtension");
  A.exGet = FindMethod(A.excitement, "get_Excitement", 0);
  A.exSet = FindMethod(A.excitement, "SetExcitement", 1);
  Need(A.exGet && A.exSet, {F_CalmStaff}, "CharacterExcitementExtension");

  // Level info
  A.levelMgr = FindClass("MonsterBox.Runtime.Gameplay.Level", "LevelManagerBase");
  A.lvlLevel = FindMethod(A.levelMgr, "get_Level", 0);
  A.lvlConfig = FindMethod(A.levelMgr, "get_LevelConfig", 0);
  A.lvlRunning = FindMethod(A.levelMgr, "get_Running", 0);
  EnumValues(FindClass("MonsterBox.Runtime.Gameplay.Enums", "Level"), A.levelNames);
  A.levelConfig = FindClass("MonsterBox.Runtime.Gameplay.Level.Scriptables", "LevelConfigBase");
  A.cfgNumber = Off(A.levelConfig, "levelNumber");
  A.cfgSpecial = Off(A.levelConfig, "specialLevelName");
  A.cfgUseSpecial = Off(A.levelConfig, "useSpecialLevelName");
  A.cfgGroup = Off(A.levelConfig, "levelGroupConfig");
  A.cfgGuid = Off(A.levelConfig, "guid");
  A.cfgAlways = Off(A.levelConfig, "alwaysAvailable");
  A.cfgHidden = Off(A.levelConfig, "hideLevel");
  A.cfgCustom = FindMethod(A.levelConfig, "get_CustomLevel", 0);
  A.timeMgr = FindClass("MonsterBox.Runtime.Gameplay.Level", "LevelTimeManager");
  A.tmElapsed = Off(A.timeMgr, "elapsedTime");
  A.tmDuration = Off(A.timeMgr, "levelDuration");
  A.tmRunning = Off(A.timeMgr, "_running");
  A.tmHour = FindMethod(A.timeMgr, "get_CurrentHour", 0);
  A.tmTotalHours = FindMethod(A.timeMgr, "get_TotalHours", 0);
  A.tmNextHour = FindMethod(A.timeMgr, "OnJumpToNextHour", 0);
  Need(A.levelMgr && A.lvlLevel && A.lvlConfig, {F_GameInfo}, "LevelManagerBase");
  if (!A.tmNextHour) LOG("missing: LevelTimeManager.OnJumpToNextHour (Skip 1 hour)");

  // Save data
  Il2CppClass* helper = FindClass("MonsterBox.Core.Saving", "SaveHelper");
  A.unlockLevel = FindMethodArg0(helper, "UnlockLevel", 1, "System.String");
  A.unlockDate = FindMethodArg0(helper, "UnlockDate", 1, "System.String");
  A.unlockMedia = FindMethodArg0(helper, "UnlockMedia", 1, "System.String");
  A.addItem = FindMethodArg0(helper, "AddItem", 1, "System.String");
  A.isLevelUnlocked = FindMethod(helper, "IsLevelUnlocked", 1);
  A.isLevelCompleted = FindMethod(helper, "IsLevelCompleted", 1);
  A.isDateUnlocked = FindMethod(helper, "IsDateUnlocked", 1);
  A.isMediaUnlocked = FindMethodArg0(helper, "IsMediaUnlocked", 1, "System.String");
  A.isItemUnlocked = FindMethod(helper, "IsItemUnlocked", 1);
  A.getSave = FindMethod(helper, "get_Save", 0);
  Il2CppClass* manager = FindClass("MonsterBox.Core.Saving", "SaveManager");
  A.saveState = FindMethod(manager, "SaveSaveState", 0);
  A.configPath = FindField(manager, "ConfigPath");
  A.legacyPath = FindField(manager, "LegacySavePath");
  Il2CppClass* saveState = FindClass("MonsterBox.Core.Saving.Data", "SaveState");
  A.ssUnlockedLevels = Off(saveState, "UnlockedLevels");
  A.ssCompletedLevels = Off(saveState, "CompletedLevels");
  A.ssScores = Off(saveState, "Scores");
  A.dateConfig = FindClass("MonsterBox.Runtime.Dating.Scriptables", "DateConfig");
  A.dateGuid = Off(A.dateConfig, "guid");
  A.unlockable = FindClass("MonsterBox.Core.Media.Scriptables", "UnlockableData");
  A.unlockableGuid = Off(A.unlockable, "guid");
  A.itemData = FindClass("MonsterBox.Runtime.Title.Scriptables", "ItemData");
  A.itemGuid = Off(A.itemData, "guid");
  A.itemType = Off(A.itemData, "itemType");
  A.plushieType = EnumValue(FindClass("MonsterBox.Runtime.Title.Scriptables", "ItemType"), "Plushie");
  LOG("save: static=%d/%d dataPath=%d", A.unlockLevel && IsStatic(A.unlockLevel), A.saveState && IsStatic(A.saveState),
      !!A.dataPath);
  const bool saveOk = A.saveState && A.findAll && A.dataPath;
  Need(saveOk && A.unlockDate && A.isDateUnlocked && A.dateConfig && A.dateGuid >= 0, {F_DatingUnlock}, "DateConfig");
  Need(saveOk && A.unlockLevel && A.isLevelUnlocked && A.levelConfig && A.cfgGuid >= 0, {F_LevelUnlock},
       "LevelConfigBase");
  Need(saveOk && A.getSave && A.ssUnlockedLevels >= 0 && A.levelConfig && A.cfgGuid >= 0, {F_LevelReset},
       "SaveState levels");
  Need(saveOk && A.unlockMedia && A.unlockable && A.unlockableGuid >= 0, {F_MediaUnlock}, "UnlockableData");
}

// ---------------------------------------------------------------------------------------------
// Save actions
// ---------------------------------------------------------------------------------------------
bool g_backedUp = false;

// Copies the game's save folder before the first change this session.
bool BackupSave() {
  if (g_backedUp) return true;
  const std::string root = ToUtf8(reinterpret_cast<Il2CppString*>(Invoke(A.dataPath, nullptr, nullptr)));
  if (root.empty()) return false;
  std::error_code ec;
  const fs::path src = fs::u8path(root);
  SYSTEMTIME st;
  GetLocalTime(&st);
  char stamp[32];
  snprintf(stamp, sizeof(stamp), "%04d%02d%02d-%02d%02d%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute,
           st.wSecond);
  const fs::path dst = src / "ModDeck-backups" / stamp;
  fs::create_directories(dst, ec);
  if (ec) {
    LOG("backup: can't create %s", dst.u8string().c_str());
    return false;
  }
  uintmax_t total = 0;
  int files = 0;
  auto copyOne = [&](const fs::path& from, const fs::path& to) {
    std::error_code e;
    const uintmax_t size = fs::file_size(from, e);
    if (e || size > 64ull * 1024 * 1024 || total + size > 256ull * 1024 * 1024) return;
    fs::create_directories(to.parent_path(), e);
    fs::copy_file(from, to, fs::copy_options::overwrite_existing, e);
    if (!e) {
      total += size;
      ++files;
    }
  };
  for (fs::recursive_directory_iterator it(src, fs::directory_options::skip_permission_denied, ec), end;
       !ec && it != end; it.increment(ec)) {
    if (it->is_directory() && (it->path().filename() == "ModDeck-backups" || it.depth() >= 2)) {
      it.disable_recursion_pending();
      continue;
    }
    if (it->is_regular_file()) copyOne(it->path(), dst / fs::relative(it->path(), src, ec));
  }
  // The save manager may keep files outside persistentDataPath.
  for (FieldInfo* f : {A.configPath, A.legacyPath}) {
    Il2CppString* s = nullptr;
    if (!StaticGet(f, &s) || !s) continue;
    const fs::path p = fs::u8path(ToUtf8(s));
    if (p.is_absolute() && fs::is_regular_file(p, ec)) copyOne(p, dst / "external" / p.filename());
  }
  LOG("backup: %d files (%llu KB) -> %s", files, static_cast<unsigned long long>(total / 1024), dst.u8string().c_str());
  g_backedUp = files > 0;
  return g_backedUp;
}

void PersistSave() { CallVoid(A.saveState, nullptr); }

bool StaticBool(const MethodInfo* m, Il2CppString* arg) {
  void* args[] = {arg};
  return m && InvokeValue<bool>(m, nullptr, args);
}
void StaticCall(const MethodInfo* m, void* arg) {
  void* args[] = {arg};
  if (m) Invoke(m, nullptr, args);
}

void RefreshLevels() {
  std::vector<LevelEntry> list;
  for (Il2CppObject* cfg : FindAssets(A.levelConfig)) {
    if (A.cfgCustom && CallBool(A.cfgCustom, cfg)) continue;
    LevelEntry e;
    e.guid = StringField(cfg, A.cfgGuid);
    if (e.guid.empty()) continue;
    if (A.cfgHidden >= 0 && Field<bool>(cfg, A.cfgHidden)) continue;
    const bool special = A.cfgUseSpecial >= 0 && Field<bool>(cfg, A.cfgUseSpecial);
    e.name = special ? StringField(cfg, A.cfgSpecial) : "";
    if (e.name.empty()) e.name = Pretty(NameOf(cfg));
    if (A.cfgGroup >= 0) e.group = Pretty(NameOf(Field<Il2CppObject*>(cfg, A.cfgGroup)));
    e.number = A.cfgNumber >= 0 ? Field<int>(cfg, A.cfgNumber) : 0;
    e.alwaysAvailable = A.cfgAlways >= 0 && Field<bool>(cfg, A.cfgAlways);
    Il2CppString* g = NewString(e.guid.c_str());
    e.unlocked = StaticBool(A.isLevelUnlocked, g);
    e.completed = A.isLevelCompleted && StaticBool(A.isLevelCompleted, g);
    list.push_back(std::move(e));
  }
  std::sort(list.begin(), list.end(), [](const LevelEntry& a, const LevelEntry& b) {
    return a.group != b.group ? a.group < b.group : a.number != b.number ? a.number < b.number : a.name < b.name;
  });
  LOG("levels: %zu found", list.size());
  EditSnapshot([&](Snapshot& s) { s.levels = std::move(list); });
}

void UnlockDates() {
  int n = 0;
  for (Il2CppObject* cfg : FindAssets(A.dateConfig)) {
    const std::string guid = StringField(cfg, A.dateGuid);
    if (guid.empty()) continue;
    Il2CppString* g = NewString(guid.c_str());
    if (StaticBool(A.isDateUnlocked, g)) continue;
    StaticCall(A.unlockDate, g);
    ++n;
  }
  PersistSave();
  Count(F_DatingUnlock);
  Toast(n ? "Unlocked " + std::to_string(n) + " Dating Sim entries." : "Every Dating Sim entry the game has loaded is already unlocked.");
}

void UnlockLevels() {
  int n = 0;
  for (Il2CppObject* cfg : FindAssets(A.levelConfig)) {
    if (A.cfgCustom && CallBool(A.cfgCustom, cfg)) continue;
    const std::string guid = StringField(cfg, A.cfgGuid);
    if (guid.empty()) continue;
    Il2CppString* g = NewString(guid.c_str());
    if (StaticBool(A.isLevelUnlocked, g)) continue;
    StaticCall(A.unlockLevel, g);
    ++n;
  }
  PersistSave();
  Count(F_LevelUnlock);
  RefreshLevels();
  Toast(n ? "Unlocked " + std::to_string(n) + " nights and boss levels." : "Every level the game has loaded is already unlocked.");
}

void UnlockMedia() {
  int media = 0, plushies = 0;
  for (Il2CppObject* data : FindAssets(A.unlockable)) {
    const std::string guid = StringField(data, A.unlockableGuid);
    if (guid.empty()) continue;
    Il2CppString* g = NewString(guid.c_str());
    if (A.isMediaUnlocked && StaticBool(A.isMediaUnlocked, g)) continue;
    StaticCall(A.unlockMedia, g);
    ++media;
  }
  if (A.itemData && A.addItem && A.itemGuid >= 0 && A.itemType >= 0 && A.plushieType >= 0) {
    for (Il2CppObject* item : FindAssets(A.itemData)) {
      if (Field<int>(item, A.itemType) != A.plushieType) continue;
      void* args[] = {item};
      if (A.isItemUnlocked && InvokeValue<bool>(A.isItemUnlocked, nullptr, args)) continue;
      const std::string guid = StringField(item, A.itemGuid);
      if (guid.empty()) continue;
      StaticCall(A.addItem, NewString(guid.c_str()));
      ++plushies;
    }
  }
  PersistSave();
  Count(F_MediaUnlock);
  Toast("Unlocked " + std::to_string(media) + " media entries and " + std::to_string(plushies) + " plushies.");
}

void RemoveFromCollection(Il2CppObject* collection, Il2CppString* key) {
  if (!collection) return;
  if (const MethodInfo* remove = FindMethod(ClassOf(collection), "Remove", 1)) {
    void* args[] = {key};
    Invoke(remove, collection, args);
  }
}

int ResetLevels(const std::string& onlyGuid) {
  Il2CppObject* save = Invoke(A.getSave, nullptr, nullptr);
  if (!save) return -1;
  int n = 0;
  for (const LevelEntry& e : GetSnapshot().levels) {
    if (!onlyGuid.empty() && e.guid != onlyGuid) continue;
    Il2CppString* g = NewString(e.guid.c_str());
    RemoveFromCollection(Field<Il2CppObject*>(save, A.ssUnlockedLevels), g);
    if (A.ssCompletedLevels >= 0) RemoveFromCollection(Field<Il2CppObject*>(save, A.ssCompletedLevels), g);
    if (A.ssScores >= 0) RemoveFromCollection(Field<Il2CppObject*>(save, A.ssScores), g);
    ++n;
  }
  PersistSave();
  Count(F_LevelReset);
  RefreshLevels();
  return n;
}

void SkipHour();

void RunAction(Action a, const std::string& arg) {
  if (a == Action::SkipHour) return SkipHour();
  const bool changesSave = a != Action::RefreshLevels;
  if (changesSave && !BackupSave()) {
    Toast("Couldn't back up your save first, so nothing was changed. See the log for details.");
    return;
  }
  switch (a) {
    case Action::UnlockDates: UnlockDates(); break;
    case Action::UnlockLevels: UnlockLevels(); break;
    case Action::UnlockMedia: UnlockMedia(); break;
    case Action::RefreshLevels: RefreshLevels(); break;
    case Action::SkipHour: break;
    case Action::ResetLevel: {
      if (A.levelConfig && GetSnapshot().levels.empty()) RefreshLevels();
      const int n = ResetLevels(arg);
      Toast(n > 0 ? "Level reset to locked." : "That level wasn't found.");
      break;
    }
    case Action::ResetAllLevels: {
      if (GetSnapshot().levels.empty()) RefreshLevels();
      const int n = ResetLevels({});
      Toast(n > 0 ? "Reset " + std::to_string(n) + " levels to locked." : "No levels were found to reset.");
      break;
    }
  }
}

// ---------------------------------------------------------------------------------------------
// Features
// ---------------------------------------------------------------------------------------------
struct Runtime {
  double lastFast = 0, lastSlow = 0, lastInfo = 0, lastScan = 0, lastFps = 0;
  // Cached scene objects (re-found every second, validated with Alive() before use).
  Il2CppObject* resources = nullptr;
  std::vector<Il2CppObject*> minigames, soChars, levelMgrs, timeMgrs, microwaves, customers, staff;
  // Infinite stats: highest value seen per instance.
  Il2CppObject* sanityOwner = nullptr;
  float sanityPeak = 0;
  Il2CppObject* resourceOwner = nullptr;
  float energyPeak = 0, psychPeak = 0;
  Debounce microgameWait, minigameWait, roomWait, brokenWait, bombWait, fuseWait;
  bool fuseBreakingWanted = false;  // the game had arcade fuse breaking on before we turned it off
  bool inputBlocked = false;
  bool rewiredWasEnabled[2] = {false, false};  // mouse, keyboard
  bool doorClosedByMod[2] = {false, false};
  bool fpsApplied = false;
  int savedFps = -1, savedVsync = 1;
  bool cursorSaved = false;
  int savedLock = 0;
  bool savedVisible = true;
  Il2CppObject* pendingActivate = nullptr;
  double pendingActivateAt = 0;
  int faults = 0;
  double pausedUntil = 0;
};
Runtime R;

void Scan(double now) {
  if (now - R.lastScan < 1.0) return;
  R.lastScan = now;
  if (A.resources && (A.getEnergy || A.getPsych || A.getCorruption)) {
    auto list = FindObjects(A.resources);
    R.resources = list.empty() ? nullptr : list.front();
  }
  R.minigames = A.minigame && A.mnActive >= 0 ? FindObjects(A.minigame) : std::vector<Il2CppObject*>{};
  R.soChars = On(F_AutoDoors) && A.soChar ? FindObjects(A.soChar) : std::vector<Il2CppObject*>{};
  R.levelMgrs = A.levelMgr ? FindObjects(A.levelMgr) : std::vector<Il2CppObject*>{};
  R.timeMgrs = A.timeMgr ? FindObjects(A.timeMgr) : std::vector<Il2CppObject*>{};
  R.microwaves = On(F_UnlimitedMicrowave) && A.mwUses >= 0 ? FindObjects(A.microwave) : std::vector<Il2CppObject*>{};
  R.customers = On(F_InfPatience) && A.custPatienceLeft >= 0 ? FindObjects(A.customer) : std::vector<Il2CppObject*>{};
  R.staff = On(F_CalmStaff) && A.exSet ? FindObjects(A.excitement) : std::vector<Il2CppObject*>{};
}

void SetAvail(Feature f, bool active) {
  EditSnapshot([&](Snapshot& s) {
    if (s.avail[f] != Avail::Missing) s.avail[f] = active ? Avail::Active : Avail::Idle;
  });
}

template <class T>
void InvokeWith(const MethodInfo* m, Il2CppObject* o, T value) {
  void* args[] = {&value};
  if (m) Invoke(m, o, args);
}

// Security Office: the microwave breaks after usageLimit uses. Keep its use count at zero.
void Microwave() {
  bool any = false;
  for (Il2CppObject* mw : R.microwaves) {
    if (!Alive(mw)) continue;
    any = true;
    int& uses = Field<int>(mw, A.mwUses);
    if (uses > 0) {
      uses = 0;
      Count(F_UnlimitedMicrowave);
    }
  }
  if (On(F_UnlimitedMicrowave)) SetAvail(F_UnlimitedMicrowave, any);
}

// Nightclub: waiting customers lose patience and leave when it runs out. Keep it full.
void Patience() {
  bool any = false;
  for (Il2CppObject* c : R.customers) {
    if (!Alive(c) || !CallBool(A.custActive, c)) continue;
    any = true;
    const float total = Field<float>(c, A.custTotalPatience);
    float& left = Field<float>(c, A.custPatienceLeft);
    if (total > 0.f && left < total) left = total;
  }
  if (On(F_InfPatience)) SetAvail(F_InfPatience, any);
}

// Nightclub: the girls' excitement rises over time and customers drain it. Excited girls stop working
// and walk to the "excited" spots, so keep it at zero.
void CalmStaff() {
  bool any = false;
  for (Il2CppObject* ext : R.staff) {
    if (!Alive(ext)) continue;
    any = true;
    if (CallFloat(A.exGet, ext) > 0.0005f) InvokeWith(A.exSet, ext, 0.f);
  }
  if (On(F_CalmStaff)) SetAvail(F_CalmStaff, any);
}

// Arcade fuses: stop the resource manager from breaking them, and fix one that is already broken.
void ArcadeFuses(double now, Il2CppObject* rm) {
  if (!rm) return;
  const bool on = On(F_ArcadeFuses);
  if (A.switchFuseBreaking && A.allowFuseBreaking >= 0) {
    const bool allowed = Field<bool>(rm, A.allowFuseBreaking);
    if (on && allowed) {
      R.fuseBreakingWanted = true;
      InvokeWith(A.switchFuseBreaking, rm, false);
      LOG("arcade fuse breaking turned off");
    } else if (!on && R.fuseBreakingWanted) {
      R.fuseBreakingWanted = false;
      if (!allowed) InvokeWith(A.switchFuseBreaking, rm, true);
      LOG("arcade fuse breaking restored");
    }
  }
  if (on && A.fuseBroken && A.fuseFixed && CallBool(A.fuseBroken, rm)) {
    // The fuse-box microgame handler gets the first chance; this is the fallback.
    if (R.fuseWait.Ready(rm, now, 1.5)) {
      CallVoid(A.fuseFixed, rm);
      R.fuseWait.Hold(rm, now + 2.0);
      Count(F_ArcadeFuses);
      LOG("arcade fuse fixed");
    }
  } else {
    R.fuseWait.Forget(rm);
  }
}

// While the menu is open, the game's own mouse and keyboard (Rewired) are switched off so clicks and
// key presses only reach the menu. They're restored exactly as they were when it closes.
void BlockInput() {
  const bool open = g_menuOpen.load();
  if (open == R.inputBlocked) return;
  R.inputBlocked = open;
  if (!A.rwControllers) return;
  Il2CppObject* helper = Invoke(A.rwControllers, nullptr, nullptr);
  if (!helper) return;
  const char* getters[2] = {"get_Mouse", "get_Keyboard"};
  for (int i = 0; i < 2; ++i) {
    const MethodInfo* get = FindMethod(ClassOf(helper), getters[i], 0);
    Il2CppObject* device = get ? Invoke(get, helper, nullptr) : nullptr;
    if (!device) continue;
    const MethodInfo* getEnabled = FindMethod(ClassOf(device), "get_enabled", 0);
    const MethodInfo* setEnabled = FindMethod(ClassOf(device), "set_enabled", 1);
    if (!getEnabled || !setEnabled) continue;
    if (open) {
      R.rewiredWasEnabled[i] = CallBool(getEnabled, device);
      if (R.rewiredWasEnabled[i]) InvokeWith(setEnabled, device, false);
    } else if (R.rewiredWasEnabled[i]) {
      InvokeWith(setEnabled, device, true);
    }
  }
  LOG("input: game mouse and keyboard %s", open ? "paused" : "restored");
}

void SkipHour() {
  for (Il2CppObject* t : R.timeMgrs) {
    if (!Alive(t) || (A.tmRunning >= 0 && !Field<bool>(t, A.tmRunning))) continue;
    if (!A.tmNextHour) break;
    CallVoid(A.tmNextHour, t);
    Toast("Skipped ahead one hour.");
    return;
  }
  Toast("Skip 1 hour only works during a night.");
}

void InfiniteStats() {
  // Sanity
  Il2CppObject* sm = nullptr;
  if (A.sanityInstance) StaticGet(A.sanityInstance, &sm);
  float sanity = -1;
  if (Alive(sm) && A.remainingSanity >= 0) {
    if (sm != R.sanityOwner) R.sanityOwner = sm, R.sanityPeak = 0;
    sanity = Field<float>(sm, A.remainingSanity);
    R.sanityPeak = std::max(R.sanityPeak, sanity);
    if (On(F_InfSanity)) {
      float full = FullValue(R.sanityPeak);
      if (sanity < full - 0.0005f) {
        void* args[] = {&full};
        Invoke(A.setSanity, sm, args);
        sanity = full;
      }
    }
  }
  // Energy / psych / corruption
  float energy = -1, psych = -1, corruption = -1, noise = -1;
  Il2CppObject* rm = Alive(R.resources) ? R.resources : nullptr;
  if (rm) {
    if (rm != R.resourceOwner) R.resourceOwner = rm, R.energyPeak = 0, R.psychPeak = 0;
    if (A.getEnergy) {
      energy = CallFloat(A.getEnergy, rm);
      R.energyPeak = std::max(R.energyPeak, energy);
      if (On(F_InfEnergy)) {
        float full = FullValue(R.energyPeak);
        if (energy < full - 0.0005f) {
          void* args[] = {&full};
          Invoke(A.setEnergy, rm, args);
          energy = full;
        }
      }
    }
    if (A.getPsych) {
      psych = CallFloat(A.getPsych, rm);
      R.psychPeak = std::max(R.psychPeak, psych);
      if (On(F_InfPsych)) {
        float full = FullValue(R.psychPeak);
        if (psych < full - 0.0005f) {
          void* args[] = {&full};
          Invoke(A.setPsych, rm, args);
          psych = full;
        }
      }
    }
    if (A.getCorruption) {
      corruption = CallFloat(A.getCorruption, rm);
      if (On(F_AntiCorruption) && corruption > 0.0005f) {
        float zero = 0.f;
        void* args[] = {&zero};
        Invoke(A.setCorruption, rm, args);
        corruption = 0;
      }
    }
    if (A.getNoise) {
      noise = CallFloat(A.getNoise, rm);
      if (On(F_NoNoise) && A.setNoise && noise > 0.0005f) {
        InvokeWith(A.setNoise, rm, 0.f);
        noise = 0;
      }
    }
  }
  EditSnapshot([&](Snapshot& s) {
    s.sanity = sanity;
    s.energy = energy;
    s.psych = psych;
    s.corruption = corruption;
    s.noise = noise;
    if (s.avail[F_InfSanity] != Avail::Missing) s.avail[F_InfSanity] = sanity >= 0 ? Avail::Active : Avail::Idle;
    for (Feature f : {F_InfEnergy, F_InfPsych, F_AntiCorruption, F_NoNoise, F_ArcadeFuses})
      if (s.avail[f] != Avail::Missing) s.avail[f] = rm ? Avail::Active : Avail::Idle;
  });
}

void Microgames(double now) {
  if (!A.microgames || !A.mgActive || !A.mgType || !A.mgEnd) return;
  Il2CppObject* list = nullptr;
  StaticGet(A.microgames, &list);
  std::vector<Il2CppObject*> items;
  ListItems(list, items);
  bool present[F_Count] = {};
  for (Il2CppObject* mg : items) {
    if (!Alive(mg)) continue;
    const int type = CallInt(A.mgType, mg);
    auto it = A.mgFeature.find(type);
    if (it == A.mgFeature.end()) continue;
    const Feature f = it->second;
    present[f] = true;
    if (!CallBool(A.mgActive, mg)) {
      R.microgameWait.Forget(mg);
      continue;
    }
    if (!On(f) || !R.microgameWait.Ready(mg, now, f == F_AutoMinigames ? 0.8 : 0.4)) continue;
    bool ok = false;
    if (f == F_ArcadeBomb && A.bombResult && IsSubclassOf(ClassOf(mg), A.bombMicrogame)) {
      bool win = true;
      void* args[] = {&win};
      Invoke(A.bombResult, mg, args, &ok);
    } else if (f == F_AutoBomb && A.jailbreakWon && IsSubclassOf(ClassOf(mg), A.jailbreak)) {
      Invoke(A.jailbreakWon, mg, nullptr, &ok);
    } else {
      bool skipEvents = false;
      void* args[] = {&skipEvents};
      Invoke(A.mgEnd, mg, args, &ok);
    }
    R.microgameWait.Hold(mg, now + 1.5);
    if (!ok) continue;  // the game's call failed (Invoke logs it); tried again after the wait
    Count(f);
    LOG("microgame %s (%d) handled", ClassName(ClassOf(mg)), type);
  }
  EditSnapshot([&](Snapshot& s) {
    for (Feature f : {F_AutoHazards, F_AutoBomb, F_ArcadeBomb, F_AutoMinigames})
      if (s.avail[f] != Avail::Missing) s.avail[f] = present[f] ? Avail::Active : Avail::Idle;
    if (s.avail[F_AutoFuse] != Avail::Missing && present[F_AutoFuse]) s.avail[F_AutoFuse] = Avail::Active;
  });
}

void Minigames(double now) {
  if (!A.mnType || !A.mnEnd || A.mnActive < 0) return;
  bool present[F_Count] = {};
  for (Il2CppObject* mn : R.minigames) {
    if (!Alive(mn)) continue;
    const int type = CallInt(A.mnType, mn);
    auto it = A.mnFeature.find(type);
    if (it == A.mnFeature.end()) continue;
    const Feature f = it->second;
    present[f] = true;
    if (!Field<bool>(mn, A.mnActive)) {
      R.minigameWait.Forget(mn);
      continue;
    }
    if (!On(f) || !R.minigameWait.Ready(mn, now, 0.6)) continue;
    bool win = true, ok = false;
    void* args[] = {&win};
    Invoke(A.mnEnd, mn, args, &ok);
    R.minigameWait.Hold(mn, now + 1.5);
    if (!ok) continue;  // the game's call failed (Invoke logs it); tried again after the wait
    Count(f);
    LOG("minigame %s (%d) won", ClassName(ClassOf(mn)), type);
  }
  EditSnapshot([&](Snapshot& s) {
    for (Feature f : {F_AutoThreats, F_ArcadeAttacks})
      if (s.avail[f] != Avail::Missing) s.avail[f] = present[f] ? Avail::Active : Avail::Idle;
  });
}

void PlushieBomb(double now) {
  if (!A.bombInstance || !A.bombActive || !A.bombDisarm) return;
  Il2CppObject* bomb = Invoke(A.bombInstance, nullptr, nullptr);
  if (!Alive(bomb)) return;
  if (!CallBool(A.bombActive, bomb)) {
    R.bombWait.Forget(bomb);
    return;
  }
  if (!On(F_ArcadeBomb) || !R.bombWait.Ready(bomb, now, 0.3)) return;
  bool ok = false;
  Invoke(A.bombDisarm, bomb, nullptr, &ok);
  R.bombWait.Hold(bomb, now + 2.0);
  if (!ok) return;  // the game's call failed (Invoke logs it); tried again after the wait
  Count(F_ArcadeBomb);
  LOG("plushie bomb disarmed");
}

bool AtPosition(int pos, const int (&targets)[2]) {
  for (int t : targets) {
    if (t < 0) continue;
    if (A.posFlags ? (pos & t) != 0 : pos == t) return true;
  }
  return false;
}

void Doors() {
  if (!A.leftDoor || !A.rightDoor || !A.doorOpen || !A.doorSetOpen || A.soCharPos < 0) return;
  if (!On(F_AutoDoors)) {
    R.doorClosedByMod[0] = R.doorClosedByMod[1] = false;
    return;
  }
  bool threat[2] = {false, false};
  for (Il2CppObject* c : R.soChars) {
    if (!Alive(c)) continue;
    const int pos = Field<int>(c, A.soCharPos);
    threat[0] |= AtPosition(pos, A.posLeft);
    threat[1] |= AtPosition(pos, A.posRight);
  }
  Il2CppObject* doors[2] = {Invoke(A.leftDoor, nullptr, nullptr), Invoke(A.rightDoor, nullptr, nullptr)};
  bool any = false;
  for (int side = 0; side < 2; ++side) {
    Il2CppObject* door = doors[side];
    if (!Alive(door)) continue;
    any = true;
    if (A.doorBlocked && IsSubclassOf(ClassOf(door), A.advDoor) && CallBool(A.doorBlocked, door)) continue;
    const bool open = CallBool(A.doorOpen, door);
    if (threat[side] && open) {
      bool state = false;
      void* args[] = {&state};
      Invoke(A.doorSetOpen, door, args);
      R.doorClosedByMod[side] = true;
      Count(F_AutoDoors);
      LOG("closed %s door", side ? "right" : "left");
    } else if (!threat[side] && !open && R.doorClosedByMod[side]) {
      bool state = true;
      void* args[] = {&state};
      Invoke(A.doorSetOpen, door, args);
      R.doorClosedByMod[side] = false;
    }
  }
  EditSnapshot([&](Snapshot& s) {
    if (s.avail[F_AutoDoors] != Avail::Missing) s.avail[F_AutoDoors] = any ? Avail::Active : Avail::Idle;
  });
}

void Rooms(double now, std::vector<Il2CppObject*>& rooms) {
  if (!A.rooms) return;
  Il2CppObject* list = nullptr;
  StaticGet(A.rooms, &list);
  ListItems(list, rooms);
  rooms.erase(std::remove_if(rooms.begin(), rooms.end(), [](Il2CppObject* r) { return !Alive(r); }), rooms.end());
  EditSnapshot([&](Snapshot& s) {
    for (Feature f : {F_AutoClean, F_SmartAssign, F_AutoFuse})
      if (s.avail[f] != Avail::Missing) s.avail[f] = rooms.empty() ? Avail::Idle : Avail::Active;
  });
  for (Il2CppObject* room : rooms) {
    if (On(F_AutoClean) && A.roomDirty && A.roomClean) {
      if (CallBool(A.roomDirty, room)) {
        if (R.roomWait.Ready(room, now, 0.4)) {
          bool penalty = false;
          void* args[] = {&penalty};
          Invoke(A.roomClean, room, args);
          R.roomWait.Hold(room, now + 1.0);
          Count(F_AutoClean);
          LOG("room cleaned");
        }
      } else {
        R.roomWait.Forget(room);
      }
    }
    if (On(F_AutoFuse) && A.roomBroken && A.roomPowerFixed) {
      // Give the fuse-box microgame path a moment first; fall back to fixing the room's power directly.
      if (CallBool(A.roomBroken, room)) {
        if (R.brokenWait.Ready(room, now, 1.2)) {
          CallVoid(A.roomPowerFixed, room);
          R.brokenWait.Hold(room, now + 2.0);
          Count(F_AutoFuse);
          LOG("room power fixed");
        }
      } else {
        R.brokenWait.Forget(room);
      }
    }
  }
}

Il2CppObject* ControllerOf(Il2CppObject* component) {
  if (!A.getComponent || !component) return nullptr;
  void* args[] = {TypeOf(A.charCtrl)};
  Il2CppObject* c = Invoke(A.getComponent, component, args);
  return Alive(c) ? c : nullptr;
}

void SmartAssign(double now, const std::vector<Il2CppObject*>& rooms) {
  if (!On(F_SmartAssign) || rooms.empty() || !A.custAllow || !A.roomAssignCustomer || !A.getComponent) return;

  // Activate a room we filled last time if the game didn't start it by itself.
  if (R.pendingActivate && now >= R.pendingActivateAt) {
    Il2CppObject* room = R.pendingActivate;
    R.pendingActivate = nullptr;
    if (Alive(room) && A.roomBoth && A.roomActivate && CallBool(A.roomBoth, room) && !CallBool(A.roomInUse, room))
      CallVoid(A.roomActivate, room);
  }

  std::vector<Il2CppObject*> freeRooms;
  for (Il2CppObject* room : rooms) {
    if (!CallBool(A.roomReady, room) || CallBool(A.roomInUse, room) || CallBool(A.roomDirty, room) ||
        CallBool(A.roomBroken, room) || (A.roomHacked && CallBool(A.roomHacked, room)) ||
        (A.roomDestroyed && CallBool(A.roomDestroyed, room)))
      continue;
    if (A.roomCustomer >= 0 && Field<Il2CppObject*>(room, A.roomCustomer)) continue;
    if (A.roomCharExt >= 0 && Field<Il2CppObject*>(room, A.roomCharExt)) continue;
    freeRooms.push_back(room);
  }
  if (freeRooms.empty()) return;

  struct Girl {
    Il2CppObject* ext;
    Il2CppObject* ctrl;
    int character;
  };
  std::vector<Girl> girls;
  for (Il2CppObject* ext : FindObjects(A.charExt)) {
    if (!CallBool(A.extCanAssign, ext) || CallBool(A.extAssigned, ext) || (A.extBusy && CallBool(A.extBusy, ext))) continue;
    if (Il2CppObject* ctrl = ControllerOf(ext)) girls.push_back({ext, ctrl, CallInt(A.charGet, ctrl)});
  }
  if (girls.empty()) return;

  struct Waiting {
    Il2CppObject* customer;
    float patience;
  };
  std::vector<Waiting> waiting;
  for (Il2CppObject* c : FindObjects(A.customer)) {
    if (!CallBool(A.custActive, c) || Field<bool>(c, A.custBusy) || CallObj(A.custRoom, c)) continue;
    waiting.push_back({c, A.custPatience ? CallFloat(A.custPatience, c) : 1.f});
  }
  // Least patient customer first.
  std::sort(waiting.begin(), waiting.end(), [](const Waiting& a, const Waiting& b) { return a.patience < b.patience; });

  for (const Waiting& w : waiting) {
    int pref = CallInt(A.custPref, w.customer);
    for (Il2CppObject* room : freeRooms) {
      int position = CallInt(A.roomPosition, room);
      for (const Girl& g : girls) {
        bool compatible = g.character == pref;
        if (!compatible && A.charCompatible) {
          void* args[] = {&pref};
          compatible = InvokeValue<bool>(A.charCompatible, g.ctrl, args);
        }
        if (!compatible) continue;
        int character = g.character;
        void* allowArgs[] = {&character, &position};
        if (!InvokeValue<bool>(A.custAllow, w.customer, allowArgs)) continue;
        void* custArgs[] = {w.customer};
        Invoke(A.roomAssignCustomer, room, custArgs);
        void* extArgs[] = {g.ext};
        Invoke(A.roomAssignCharacter, room, extArgs);
        R.pendingActivate = room;
        R.pendingActivateAt = now + 1.0;
        Count(F_SmartAssign);
        LOG("assigned customer to room %d with character %d", position, character);
        return;  // one assignment per pass keeps it readable for the player
      }
    }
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
      int vsync = 0;
      void* a1[] = {&target};
      void* a2[] = {&vsync};
      Invoke(A.setVsync, nullptr, a2);
      Invoke(A.setFps, nullptr, a1);
    }
  } else if (R.fpsApplied) {
    void* a1[] = {&R.savedFps};
    void* a2[] = {&R.savedVsync};
    Invoke(A.setVsync, nullptr, a2);
    Invoke(A.setFps, nullptr, a1);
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
    if (CallInt(A.getLock, nullptr) != 0) {
      int none = 0;
      void* args[] = {&none};
      Invoke(A.setLock, nullptr, args);
    }
    if (!CallBool(A.getVisible, nullptr)) {
      bool visible = true;
      void* args[] = {&visible};
      Invoke(A.setVisible, nullptr, args);
    }
  } else if (R.cursorSaved) {
    R.cursorSaved = false;
    void* a1[] = {&R.savedLock};
    void* a2[] = {&R.savedVisible};
    Invoke(A.setLock, nullptr, a1);
    Invoke(A.setVisible, nullptr, a2);
  }
}

std::string LevelName(int value) {
  for (auto& [name, v] : A.levelNames)
    if (v == value) {
      if (name == "SecurityOffice") return "Security Office";
      return name;
    }
  return {};
}

void Info() {
  Il2CppObject* mgr = nullptr;
  for (Il2CppObject* m : R.levelMgrs) {
    if (!Alive(m)) continue;
    if (!mgr || (A.lvlRunning && CallBool(A.lvlRunning, m))) mgr = m;
  }
  std::string mode, level;
  if (mgr) {
    mode = LevelName(CallInt(A.lvlLevel, mgr));
    Il2CppObject* cfg = CallObj(A.lvlConfig, mgr);
    if (cfg) {
      const bool special = A.cfgUseSpecial >= 0 && Field<bool>(cfg, A.cfgUseSpecial);
      level = special ? StringField(cfg, A.cfgSpecial) : "";
      if (level.empty()) {
        const int number = A.cfgNumber >= 0 ? Field<int>(cfg, A.cfgNumber) : 0;
        level = number > 0 ? "Night " + std::to_string(number) : Pretty(NameOf(cfg));
      }
    }
  }
  int hour = -1, totalHours = 0;
  bool running = false;
  float elapsed = 0, duration = 0;
  for (Il2CppObject* t : R.timeMgrs) {
    if (!Alive(t)) continue;
    running = A.tmRunning < 0 || Field<bool>(t, A.tmRunning);
    if (A.tmHour) hour = CallInt(A.tmHour, t);
    if (A.tmTotalHours) totalHours = CallInt(A.tmTotalHours, t);
    if (A.tmElapsed >= 0) elapsed = Field<float>(t, A.tmElapsed);
    if (A.tmDuration >= 0) duration = static_cast<float>(Field<int>(t, A.tmDuration));
    break;
  }
  EditSnapshot([&](Snapshot& s) {
    s.mode = mode;
    s.level = level;
    s.hour = mgr ? hour : -1;
    s.elapsed = mgr ? elapsed : 0;
    s.duration = duration;
    s.totalHours = totalHours;
    s.canSkipHour = mgr && running && A.tmNextHour;
    if (s.avail[F_GameInfo] != Avail::Missing) s.avail[F_GameInfo] = mgr ? Avail::Active : Avail::Idle;
  });
}

void TickImpl(void*) {
  const double now = Now();
  Action action;
  std::string arg;
  while (PopAction(action, arg)) RunAction(action, arg);

  Cursor();
  BlockInput();
  Scan(now);
  InfiniteStats();
  Patience();
  CalmStaff();
  if (now - R.lastSlow >= 0.2) {
    R.lastSlow = now;
    std::vector<Il2CppObject*> rooms;
    Microwave();
    ArcadeFuses(now, Alive(R.resources) ? R.resources : nullptr);
    Microgames(now);
    Minigames(now);
    PlushieBomb(now);
    Doors();
    Rooms(now, rooms);
    SmartAssign(now, rooms);
    FpsUnlock(now);
  }
  if (now - R.lastInfo >= 0.5) {
    R.lastInfo = now;
    Info();
    R.microgameWait.Prune(now);
    R.minigameWait.Prune(now);
  }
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
      LOG("feature tick faulted (%d); pausing features for 2 s", R.faults);
    }
  }
  g_inTick = false;
}

// ---------------------------------------------------------------------------------------------
// Hooks
// ---------------------------------------------------------------------------------------------
using RenderFn = void (*)(void*, void*, void*, const MethodInfo*);
using UpdateFn = void (*)(void*, const MethodInfo*);
using GalleryInitFn = void (*)(void*, void*, void*, void*, bool, const MethodInfo*);
using BoolGetFn = bool (*)(void*, const MethodInfo*);
using LevelUnlockedFn = bool (*)(void*, int32_t, const MethodInfo*);

RenderFn oInternalRender = nullptr;
UpdateFn oEventSystemUpdate = nullptr;
UpdateFn oRewiredUpdate = nullptr;
UpdateFn oPlayerUpdate = nullptr;
UpdateFn oInteractUpdate = nullptr;
GalleryInitFn oGalleryInit[2] = {nullptr, nullptr};
BoolGetFn oGalleryCharUnlocked = nullptr;
LevelUnlockedFn oGalleryLevelUnlocked = nullptr;

void hkInternalRender(void* self, void* context, void* cameras, const MethodInfo* mi) {
  Tick();
  oInternalRender(self, context, cameras, mi);
}
// While the menu is open these game updates are skipped, so the game's UI, the player's camera and
// interactions don't react to clicks and mouse moves meant for the menu. Tick() still runs.
bool MenuOpen() { return g_menuOpen.load(std::memory_order_relaxed); }
void hkEventSystemUpdate(void* self, const MethodInfo* mi) {
  Tick();
  if (!MenuOpen()) oEventSystemUpdate(self, mi);
}
void hkRewiredUpdate(void* self, const MethodInfo* mi) {
  Tick();
  if (!MenuOpen()) oRewiredUpdate(self, mi);
}
void hkPlayerUpdate(void* self, const MethodInfo* mi) {
  if (!MenuOpen()) oPlayerUpdate(self, mi);
}
void hkInteractUpdate(void* self, const MethodInfo* mi) {
  if (!MenuOpen()) oInteractUpdate(self, mi);
}
void hkGalleryInit0(void* self, void* character, void* set, void* sprite, bool unlocked, const MethodInfo* mi) {
  oGalleryInit[0](self, character, set, sprite, unlocked || g_settings.on[F_GalleryUnlock].load(), mi);
}
void hkGalleryInit1(void* self, void* character, void* set, void* sprite, bool unlocked, const MethodInfo* mi) {
  oGalleryInit[1](self, character, set, sprite, unlocked || g_settings.on[F_GalleryUnlock].load(), mi);
}
// "Show the full gallery" also unlocks every character and every level's scenes and animations,
// only in what the gallery reports: the save isn't changed.
bool GalleryOn() { return g_settings.on[F_GalleryUnlock].load(std::memory_order_relaxed); }
bool hkGalleryCharUnlocked(void* self, const MethodInfo* mi) { return GalleryOn() || oGalleryCharUnlocked(self, mi); }
bool hkGalleryLevelUnlocked(void* self, int32_t level, const MethodInfo* mi) {
  return GalleryOn() || oGalleryLevelUnlocked(self, level, mi);
}

template <class T>
bool HookMethod(const MethodInfo* m, void* detour, T& original, const char* what) {
  void* target = MethodPointer(m);
  if (!target) {
    LOG("hook %s: method not found", what);
    return false;
  }
  MH_STATUS s = MH_CreateHook(target, detour, reinterpret_cast<void**>(&original));
  if (s == MH_OK) s = MH_EnableHook(target);
  LOG("hook %s: %s", what, MH_StatusToString(s));
  return s == MH_OK;
}

}  // namespace

bool Setup() {
  Resolve();
  bool tick = false;
  tick |= HookMethod(FindMethod(FindClass("UnityEngine.Rendering", "RenderPipeline"), "InternalRender", 2),
                     reinterpret_cast<void*>(&hkInternalRender), oInternalRender, "RenderPipeline.InternalRender");
  tick |= HookMethod(FindMethod(FindClass("UnityEngine.EventSystems", "EventSystem"), "Update", 0),
                     reinterpret_cast<void*>(&hkEventSystemUpdate), oEventSystemUpdate, "EventSystem.Update");
  if (Il2CppClass* rewired = FindClass("Rewired.Integration.UnityUI", "RewiredEventSystem")) {
    auto own = FindMethods(rewired, "Update", 0);
    if (!own.empty())
      tick |= HookMethod(own.front(), reinterpret_cast<void*>(&hkRewiredUpdate), oRewiredUpdate,
                         "RewiredEventSystem.Update");
  }
  // Player camera and interactions: skipped while the menu is open.
  auto playerUpdate = FindMethods(FindClass("MonsterBox.Runtime.Gameplay.Player", "PlayerStateMachine"), "Update", 0);
  if (!playerUpdate.empty())
    HookMethod(playerUpdate.front(), reinterpret_cast<void*>(&hkPlayerUpdate), oPlayerUpdate, "PlayerStateMachine.Update");
  auto interactUpdate =
      FindMethods(FindClass("MonsterBox.Runtime.Gameplay.Interactables", "InteractableManager"), "Update", 0);
  if (!interactUpdate.empty())
    HookMethod(interactUpdate.front(), reinterpret_cast<void*>(&hkInteractUpdate), oInteractUpdate,
               "InteractableManager.Update");

  auto galleryInits =
      FindMethods(FindClass("MonsterBox.Runtime.UI.Gallery.Animation", "GalleryAnimationButton"), "Initialize", 4);
  void* galleryDetours[2] = {reinterpret_cast<void*>(&hkGalleryInit0), reinterpret_cast<void*>(&hkGalleryInit1)};
  int galleryHooks = 0;
  for (size_t i = 0; i < galleryInits.size() && i < 2; ++i)
    galleryHooks += HookMethod(galleryInits[i], galleryDetours[i], oGalleryInit[i], "GalleryAnimationButton.Initialize");
  galleryHooks += HookMethod(FindMethod(FindClass("MonsterBox.Runtime.Gallery", "GalleryCharacter"), "get_IsUnlocked", 0),
                             reinterpret_cast<void*>(&hkGalleryCharUnlocked), oGalleryCharUnlocked,
                             "GalleryCharacter.get_IsUnlocked");
  galleryHooks += HookMethod(FindMethod(FindClass("MonsterBox.Runtime.Gallery", "GalleryManager"), "IsLevelUnlocked", 1),
                             reinterpret_cast<void*>(&hkGalleryLevelUnlocked), oGalleryLevelUnlocked,
                             "GalleryManager.IsLevelUnlocked");
  if (galleryHooks == 0)
    EditSnapshot([](Snapshot& s) { s.avail[F_GalleryUnlock] = Avail::Missing; });

  if (!tick || !A.gfxDevice) g_gfxDevice = -2;  // nothing will ask Unity for it
  if (!tick) {
    LOG("no main-thread hook could be installed; game features are disabled");
    return false;
  }
  g_ready = true;
  PostAction(Action::RefreshLevels);
  return true;
}

int GraphicsDevice() { return g_gfxDevice.load(); }

}  // namespace mod::game
