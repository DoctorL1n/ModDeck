// The six minigames. Each one is read through its own fields and driven through the methods its own
// input uses, so the game scores, animates and voices the run as if the player did it:
//   Tug of War      OnButtonClicked() (the big button) whenever the slider is about to rise out of the zone.
//   Red Light       fills the bar while the light is green, like moving the cursor, and stops on red.
//   Honeycomb       picks the step's toy (HoneyCombTool.OnPointerClick) and holds the step's spot
//                   (BaseHoneyCombItem.OnPointerDown/Up); the spot fills the bar itself while held.
//   Marbles         taps each marble (ClickItemUI.OnSuccessClick) and pulls each slider to its end.
//   Numpad Puzzle   presses the code's buttons (NumPadsButtonItemUI.HandleClick), one by one.
//   Rummage Through clicks the hidden item (OnTargetClicked).
#include "minigames.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <iterator>
#include <unordered_map>
#include <unordered_set>

namespace mod::minigames {
namespace {
using namespace mono;

// ---------------------------------------------------------------------------------------------
// Resolved classes and fields (field offsets; -1 = missing)
// ---------------------------------------------------------------------------------------------
struct Api {
  // Unity
  int cachedPtr = -1;                       // Object.m_CachedPtr: 0 once the object is destroyed
  MonoMethod* gameObject = nullptr;         // Component.get_gameObject
  MonoMethod* activeInHierarchy = nullptr;  // GameObject.get_activeInHierarchy
  MonoMethod* time = nullptr;               // Time.get_time
  MonoMethod* sliderSet = nullptr;          // UI.Slider.set_value

  // Tug of War
  MonoClass* tow = nullptr;
  int towProgress = -1, towFull = -1, towResult = -1, towWon = -1, towPaused = -1, towDialogue = -1;
  int towRival = -1, towRivalFull = -1, towSlider = -1, towVelocity = -1, towZone = -1, towFriction = -1;
  int towTriggers = -1, towThreshold = -1, towFired = -1;
  MonoMethod* towClick = nullptr;  // OnButtonClicked()
  bool towOk = false;

  // Red Light Green Light
  MonoClass* rl = nullptr;
  int rlProgress = -1, rlFull = -1, rlFinished = -1, rlWon = -1, rlPaused = -1, rlDialogue = -1;
  int rlRed = -1, rlPhase = -1, rlGrace = -1, rlMistakes = -1, rlFillSpeed = -1, rlSpeed = -1, rlDirection = -1;
  int rlTriggers = -1, rlThreshold = -1, rlFired = -1;
  bool rlOk = false;

  // Honeycomb
  MonoClass* hc = nullptr;
  int hcPaused = -1, hcDialogue = -1, hcStep = -1, hcProgress = -1, hcSelected = -1, hcSequence = -1, hcTools = -1;
  int hcPhases = -1, hcPhaseIndex = -1, hcFinish = -1, hcCompleted = -1, hcCompletion = -1;
  int stepZone = -1, stepTool = -1, phaseProgress = -1, itemPressed = -1;
  MonoMethod *hcAddStep = nullptr, *hcWeighted = nullptr, *hcSelect = nullptr;
  MonoMethod *itemDown = nullptr, *itemUp = nullptr, *toolClick = nullptr;
  bool hcOk = false;

  // Marbles
  MonoClass* mb = nullptr;
  int mbSucceeded = -1, mbCount = -1, mbFailed = -1, mbAttempts = -1, mbSpawned = -1, mbResult = -1, mbPaused = -1,
      mbDialogue = -1, mbItems = -1;
  MonoMethod *mbSucceed = nullptr, *mbLives = nullptr;  // OnItemSucceeded(bool), UpdateLivesView()
  MonoClass *clickItem = nullptr, *dragItem = nullptr;
  int clickFinished = -1, dragCompleted = -1, dragSlider = -1;
  MonoMethod* clickHit = nullptr;  // ClickItemUI.OnSuccessClick()
  bool mbOk = false;

  // Numpad Puzzle
  MonoClass* np = nullptr;
  int npCode = -1, npWon = -1, npResult = -1, npEvaluating = -1, npSelected = -1, npButtons = -1;
  int btnNumber = -1, btnDummy = -1;
  MonoMethod* btnClick = nullptr;  // NumPadsButtonItemUI.HandleClick()
  bool npOk = false;

  // Rummage Through
  MonoClass* rt = nullptr;
  int rtClicked = -1, rtContainer = -1;
  MonoMethod* rtTarget = nullptr;  // OnTargetClicked()
  bool rtOk = false;
};
Api A;

// LightPhase
constexpr int kGreen = 1, kWarning = 2, kRed = 3;

// ---------------------------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------------------------
int Off(MonoClass* k, const char* field) { return k ? FieldOffset(FindField(k, field)) : -1; }
int BackingOff(MonoClass* k, const char* prop) { return Off(k, ("<" + std::string(prop) + ">k__BackingField").c_str()); }
bool All(std::initializer_list<int> offsets) {
  for (int o : offsets)
    if (o < 0) return false;
  return true;
}
bool AllM(std::initializer_list<MonoMethod*> methods) {
  for (MonoMethod* m : methods)
    if (!m) return false;
  return true;
}

template <class T>
T& F(MonoObject* o, int off) {
  return Field<T>(o, off);
}

// A Unity object that still exists (Destroy() clears its native pointer; the managed object lingers).
bool Alive(MonoObject* o) { return o && (A.cachedPtr < 0 || Field<void*>(o, A.cachedPtr) != nullptr); }
bool Active(MonoObject* component) {
  if (!Alive(component) || !A.gameObject || !A.activeInHierarchy) return false;
  MonoObject* go = Invoke(A.gameObject, component, nullptr);
  return go && InvokeValue<bool>(A.activeInHierarchy, go);
}

bool Call(MonoMethod* m, MonoObject* o) {
  bool ok = false;
  if (m && o) Invoke(m, o, nullptr, &ok);
  return ok;
}
// Calls an input handler that takes a PointerEventData it doesn't use (OnPointerDown etc.).
bool CallPointer(MonoMethod* m, MonoObject* o) {
  void* args[] = {nullptr};
  bool ok = false;
  if (m && o) Invoke(m, o, args, &ok);
  return ok;
}

MonoObject** Items(MonoArray* a, uintptr_t* n) {
  *n = ArrayLength(a);
  return *n ? ArrayData<MonoObject*>(a) : nullptr;
}

// The lowest threshold among a progress bar's story points that haven't played yet; 2 if none.
float NextTrigger(MonoArray* triggers, int thresholdOff, int firedOff) {
  float next = 2.f;
  uintptr_t n = 0;
  MonoObject** t = Items(triggers, &n);
  for (uintptr_t i = 0; i < n; ++i)
    if (t[i] && !F<bool>(t[i], firedOff)) next = std::min(next, F<float>(t[i], thresholdOff));
  return next;
}

// Win for a progress bar with story points: fills it just past the next story point (the game plays
// it on its next frame and pauses), and for the last stretch to the end, marked full the way the game
// marks it when the player fills it. Both games let a bar the player isn't moving sink a little every
// frame and only then check for 1, so a bar set to 1 without the mark never counts as full, and a
// story point at the very end (Red Light has one) would never play. With the mark, that point plays
// and the game then records the win.
void FillBar(float& progress, bool& full, float nextTrigger) {
  if (full || nextTrigger <= progress) return;  // nothing to do / the game plays that point next frame
  if (nextTrigger + 0.01f < 1.f) {
    progress = nextTrigger + 0.01f;
    return;
  }
  progress = 1.f;
  full = true;
}

float TimeNow() { return A.time ? InvokeValue<float>(A.time, nullptr) : 0.f; }

Kind KindOf(MonoObject* game) {
  static std::unordered_map<MonoClass*, Kind> cache;
  MonoClass* k = ClassOf(game);
  auto it = cache.find(k);
  if (it != cache.end()) return it->second;
  Kind kind = Kind::None;
  if (A.tow && IsSubclassOf(k, A.tow)) kind = Kind::TugOfWar;
  else if (A.rl && IsSubclassOf(k, A.rl)) kind = Kind::RedLight;
  else if (A.hc && IsSubclassOf(k, A.hc)) kind = Kind::Honeycomb;
  else if (A.mb && IsSubclassOf(k, A.mb)) kind = Kind::Marbles;
  else if (A.np && IsSubclassOf(k, A.np)) kind = Kind::NumPad;
  else if (A.rt && IsSubclassOf(k, A.rt)) kind = Kind::Rummage;
  cache[k] = kind;
  return kind;
}

bool Known(Kind k) {
  switch (k) {
    case Kind::TugOfWar: return A.towOk;
    case Kind::RedLight: return A.rlOk;
    case Kind::Honeycomb: return A.hcOk;
    case Kind::Marbles: return A.mbOk;
    case Kind::NumPad: return A.npOk;
    case Kind::Rummage: return A.rtOk;
    default: return false;
  }
}

const char* NameOf(Kind k) {
  switch (k) {
    case Kind::TugOfWar: return "Tug of War";
    case Kind::RedLight: return "Red Light Green Light";
    case Kind::Honeycomb: return "Honeycomb";
    case Kind::Marbles: return "Marbles";
    case Kind::NumPad: return "Numpad Puzzle";
    case Kind::Rummage: return "Rummage Through";
    default: return "Minigame";
  }
}

// Marbles: a miss costs no life. The miss is taken back (and its marble's spawn, so a new one still
// comes, as for a miss) and the lives meter is refilled.
void TakeBackMisses(MonoObject* g) {
  int& failed = F<int>(g, A.mbFailed);
  if (failed <= 0 || F<bool>(g, A.mbResult)) return;
  int& spawned = F<int>(g, A.mbSpawned);
  spawned = std::max(0, spawned - failed);
  failed = 0;
  Call(A.mbLives, g);
}

// ---------------------------------------------------------------------------------------------
// Autoplay state (one minigame run at a time)
// ---------------------------------------------------------------------------------------------
struct Play {
  MonoObject* game = nullptr;
  bool wasFinished = true;
  double since = 0;        // when this run was first seen playing
  double lastInput = -100;
  double nextAction = 0;
  bool moving = false;     // Red Light: filling during this green light
  Handle held = nullptr;   // Honeycomb: the spot being held (GC handle)
  std::unordered_map<MonoObject*, double> seen;  // Marbles: when each marble showed up
  std::unordered_set<MonoObject*> pulled;         // Marbles: sliders being pulled
};
Play P;

void ReleaseHeld() {
  if (!P.held) return;
  MonoObject* item = Held(P.held);
  Drop(P.held);
  P.held = nullptr;
  if (Alive(item) && A.itemPressed >= 0 && F<bool>(item, A.itemPressed)) CallPointer(A.itemUp, item);
}

void NewRun(MonoObject* game, double now) {
  ReleaseHeld();
  P = Play{};
  P.game = game;
  P.since = now;
}

// ---------------------------------------------------------------------------------------------
// Autoplay, per minigame
// ---------------------------------------------------------------------------------------------
int PlayTugOfWar(MonoObject* g, double now) {
  if (F<bool>(g, A.towPaused) || F<bool>(g, A.towResult) || F<bool>(g, A.towRivalFull)) return 0;
  if (now - P.since < 0.6 || now - P.lastInput < 0.1) return 0;
  // Each click kicks the slider down; between clicks it drifts up (friction). Click when it would
  // drift above the zone's centre a moment from now (tuned on the game's own slider rules).
  const float h = 0.08f;
  const float s = F<float>(g, A.towSlider), v = F<float>(g, A.towVelocity), fr = F<float>(g, A.towFriction);
  if (s + v * h + 0.5f * fr * h * h <= F<float>(g, A.towZone)) return 0;
  if (!Call(A.towClick, g)) return 0;
  P.lastInput = now;
  return 1;
}

int PlayRedLight(MonoObject* g, double now, float dt) {
  if (F<bool>(g, A.rlPaused) || F<bool>(g, A.rlFinished) || F<bool>(g, A.rlFull)) return 0;
  if (F<int>(g, A.rlPhase) != kGreen || F<bool>(g, A.rlRed) || now - P.since < 0.6) {
    P.moving = false;
    return 0;
  }
  // As fast as moving the cursor at 40% of the top speed the game counts.
  const float rate = std::max(0.005f, F<float>(g, A.rlFillSpeed)) * 4.f;
  float& progress = F<float>(g, A.rlProgress);
  progress = std::min(1.f, progress + rate * std::clamp(dt, 0.f, 0.1f));
  // The game marks the bar full only when the cursor's movement fills it; without the cursor it lets
  // the bar sink a little before checking for 1 (see FillBar), so a full bar is marked here.
  if (progress >= 1.f) F<bool>(g, A.rlFull) = true;
  // The scene's sounds follow CurrentSpeed (read after every Update); the game resets it each frame.
  F<float>(g, A.rlSpeed) = 4.f;
  F<int>(g, A.rlDirection) = 1;
  if (P.moving) return 0;
  P.moving = true;
  return 1;
}

int PlayHoneycomb(MonoObject* g, double now) {
  if (F<bool>(g, A.hcFinish) || F<bool>(g, A.hcCompleted)) {
    ReleaseHeld();
    return 0;
  }
  if (F<bool>(g, A.hcPaused)) {  // a story line: the spot lets go by itself; wait a moment after it
    ReleaseHeld();
    P.nextAction = now + 0.6;
    return 0;
  }
  uintptr_t n = 0;
  MonoObject** steps = Items(F<MonoArray*>(g, A.hcSequence), &n);
  const int index = F<int>(g, A.hcStep);
  MonoObject* step = index >= 0 && static_cast<uintptr_t>(index) < n ? steps[index] : nullptr;
  MonoObject* zone = step ? F<MonoObject*>(step, A.stepZone) : nullptr;
  if (!zone || !Alive(zone)) {
    ReleaseHeld();
    return 0;
  }
  // The step's toy, or (any toy will do) the one in hand, or the first one.
  MonoObject* tool = F<MonoObject*>(step, A.stepTool);
  MonoObject* selected = F<MonoObject*>(g, A.hcSelected);
  if (!tool) tool = selected;
  if (!tool) {
    uintptr_t tn = 0;
    MonoObject** tools = Items(F<MonoArray*>(g, A.hcTools), &tn);
    for (uintptr_t i = 0; i < tn && !tool; ++i)
      if (Alive(tools[i])) tool = tools[i];
  }
  if (!tool || now < P.nextAction) return 0;
  if (tool != selected) {
    ReleaseHeld();
    if (!CallPointer(A.toolClick, tool) || F<MonoObject*>(g, A.hcSelected) != tool) {
      void* args[] = {tool};
      Invoke(A.hcSelect, g, args);
    }
    P.nextAction = now + 0.35;
    return 1;
  }
  MonoObject* held = P.held ? Held(P.held) : nullptr;
  if (held == zone && F<bool>(zone, A.itemPressed)) return 0;  // holding the right spot: it fills by itself
  ReleaseHeld();
  if (!CallPointer(A.itemDown, zone)) return 0;
  P.held = Hold(zone);
  P.nextAction = now + 0.35;
  return 1;
}

int PlayMarbles(MonoObject* g, double now) {
  if (F<bool>(g, A.mbPaused) || F<bool>(g, A.mbResult)) return 0;
  uintptr_t n = 0;
  MonoObject** items = Items(F<MonoArray*>(g, A.mbItems), &n);
  std::unordered_map<MonoObject*, double> seen;
  int inputs = 0;
  for (uintptr_t i = 0; i < n; ++i) {
    MonoObject* it = items[i];
    if (!it || !Active(it)) continue;
    MonoClass* k = ClassOf(it);
    const bool click = IsSubclassOf(k, A.clickItem);
    if (!click && !IsSubclassOf(k, A.dragItem)) continue;
    if (F<bool>(it, click ? A.clickFinished : A.dragCompleted)) continue;
    auto old = P.seen.find(it);
    const double first = old != P.seen.end() ? old->second : now;
    seen[it] = first;
    const double age = now - first - 0.3;  // reaction time
    if (age < 0) continue;
    if (click) {
      if (now - P.lastInput < 0.15) continue;  // one tap at a time
      if (Call(A.clickHit, it)) {
        P.lastInput = now;
        ++inputs;
      }
      continue;
    }
    // Pull the slider to its end over 0.35 s; the marble counts itself once it's there.
    MonoObject* slider = F<MonoObject*>(it, A.dragSlider);
    if (!Alive(slider)) continue;
    float value = static_cast<float>(std::min(1.0, age / 0.35));
    void* args[] = {&value};
    Invoke(A.sliderSet, slider, args);
    if (P.pulled.insert(it).second) ++inputs;
  }
  for (auto it = P.pulled.begin(); it != P.pulled.end();) it = seen.count(*it) ? std::next(it) : P.pulled.erase(it);
  P.seen = std::move(seen);
  return inputs;
}

int PlayNumPad(MonoObject* g, double now) {
  if (F<bool>(g, A.npWon) || F<bool>(g, A.npResult)) return 0;
  if (F<bool>(g, A.npEvaluating)) {  // the game is showing whether the code was right
    P.nextAction = std::max(P.nextAction, now + 0.45);
    return 0;
  }
  if (now - P.since < 1.0 || now < P.nextAction) return 0;
  MonoArray* code = F<MonoArray*>(g, A.npCode);
  const uintptr_t len = ArrayLength(code);
  int typed = 0;
  ListRaw(F<MonoObject*>(g, A.npSelected), &typed);
  if (!len || static_cast<uintptr_t>(typed) >= len) return 0;
  const int digit = ArrayData<int>(code)[typed];
  uintptr_t n = 0;
  MonoObject** buttons = Items(F<MonoArray*>(g, A.npButtons), &n);
  for (uintptr_t i = 0; i < n; ++i) {
    MonoObject* b = buttons[i];
    if (!b || F<bool>(b, A.btnDummy) || F<int>(b, A.btnNumber) != digit || !Active(b)) continue;
    if (!Call(A.btnClick, b)) return 0;
    P.nextAction = now + 0.45;
    return 1;
  }
  P.nextAction = now + 1.0;  // no button for that digit on screen; look again in a moment
  return 0;
}

int PlayRummage(MonoObject* g, double now) {
  if (F<bool>(g, A.rtClicked) || !F<MonoObject*>(g, A.rtContainer) || now - P.since < 1.5) return 0;
  return Call(A.rtTarget, g) ? 1 : 0;
}

}  // namespace

// ---------------------------------------------------------------------------------------------
// Public
// ---------------------------------------------------------------------------------------------
int Resolve() {
  A.cachedPtr = Off(FindClass("UnityEngine", "Object"), "m_CachedPtr");
  A.gameObject = FindMethod(FindClass("UnityEngine", "Component"), "get_gameObject", 0);
  A.activeInHierarchy = FindMethod(FindClass("UnityEngine", "GameObject"), "get_activeInHierarchy", 0);
  A.time = FindMethod(FindClass("UnityEngine", "Time"), "get_time", 0);
  MonoClass* slider = FindClass("UnityEngine.UI", "Slider");
  A.sliderSet = FindMethod(slider, "set_value", 1);
  const bool unity = A.cachedPtr >= 0 && A.gameObject && A.activeInHierarchy && A.time;
  LOG("minigames: unity=%d (ptr=%d go=%d active=%d time=%d slider=%d)", unity, A.cachedPtr, !!A.gameObject,
      !!A.activeInHierarchy, !!A.time, !!A.sliderSet);

  // Tug of War
  {
    MonoClass* k = A.tow = FindClass("_Game.MiniGames.TugOfWarMiniGame", "TugOfWarMiniGame");
    A.towProgress = Off(k, "_progress");
    A.towFull = Off(k, "_progressFull");
    A.towResult = Off(k, "_resultInvoked");
    A.towWon = Off(k, "_won");
    A.towPaused = Off(k, "_isPaused");
    A.towDialogue = Off(k, "_dialoguePaused");
    A.towRival = Off(k, "_rivalProgress");
    A.towRivalFull = Off(k, "_rivalFull");
    A.towSlider = Off(k, "_sliderValue");
    A.towVelocity = Off(k, "_sliderVelocity");
    A.towZone = Off(k, "_requiredZoneValue");
    A.towFriction = Off(k, "_friction");
    A.towTriggers = Off(k, "_progressTriggers");
    MonoClass* t = FindClass("_Game.MiniGames.TugOfWarMiniGame", "TugOfWarProgressTrigger");
    A.towThreshold = Off(t, "threshold");
    A.towFired = Off(t, "fired");
    A.towClick = FindMethod(k, "OnButtonClicked", 0);
    A.towOk = unity && All({A.towProgress, A.towFull, A.towResult, A.towWon, A.towPaused, A.towDialogue, A.towRival,
                            A.towRivalFull, A.towSlider, A.towVelocity, A.towZone, A.towFriction, A.towTriggers,
                            A.towThreshold, A.towFired}) &&
              A.towClick;
  }
  // Red Light Green Light
  {
    MonoClass* k = A.rl = FindClass("_Game.MiniGames.RedLightGreenLight", "RedLightGreenLightMiniGame");
    A.rlProgress = Off(k, "_progress");
    A.rlFull = Off(k, "_progressFull");
    A.rlFinished = Off(k, "_gameFinished");
    A.rlWon = Off(k, "_won");
    A.rlPaused = Off(k, "_isPaused");
    A.rlDialogue = Off(k, "_dialoguePaused");
    A.rlRed = Off(k, "_redLight");
    A.rlPhase = Off(k, "_lightPhase");
    A.rlGrace = Off(k, "_redGraceUntil");
    A.rlMistakes = Off(k, "_mistakesLeft");
    A.rlFillSpeed = Off(k, "_fillSpeedArg");
    A.rlSpeed = Off(k, "CurrentSpeed");
    A.rlDirection = Off(k, "Direction");
    A.rlTriggers = Off(k, "progressTriggers");
    MonoClass* t = FindClass("_Game.MiniGames.RedLightGreenLight", "ProgressTrigger");
    A.rlThreshold = Off(t, "threshold");
    A.rlFired = Off(t, "fired");
    A.rlOk = unity && All({A.rlProgress, A.rlFull, A.rlFinished, A.rlWon, A.rlPaused, A.rlDialogue, A.rlRed, A.rlPhase,
                           A.rlGrace, A.rlMistakes, A.rlFillSpeed, A.rlSpeed, A.rlDirection, A.rlTriggers,
                           A.rlThreshold, A.rlFired});
  }
  // Honeycomb
  {
    const char* ns = "_Game.MiniGames.HoneyComb";
    MonoClass* k = A.hc = FindClass(ns, "HoneyCombMiniGame");
    A.hcPaused = BackingOff(k, "IsPaused");
    A.hcDialogue = Off(k, "_dialoguePaused");
    A.hcStep = BackingOff(k, "CurrentStepIndex");
    A.hcProgress = BackingOff(k, "Progress");
    A.hcSelected = BackingOff(k, "SelectedTool");
    A.hcSequence = Off(k, "_sequence");
    A.hcTools = Off(k, "_tools");
    A.hcPhases = Off(k, "_phaseElements");
    A.hcPhaseIndex = Off(k, "_currentPhaseIndex");
    A.hcFinish = Off(k, "_finishGame");
    A.hcCompleted = Off(k, "_completed");
    A.hcCompletion = Off(k, "_completionProgress");
    MonoClass* step = FindClass(ns, "HoneyCombStep");
    A.stepZone = Off(step, "zone");
    A.stepTool = Off(step, "tool");
    A.phaseProgress = Off(FindClass(ns, "HoneyCombPhaseElement"), "progress");
    MonoClass* item = FindClass(ns, "BaseHoneyCombItem");
    A.itemPressed = Off(item, "_pressed");
    A.itemDown = FindMethod(item, "OnPointerDown", 1);
    A.itemUp = FindMethod(item, "OnPointerUp", 1);
    A.toolClick = FindMethod(FindClass(ns, "HoneyCombTool"), "OnPointerClick", 1);
    A.hcAddStep = FindMethod(k, "AddStepProgress", 1);
    A.hcWeighted = FindMethod(k, "GetWeightedProgress", 0);
    A.hcSelect = FindMethod(k, "SelectTool", 1);
    A.hcOk = unity && All({A.hcPaused, A.hcDialogue, A.hcStep, A.hcProgress, A.hcSelected, A.hcSequence, A.hcTools,
                           A.hcPhases, A.hcPhaseIndex, A.hcFinish, A.hcCompleted, A.hcCompletion, A.stepZone, A.stepTool,
                           A.phaseProgress, A.itemPressed}) &&
             AllM({A.itemDown, A.itemUp, A.toolClick, A.hcAddStep, A.hcWeighted, A.hcSelect});
  }
  // Marbles
  {
    const char* ns = "_Game.MiniGames.HoneyComb";
    MonoClass* k = A.mb = FindClass(ns, "MarblesMiniGame");
    A.mbSucceeded = Off(k, "_succeeded");
    A.mbCount = Off(k, "_spawnCount");
    A.mbFailed = Off(k, "_failed");
    A.mbAttempts = Off(k, "_failAttempts");
    A.mbSpawned = Off(k, "_spawned");
    A.mbResult = Off(k, "_resultInvoked");
    A.mbPaused = Off(k, "_isPaused");
    A.mbDialogue = Off(k, "_dialoguePaused");
    A.mbItems = Off(k, "_spawnedItems");
    A.mbSucceed = FindMethod(k, "OnItemSucceeded", 1);
    A.mbLives = FindMethod(k, "UpdateLivesView", 0);
    A.clickItem = FindClass(ns, "ClickItemUI");
    A.dragItem = FindClass(ns, "DragItemUI");
    A.clickFinished = Off(A.clickItem, "_isFinished");
    A.clickHit = FindMethod(A.clickItem, "OnSuccessClick", 0);
    A.dragCompleted = Off(A.dragItem, "_completed");
    A.dragSlider = Off(A.dragItem, "_slider");
    A.mbOk = unity && A.sliderSet &&
             All({A.mbSucceeded, A.mbCount, A.mbFailed, A.mbAttempts, A.mbSpawned, A.mbResult, A.mbPaused,
                  A.mbDialogue, A.mbItems, A.clickFinished, A.dragCompleted, A.dragSlider}) &&
             AllM({A.mbSucceed, A.mbLives, A.clickHit}) && A.clickItem && A.dragItem;
  }
  // Numpad Puzzle
  {
    const char* ns = "_Game.MiniGames.NumPadPuzzle";
    MonoClass* k = A.np = FindClass(ns, "NumPadPuzzleMiniGame");
    A.npCode = Off(k, "_code");
    A.npWon = Off(k, "_won");
    A.npResult = Off(k, "_resultInvoked");
    A.npEvaluating = Off(k, "_evaluating");
    A.npSelected = Off(k, "_selected");
    A.npButtons = Off(k, "_buttons");
    MonoClass* b = FindClass(ns, "NumPadsButtonItemUI");
    A.btnNumber = Off(b, "_number");
    A.btnDummy = Off(b, "_isDummy");
    A.btnClick = FindMethod(b, "HandleClick", 0);
    A.npOk = unity && All({A.npCode, A.npWon, A.npResult, A.npEvaluating, A.npSelected, A.npButtons, A.btnNumber,
                           A.btnDummy}) &&
             A.btnClick;
  }
  // Rummage Through
  {
    MonoClass* k = A.rt = FindClass("_Game.MiniGames.RummageThrough", "RummageThroughMiniGame");
    A.rtClicked = Off(k, "_targetIsClicked");
    A.rtContainer = Off(k, "_activeContainer");
    A.rtTarget = FindMethod(k, "OnTargetClicked", 0);
    A.rtOk = unity && All({A.rtClicked, A.rtContainer}) && A.rtTarget;
  }
  LOG("minigames: tug of war=%d red light=%d honeycomb=%d marbles=%d numpad=%d rummage=%d", A.towOk, A.rlOk, A.hcOk,
      A.mbOk, A.npOk, A.rtOk);
  return A.towOk + A.rlOk + A.hcOk + A.mbOk + A.npOk + A.rtOk;
}

State Inspect(MonoObject* g) {
  State s;
  if (!g) return s;
  s.kind = KindOf(g);
  s.name = NameOf(s.kind);
  s.known = Known(s.kind);
  if (!s.known) return s;
  char buf[96];
  buf[0] = 0;
  switch (s.kind) {
    case Kind::TugOfWar:
      s.finished = F<bool>(g, A.towResult);
      s.won = F<bool>(g, A.towWon);
      s.paused = F<bool>(g, A.towPaused);
      s.storyPause = F<bool>(g, A.towDialogue);
      s.progress = F<float>(g, A.towProgress);
      snprintf(buf, sizeof(buf), "Opponent %d%%", static_cast<int>(F<float>(g, A.towRival) * 100.f + 0.5f));
      break;
    case Kind::RedLight: {
      s.finished = F<bool>(g, A.rlFinished);
      s.won = F<bool>(g, A.rlWon);
      s.paused = F<bool>(g, A.rlPaused);
      s.storyPause = F<bool>(g, A.rlDialogue);
      s.progress = F<float>(g, A.rlProgress);
      const int phase = F<int>(g, A.rlPhase);
      const char* light = phase == kGreen ? "Green light" : phase == kWarning ? "Warning" : phase == kRed ? "Red light" : "";
      const int left = F<int>(g, A.rlMistakes);
      if (*light) snprintf(buf, sizeof(buf), "%s \xC2\xB7 %d mistake%s left", light, left, left == 1 ? "" : "s");
      break;
    }
    case Kind::Honeycomb: {
      s.finished = F<bool>(g, A.hcFinish);
      s.won = F<bool>(g, A.hcCompleted);
      s.paused = F<bool>(g, A.hcPaused);
      s.storyPause = F<bool>(g, A.hcDialogue);
      s.progress = F<float>(g, A.hcProgress);
      const int len = static_cast<int>(ArrayLength(F<MonoArray*>(g, A.hcSequence)));
      if (len > 0) snprintf(buf, sizeof(buf), "Step %d of %d", std::min(F<int>(g, A.hcStep) + 1, len), len);
      break;
    }
    case Kind::Marbles: {
      const int hit = F<int>(g, A.mbSucceeded), count = F<int>(g, A.mbCount);
      s.finished = F<bool>(g, A.mbResult);
      s.won = s.finished && hit >= count;
      s.paused = F<bool>(g, A.mbPaused);
      s.storyPause = F<bool>(g, A.mbDialogue);
      s.progress = count > 0 ? std::clamp(static_cast<float>(hit) / count, 0.f, 1.f) : 0.f;
      const int left = std::max(0, F<int>(g, A.mbAttempts) - F<int>(g, A.mbFailed));
      snprintf(buf, sizeof(buf), "%d of %d hit \xC2\xB7 %d miss%s left", hit, count, left, left == 1 ? "" : "es");
      break;
    }
    case Kind::NumPad: {
      MonoArray* code = F<MonoArray*>(g, A.npCode);
      const uintptr_t len = ArrayLength(code);
      s.won = F<bool>(g, A.npWon);
      s.finished = s.won || F<bool>(g, A.npResult) || len == 0;
      std::string digits;
      for (uintptr_t i = 0; i < len && i < 32; ++i) digits += static_cast<char>('0' + ArrayData<int>(code)[i] % 10);
      if (!digits.empty()) snprintf(buf, sizeof(buf), "Code %s", digits.c_str());
      break;
    }
    case Kind::Rummage:
      s.finished = s.won = F<bool>(g, A.rtClicked);
      if (!F<MonoObject*>(g, A.rtContainer)) s.finished = true;
      snprintf(buf, sizeof(buf), "Find the hidden item");
      break;
    default: break;
  }
  if (s.progress >= 0.f) s.progress = std::clamp(s.progress, 0.f, 1.f);
  s.detail = buf;
  return s;
}

void WinStep(MonoObject* g) {
  const State s = Inspect(g);
  if (!s.known || s.finished || s.paused) return;
  switch (s.kind) {
    case Kind::TugOfWar: {
      if (F<bool>(g, A.towRivalFull)) return;  // already lost
      // Keep the slider in the zone (so the bar rises on its own) and the opponent at the start.
      F<float>(g, A.towSlider) = F<float>(g, A.towZone);
      F<float>(g, A.towVelocity) = 0.f;
      F<float>(g, A.towRival) = 0.f;
      FillBar(F<float>(g, A.towProgress), F<bool>(g, A.towFull),
              NextTrigger(F<MonoArray*>(g, A.towTriggers), A.towThreshold, A.towFired));
      break;
    }
    case Kind::RedLight:
      F<float>(g, A.rlGrace) = TimeNow() + 1.f;  // nobody gets caught while it fills
      FillBar(F<float>(g, A.rlProgress), F<bool>(g, A.rlFull),
              NextTrigger(F<MonoArray*>(g, A.rlTriggers), A.rlThreshold, A.rlFired));
      break;
    case Kind::Honeycomb: {
      // Steps of 0.1 spot, up to one spot per tick, stopping at the next story point (the game plays
      // one story point per frame, so filling past two at once would start both lines together).
      uintptr_t pn = 0;
      MonoObject** phases = Items(F<MonoArray*>(g, A.hcPhases), &pn);
      const int pi = F<int>(g, A.hcPhaseIndex);
      const float nextPhase =
          pi >= 0 && static_cast<uintptr_t>(pi) < pn && phases[pi] ? F<float>(phases[pi], A.phaseProgress) : 2.f;
      const float completion = F<float>(g, A.hcCompletion);
      auto progress = [&] {
        const float w = InvokeValue<float>(A.hcWeighted, g);
        return completion > 0.f ? std::clamp(w / completion, 0.f, 1.f) : 0.f;
      };
      const int len = static_cast<int>(ArrayLength(F<MonoArray*>(g, A.hcSequence)));
      if (progress() >= nextPhase) return;  // the game plays that story point on its next frame
      for (int i = 0; i < 10 && F<int>(g, A.hcStep) < len; ++i) {
        float delta = 0.1f;
        void* args[] = {&delta};
        Invoke(A.hcAddStep, g, args);
        const float p = progress();
        if (p >= nextPhase || p >= 1.f) break;
      }
      break;
    }
    case Kind::Marbles:
      TakeBackMisses(g);
      if (F<int>(g, A.mbSucceeded) < F<int>(g, A.mbCount)) {
        bool drag = false;
        void* args[] = {&drag};
        Invoke(A.mbSucceed, g, args);  // one marble per tick; a story point pauses the game in here
      }
      break;
    case Kind::NumPad:
      F<bool>(g, A.npWon) = true;  // the game checks this every frame and finishes with a win
      break;
    case Kind::Rummage:
      F<bool>(g, A.rtClicked) = true;
      break;
    default: break;
  }
}

bool NoFailStep(MonoObject* g) {
  const State s = Inspect(g);
  if (!s.known) return false;
  switch (s.kind) {
    case Kind::TugOfWar:
      // The opponent's bar is the timer: when it fills, the run is lost. Keep it at the start.
      if (!s.finished && !F<bool>(g, A.towRivalFull)) F<float>(g, A.towRival) = 0.f;
      return true;
    case Kind::RedLight:
      // Moving on a red light only counts after a short grace; keep the grace going.
      if (!s.finished) F<float>(g, A.rlGrace) = TimeNow() + 1.f;
      return true;
    case Kind::Marbles:
      if (!s.finished) TakeBackMisses(g);
      return true;
    default: return false;  // Honeycomb, Numpad and Rummage can't be lost
  }
}

int PlayFrame(MonoObject* g, double now, float dt) {
  const State s = Inspect(g);
  if (!g || !s.known) {
    if (P.game) NewRun(nullptr, now);
    return 0;
  }
  if (g != P.game || (P.wasFinished && !s.finished)) NewRun(g, now);
  P.wasFinished = s.finished;
  if (s.finished) {
    ReleaseHeld();
    return 0;
  }
  switch (s.kind) {
    case Kind::TugOfWar: return PlayTugOfWar(g, now);
    case Kind::RedLight: return PlayRedLight(g, now, dt);
    case Kind::Honeycomb: return PlayHoneycomb(g, now);
    case Kind::Marbles: return PlayMarbles(g, now);
    case Kind::NumPad: return PlayNumPad(g, now);
    case Kind::Rummage: return PlayRummage(g, now);
    default: return 0;
  }
}

void StopPlaying() {
  ReleaseHeld();
  P = Play{};
}

}  // namespace mod::minigames
