// Autoplay. Each minigame is played through the entry points its own input uses, so the game
// scores, animates and rewards the run as if the player did it:
//   Rhythm game    presses the lane buttons (AdvancedButton.Press/Release) as each note reaches the line,
//                  holds long notes to their end, and fires the Ultimate when the meter is full.
//   Boss Fight     NoteButtonSpawner.Catch() just before each note's time.
//   Arm Wrestling  ArmwrestlingController.Click() while the slider is inside the zone.
//   Neon Bar       StartCharge(), then Release() when the glass would land on the target.
//   Gym            GymFieldView.Tap() when the bar reaches the gold line.
//   Slaps          dodges the bot's real swings, counters, attacks, and taps the super-attack keys.
//   Puzzle         SetNewPosition(): one piece to its place every half second.
// Graffiti and Snake aren't played: "Win this minigame" and "Auto-win" cover them.
#include "autoplay.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <unordered_map>

namespace mod::autoplay {
namespace {
using namespace mono;

constexpr int kPlay = 1, kPaused = 4;
constexpr float kRhythmLead = 0.01f;  // press this long (track seconds) before a note's time
constexpr float kBossLead = 0.08f;    // Boss Fight counts a note as missed once its time has passed

enum class Kind { None, Rhythm, BossFight, Armwrestling, NeonBar, Gym, Slaps, Puzzle };

struct Api {
  // Unity
  MonoMethod* findObjects = nullptr;       // Object.FindObjectsByType(Type, FindObjectsSortMode)
  int cachedPtr = -1;                      // Object.m_CachedPtr: null once the object is destroyed
  MonoMethod* activeAndEnabled = nullptr;  // Behaviour.get_isActiveAndEnabled
  // Notes (MusicalNoteData: the rhythm game and Boss Fight)
  int noteTime = -1, noteFixed = -1, noteModel = -1;
  MonoClass* longNote = nullptr;
  int longDuration = -1;
  // Rhythm game
  MonoClass* lane = nullptr;  // NoteTrackView
  int lanePosition = -1, laneButtons = -1;
  MonoMethod *press = nullptr, *release = nullptr;  // AdvancedButton
  int rdNotes = -1, rdTime = -1, rdUlt = -1, rdUltMax = -1, rdUltState = -1;
  MonoMethod* runUltimate = nullptr;
  // Boss Fight
  MonoClass* spawner = nullptr;  // NoteButtonSpawner
  int spawnerNotes = -1;
  MonoMethod* spawnerCatch = nullptr;
  // Gym
  MonoClass* gym = nullptr;  // GymFieldView
  int gymSlider = -1, gymGold = -1, gymMin = -1, gymMax = -1, gymTapped = -1, gymData = -1, gymState = -1;
  MonoMethod *gymTap = nullptr, *sliderValue = nullptr;
  // Slaps
  int slapsSwinging = -1, slapsSuperKey = -1, slapsPending = -1, slapsCooldown = -1;
  // Puzzle
  int pieceCol = -1, pieceRow = -1, pieceCurCol = -1, pieceCurRow = -1;
};
Api A;

// ---------------------------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------------------------
int Off(MonoClass* k, const char* field) { return FieldOffset(FindField(k, field)); }
int BackingOff(MonoClass* k, const char* prop) {
  return Off(k, ("<" + std::string(prop) + ">k__BackingField").c_str());
}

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

template <class T>
T Get(MonoObject* o, const char* getter) {
  MonoMethod* m = MethodOf(o, getter, 0);
  return m ? InvokeValue<T>(m, o) : T{};
}
MonoObject* GetObj(MonoObject* o, const char* getter) {
  MonoMethod* m = MethodOf(o, getter, 0);
  return m ? Invoke(m, o, nullptr) : nullptr;
}
// o.<Prop>.Value, for the game's reactive values (FloatData, BoolData, EnumData<T>).
template <class T>
T Reactive(MonoObject* o, const char* getter) {
  return Get<T>(GetObj(o, getter), "get_Value");
}
bool Call(MonoObject* o, const char* name) {
  MonoMethod* m = MethodOf(o, name, 0);
  bool ok = false;
  if (m) Invoke(m, o, nullptr, &ok);
  return ok;
}

bool Alive(MonoObject* o) { return o && (A.cachedPtr < 0 || Field<void*>(o, A.cachedPtr) != nullptr); }
bool Enabled(MonoObject* o) {
  return Alive(o) && (!A.activeAndEnabled || InvokeValue<bool>(A.activeAndEnabled, o));
}

// Every active object of a MonoBehaviour class.
std::vector<MonoObject*> FindAll(MonoClass* k) {
  std::vector<MonoObject*> out;
  if (!A.findObjects || !k) return out;
  int sort = 0;  // FindObjectsSortMode.None
  void* args[] = {TypeOf(k), &sort};
  MonoArray* found = reinterpret_cast<MonoArray*>(Invoke(A.findObjects, nullptr, args));
  const uintptr_t n = ArrayLength(found);
  MonoObject** items = n ? ArrayData<MonoObject*>(found) : nullptr;
  for (uintptr_t i = 0; i < n; ++i)
    if (Alive(items[i])) out.push_back(items[i]);
  return out;
}

// Objects found once a second and kept alive in between with GC handles.
struct ViewSet {
  std::vector<Handle> handles;
  double found = -1e9;
  void Clear() {
    for (Handle h : handles) Drop(h);
    handles.clear();
    found = -1e9;
  }
  std::vector<MonoObject*> Get(MonoClass* k, double now) {
    if (now - found >= 1.0) {
      Clear();
      found = now;
      for (MonoObject* o : FindAll(k)) handles.push_back(Hold(o));
    }
    std::vector<MonoObject*> out;
    for (Handle h : handles) {
      MonoObject* o = Held(h);
      if (Enabled(o)) out.push_back(o);
    }
    return out;
  }
};

bool Fixed(MonoObject* note) { return !note || Field<bool>(note, A.noteFixed); }
float TargetTime(MonoObject* note) { return Field<float>(note, A.noteTime); }

bool Ready(Kind k) {
  const bool notes = A.noteTime >= 0 && A.noteFixed >= 0 && A.findObjects;
  switch (k) {
    case Kind::Rhythm:
      return notes && A.lane && A.lanePosition >= 0 && A.laneButtons >= 0 && A.press && A.release &&
             A.rdNotes >= 0 && A.rdTime >= 0;
    case Kind::BossFight: return notes && A.spawner && A.spawnerNotes >= 0 && A.spawnerCatch;
    case Kind::Gym:
      return A.findObjects && A.gym && A.gymSlider >= 0 && A.gymGold >= 0 && A.gymMin >= 0 && A.gymMax >= 0 &&
             A.gymTapped >= 0 && A.gymData >= 0 && A.gymState >= 0 && A.gymTap && A.sliderValue;
    case Kind::Slaps: return A.slapsSwinging >= 0 && A.slapsSuperKey >= 0;
    case Kind::Puzzle: return A.pieceCol >= 0 && A.pieceRow >= 0 && A.pieceCurCol >= 0 && A.pieceCurRow >= 0;
    case Kind::Armwrestling:
    case Kind::NeonBar: return true;  // controller methods, looked up when called
    default: return false;
  }
}

Kind KindOf(MonoObject* ctrl) {
  if (!ctrl) return Kind::None;
  static const struct {
    const char* name;
    Kind kind;
  } kKinds[] = {{"RhythmGameController", Kind::Rhythm},   {"BossFightController", Kind::BossFight},
                {"ArmwrestlingController", Kind::Armwrestling}, {"NeonBarController", Kind::NeonBar},
                {"GymController", Kind::Gym},             {"SlapsController", Kind::Slaps},
                {"PuzzleController", Kind::Puzzle}};
  const char* n = ClassName(ClassOf(ctrl));
  for (const auto& k : kKinds)
    if (strcmp(n, k.name) == 0) return Ready(k.kind) ? k.kind : Kind::None;
  return Kind::None;
}

// ---------------------------------------------------------------------------------------------
// Rhythm game
// ---------------------------------------------------------------------------------------------
struct Lane {
  int position = -1;
  Handle view = nullptr, button = nullptr;
  MonoObject* list = nullptr;   // compared only: a new list means a new song
  MonoObject* tried = nullptr;  // compared only: the note last pressed for
  int next = 0;
  bool held = false;
  float releaseAt = 0.f;  // track time
};
struct RhythmState {
  MonoObject* run = nullptr;  // compared only
  std::vector<Lane> lanes;
  double found = -1e9;
  size_t logged = static_cast<size_t>(-1);
} RG;

void DropLanes() {
  for (Lane& l : RG.lanes) {
    MonoObject* b = Held(l.button);
    if (l.held && Alive(b)) Invoke(A.release, b, nullptr);
    Drop(l.view);
    Drop(l.button);
  }
  RG.lanes.clear();
  RG.found = -1e9;
}

void FindLanes(double now) {
  DropLanes();
  RG.found = now;
  for (MonoObject* v : FindAll(A.lane)) {
    const int pos = Field<int>(v, A.lanePosition);
    if (std::any_of(RG.lanes.begin(), RG.lanes.end(), [pos](const Lane& l) { return l.position == pos; })) continue;
    MonoArray* buttons = Field<MonoArray*>(v, A.laneButtons);
    MonoObject* b = ArrayLength(buttons) ? ArrayData<MonoObject*>(buttons)[0] : nullptr;
    if (!Alive(b)) continue;
    Lane l;
    l.position = pos;
    l.view = Hold(v);
    l.button = Hold(b);
    RG.lanes.push_back(l);
  }
  std::sort(RG.lanes.begin(), RG.lanes.end(), [](const Lane& a, const Lane& b) { return a.position < b.position; });
  if (RG.lanes.size() != RG.logged) {
    RG.logged = RG.lanes.size();
    LOG("autoplay: rhythm game, %zu lanes", RG.lanes.size());
  }
}

int PlayRhythm(MonoObject* data, double now) {
  if (data != RG.run) {
    DropLanes();
    RG.run = data;
  }
  bool stale = RG.lanes.empty() && now - RG.found >= 1.0;
  for (const Lane& l : RG.lanes)
    if (!Enabled(Held(l.view))) stale = true;
  if (stale) FindLanes(now);
  if (RG.lanes.empty()) return 0;

  MonoObject* notes = Field<MonoObject*>(data, A.rdNotes);  // Dictionary<int, List<MusicalNoteData>>
  MonoMethod* tryGet = MethodOf(notes, "TryGetValue", 2);
  if (!tryGet) return 0;
  const float time = Field<float>(data, A.rdTime);
  int inputs = 0;
  for (Lane& l : RG.lanes) {
    MonoObject* button = Held(l.button);
    if (!Alive(button)) continue;
    if (l.held && time >= l.releaseAt) {
      Invoke(A.release, button, nullptr);
      l.held = false;
    }
    int pos = l.position;
    MonoObject* list = nullptr;
    void* args[] = {&pos, &list};
    if (!InvokeValue<bool>(tryGet, notes, args) || !list) continue;
    if (list != l.list) {
      l.list = list;
      l.next = 0;
      l.tried = nullptr;
    }
    int n = 0;
    MonoObject** items = ListRaw(list, &n);
    while (l.next < n && Fixed(items[l.next])) ++l.next;
    if (l.next >= n) continue;
    MonoObject* note = items[l.next];
    if (note == l.tried) continue;  // pressed already; the game decides what happens to it
    const float target = TargetTime(note);
    if (time < target - kRhythmLead) continue;
    if (l.held) Invoke(A.release, button, nullptr);
    Invoke(A.press, button, nullptr);
    l.tried = note;
    l.held = true;
    l.releaseAt = time + 0.06f;  // a short tap, long enough to show the press
    MonoObject* model = A.noteModel >= 0 ? Field<MonoObject*>(note, A.noteModel) : nullptr;
    if (model && A.longNote && A.longDuration >= 0 && IsSubclassOf(ClassOf(model), A.longNote))
      l.releaseAt = std::max(l.releaseAt, target + Field<float>(model, A.longDuration) + 0.02f);
    if (Fixed(note)) ++inputs;
  }

  // Fire the Ultimate as soon as it's charged (UltimateState 1 = running).
  if (A.runUltimate && A.rdUlt >= 0 && A.rdUltMax >= 0 && A.rdUltState >= 0) {
    const int max = Field<int>(data, A.rdUltMax);
    if (max > 0 && Field<int>(data, A.rdUlt) >= max && Field<int>(data, A.rdUltState) != 1 &&
        InvokeValue<bool>(A.runUltimate, nullptr))
      ++inputs;
  }
  return inputs;
}

// ---------------------------------------------------------------------------------------------
// Boss Fight
// ---------------------------------------------------------------------------------------------
struct BossState {
  MonoObject* run = nullptr;  // compared only
  ViewSet spawners;
} BF;

int PlayBoss(MonoObject* data, double now) {
  if (data != BF.run) {
    BF.spawners.Clear();
    BF.run = data;
  }
  const float time = Reactive<float>(data, "get_TrackTime");
  int inputs = 0;
  for (MonoObject* sp : BF.spawners.Get(A.spawner, now)) {
    int n = 0;
    MonoObject** items = ListRaw(Field<MonoObject*>(sp, A.spawnerNotes), &n);
    MonoObject* note = nullptr;
    for (int i = 0; i < n && !note; ++i)
      if (!Fixed(items[i])) note = items[i];
    if (!note || TargetTime(note) - time > kBossLead) continue;
    Invoke(A.spawnerCatch, sp, nullptr);  // does nothing while this lane is the boss's own attack
    if (Fixed(note)) ++inputs;
  }
  return inputs;
}

// ---------------------------------------------------------------------------------------------
// Arm Wrestling, Neon Bar, Gym, Slaps, Puzzle
// ---------------------------------------------------------------------------------------------
struct ArmState {
  double last = -1e9;
} AW;

int PlayArm(MonoObject* ctrl, MonoObject* data, double now) {
  if (now - AW.last < 0.12 || Get<bool>(data, "get_ClickPaused")) return 0;
  const float v = Reactive<float>(data, "get_SliderPosition");
  const float lo = Get<float>(data, "get_ZoneStart"), hi = Get<float>(data, "get_ZoneEnd");
  const float margin = (hi - lo) * 0.2f;
  if (hi <= lo || v < lo + margin || v > hi - margin) return 0;
  AW.last = now;
  return Call(ctrl, "Click") ? 1 : 0;
}

struct NeonState {
  double readySince = -1;
  float prev = -1.f;  // landing point last frame, to see how far one frame of charging goes
} NB;

int PlayNeon(MonoObject* ctrl, MonoObject* data, double now) {
  const int phase = Reactive<int>(data, "get_Phase");  // 0 Prepare, 1 Ready, 2 Charging, 3 Flight, 4 Result
  if (phase == 1) {
    NB.prev = -1.f;
    if (NB.readySince < 0) NB.readySince = now;
    if (now - NB.readySince < 0.3) return 0;
    NB.readySince = -1;
    return Call(ctrl, "StartCharge") ? 1 : 0;
  }
  NB.readySince = -1;
  if (phase != 2) {
    NB.prev = -1.f;
    return 0;
  }
  const float brk = Get<float>(data, "get_BreakPower");
  const float landing = brk > 0.f ? Get<float>(data, "get_Power") / brk : 1.f;
  const float target = Get<float>(data, "get_TargetPoint"), tol = Get<float>(data, "get_Tolerance");
  const float step = NB.prev >= 0.f ? std::max(0.f, landing - NB.prev) : 0.f;
  NB.prev = landing;
  // Release inside the target, or now if waiting one more frame would overshoot it.
  if (landing < target - tol * 0.4f && landing + step <= target + tol * 0.6f) return 0;
  NB.prev = -1.f;
  return Call(ctrl, "Release") ? 1 : 0;
}

struct GymPlay {
  ViewSet views;
  float prev = -1.f;  // distance to the gold line last frame
} GY;

int PlayGym(double now) {
  int inputs = 0;
  for (MonoObject* v : GY.views.Get(A.gym, now)) {
    MonoObject* data = Field<MonoObject*>(v, A.gymData);
    if (!data || Field<int>(data, A.gymState) != 1 || Field<bool>(v, A.gymTapped)) {  // 1 = Push
      GY.prev = -1.f;
      continue;
    }
    MonoObject* slider = Field<MonoObject*>(v, A.gymSlider);
    if (!Alive(slider)) continue;
    const float value = InvokeValue<float>(A.sliderValue, slider);
    const float gold = Field<float>(v, A.gymGold), lo = Field<float>(v, A.gymMin), hi = Field<float>(v, A.gymMax);
    const float dist = std::fabs(value - gold);
    // On the gold line, or just past it and still in the good zone.
    const bool leaving = GY.prev >= 0.f && value >= lo && value <= hi && dist > GY.prev + 1e-5f;
    GY.prev = dist;
    if (dist >= 0.015f && !leaving) continue;
    Invoke(A.gymTap, v, nullptr);
    GY.prev = -1.f;
    ++inputs;
  }
  return inputs;
}

struct SlapsState {
  double last = -1e9;
} SL;

int PlaySlaps(MonoObject* ctrl, MonoObject* data, double now) {
  if (now - SL.last < 0.08) return 0;
  // An attack waiting for its animation, or the input cooldown: the game ignores input now.
  if (A.slapsPending >= 0 && Field<int>(ctrl, A.slapsPending) != 0) return 0;
  if (A.slapsCooldown >= 0 && Field<float>(ctrl, A.slapsCooldown) > 0.f) return 0;
  const char* press = nullptr;
  switch (Reactive<int>(data, "get_Phase")) {
    case 1:  // the bot attacks: counter after a dodge, dodge real swings (feints don't need one)
      if (Reactive<float>(data, "get_CounterWindow") > 0.f) {
        press = "Button1DoubleTap";
      } else if (Field<bool>(ctrl, A.slapsSwinging)) {
        press = "Button2DoubleTap";
      }
      break;
    case 2: press = "Button1DoubleTap"; break;  // the player's turn: attack
    case 4:                                       // super attack: the key it asks for next
      if (Reactive<bool>(GetObj(data, "get_Super"), "get_IsActive"))
        press = Field<int>(ctrl, A.slapsSuperKey) == 0 ? "Button1Tap" : "Button2Tap";
      break;
    default: break;
  }
  if (!press) return 0;
  SL.last = now;
  return Call(ctrl, press) ? 1 : 0;
}

struct PuzzleState {
  double last = -1e9;
} PZ;

int PlayPuzzle(MonoObject* ctrl, MonoObject* data, double now) {
  if (now - PZ.last < 0.5) return 0;
  PZ.last = now;
  MonoMethod* move = MethodOf(ctrl, "SetNewPosition", 3);
  int n = 0;
  MonoObject** pieces = ListRaw(GetObj(data, "get_Pieces"), &n);
  for (int i = 0; i < n && move; ++i) {
    MonoObject* p = pieces[i];
    if (!p) continue;
    int col = Field<int>(p, A.pieceCol), row = Field<int>(p, A.pieceRow);
    if (Field<int>(p, A.pieceCurCol) == col && Field<int>(p, A.pieceCurRow) == row) continue;
    void* args[] = {p, &col, &row};
    bool ok = false;
    Invoke(move, ctrl, args, &ok);
    return ok ? 1 : 0;
  }
  return 0;
}

// ---------------------------------------------------------------------------------------------
Kind g_kind = Kind::None;
MonoObject* g_ctrl = nullptr;

void StopAll() {
  DropLanes();
  RG.run = nullptr;
  BF.spawners.Clear();
  BF.run = nullptr;
  GY.views.Clear();
  GY.prev = -1.f;
  AW = {};
  NB = {};
  SL = {};
  PZ = {};
}

const char* KindName(Kind k) {
  switch (k) {
    case Kind::Rhythm: return "rhythm game";
    case Kind::BossFight: return "boss fight";
    case Kind::Armwrestling: return "arm wrestling";
    case Kind::NeonBar: return "neon bar";
    case Kind::Gym: return "gym";
    case Kind::Slaps: return "slaps";
    case Kind::Puzzle: return "puzzle";
    default: return "nothing";
  }
}

}  // namespace

bool Resolve() {
  MonoClass* object = FindClass("UnityEngine", "Object");
  for (MonoMethod* m : FindMethods(object, "FindObjectsByType", 2))
    if (FullName(m).find("(System.Type,UnityEngine.FindObjectsSortMode)") != std::string::npos) A.findObjects = m;
  A.cachedPtr = Off(object, "m_CachedPtr");
  A.activeAndEnabled = FindMethod(FindClass("UnityEngine", "Behaviour"), "get_isActiveAndEnabled", 0);

  MonoClass* note = FindClass("RhythmGame.Model.AudioTracks", "MusicalNoteData");
  A.noteTime = BackingOff(note, "TargetTime");
  A.noteFixed = BackingOff(note, "IsFixed");
  A.noteModel = BackingOff(note, "Note");
  A.longNote = FindClass("RhythmGame.Model.MusicalNotes", "LongNote");
  A.longDuration = Off(A.longNote, "duration");

  A.lane = FindClass("RhythmGame.UI.NoteTracks", "NoteTrackView");
  A.lanePosition = Off(A.lane, "position");
  A.laneButtons = Off(A.lane, "buttons");
  MonoClass* button = FindClass("Vortex.Unity.UI.Misc", "AdvancedButton");
  A.press = FindMethod(button, "Press", 0);
  A.release = FindMethod(button, "Release", 0);
  MonoClass* rd = FindClass("RhythmGame.Model.Game", "RhythmGameData");
  A.rdNotes = BackingOff(rd, "Notes");
  A.rdTime = BackingOff(rd, "Time");
  A.rdUlt = BackingOff(rd, "UltimateCounter");
  A.rdUltMax = BackingOff(rd, "UltimateCounterMax");
  A.rdUltState = BackingOff(rd, "UltimateState");
  A.runUltimate = FindMethod(FindClass("RhythmGame.Controllers", "RhythmGameController"), "RunUltimate", 0);

  A.spawner = FindClass("MiniGames.BossFight.View", "NoteButtonSpawner");
  A.spawnerNotes = Off(A.spawner, "_notes");
  A.spawnerCatch = FindMethod(A.spawner, "Catch", 0);

  A.gym = FindClass("Vortex.Sdk.MiniGamesSystem.Gym.View", "GymFieldView");
  A.gymSlider = Off(A.gym, "slider");
  A.gymGold = Off(A.gym, "goldPoint");
  A.gymMin = Off(A.gym, "_min");
  A.gymMax = Off(A.gym, "_max");
  A.gymTapped = Off(A.gym, "_tapped");
  A.gymData = Off(A.gym, "_data");
  A.gymTap = FindMethod(A.gym, "Tap", 0);
  A.gymState = BackingOff(FindClass("Vortex.Sdk.MiniGamesSystem.Gym.Models", "GymGameData"), "GymWorkState");
  A.sliderValue = FindMethod(FindClass("UnityEngine.UI", "Slider"), "get_value", 0);

  MonoClass* slaps = FindClass("MiniGames.Slaps.Controllers", "SlapsController");
  A.slapsSwinging = Off(slaps, "_botSwinging");
  A.slapsSuperKey = Off(slaps, "_superExpectedKey");
  A.slapsPending = Off(slaps, "_pendingPlayerAttack");
  A.slapsCooldown = Off(slaps, "_playerInputCooldown");

  MonoClass* piece = FindClass("Vortex.Sdk.MiniGamesSystem.Puzzle.Models", "PuzzlePieceData");
  A.pieceCol = BackingOff(piece, "column");
  A.pieceRow = BackingOff(piece, "row");
  A.pieceCurCol = BackingOff(piece, "currentColumn");
  A.pieceCurRow = BackingOff(piece, "currentRow");

  LOG("autoplay: find=%d rhythm=%d boss=%d gym=%d slaps=%d puzzle=%d (ultimate=%d long notes=%d)", !!A.findObjects,
      Ready(Kind::Rhythm), Ready(Kind::BossFight), Ready(Kind::Gym), Ready(Kind::Slaps), Ready(Kind::Puzzle),
      !!A.runUltimate, A.longDuration >= 0);
  return true;  // Arm Wrestling and Neon Bar only need their controllers
}

bool Supports(MonoObject* ctrl) { return KindOf(ctrl) != Kind::None; }

int Frame(bool on, MonoObject* ctrl, MonoObject* data, int state, double now) {
  const Kind kind = on && data && (state == kPlay || state == kPaused) ? KindOf(ctrl) : Kind::None;
  if (kind != g_kind || ctrl != g_ctrl) {
    StopAll();
    if (kind != Kind::None) LOG("autoplay: playing the %s", KindName(kind));
    g_kind = kind;
    g_ctrl = ctrl;
  }
  if (kind == Kind::None || state != kPlay) return 0;
  switch (kind) {
    case Kind::Rhythm: return PlayRhythm(data, now);
    case Kind::BossFight: return PlayBoss(data, now);
    case Kind::Armwrestling: return PlayArm(ctrl, data, now);
    case Kind::NeonBar: return PlayNeon(ctrl, data, now);
    case Kind::Gym: return PlayGym(now);
    case Kind::Slaps: return PlaySlaps(ctrl, data, now);
    case Kind::Puzzle: return PlayPuzzle(ctrl, data, now);
    default: return 0;
  }
}

}  // namespace mod::autoplay
