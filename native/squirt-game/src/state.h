// State shared between the game thread (features) and the render thread (menu).
#pragma once
#include "common.h"

namespace mod {

enum Feature : int {
  F_WinMinigame,  // action: win the minigame being played
  F_AutoWin,      // win every minigame shortly after it starts
  F_AutoPlay,     // plays the current minigame with the player's inputs
  F_NoFail,       // the minigame can't be lost (Tug of War timer, Red Light catches, Marbles misses)
  F_Gallery,      // open every gallery scene, minigame replay and picture
  F_Player,       // the hearts and score editor (availability only)
  F_FpsUnlock,
  F_FpsCounter,
  F_GameInfo,
  // New features go at the end so settings.ini stays compatible.
  F_Count
};

struct Settings {
  std::atomic<bool> on[F_Count]{};
  std::atomic<int> fpsCorner{1};  // 0 top-left, 1 top-right, 2 bottom-left, 3 bottom-right
  std::atomic<int> fpsTarget{0};  // 0 = unlimited
  std::atomic<int> infoCorner{0};
  std::atomic<int> menuX{-1}, menuY{-1};  // menu window position in pixels, -1 = centred
};
extern Settings g_settings;
void LoadSettings();
void SaveSettings();

// arg formats: AddHearts "girl id|amount", AddScore "amount".
enum class Action { WinMinigame, AddHearts, AddScore, RefreshPlayer };
void PostAction(Action a, const std::string& arg = {});
bool PopAction(Action& a, std::string& arg);

struct GirlEntry {
  std::string id;  // the game's id, also its display name ("Cassie")
  int hearts = 0;
};

// Why a feature isn't doing anything right now (shown under its toggle).
enum class Avail : uint8_t { Unknown, Missing, Idle, Active };

// Snapshot::minigameState
constexpr int kMgNone = -1, kMgPlaying = 1, kMgDone = 2, kMgPaused = 4;

struct Snapshot {
  bool gameFound = false;     // the Mono runtime is loaded
  bool runtimeReady = false;  // game scripts loaded + classes resolved
  bool mainThread = false;    // main-thread hook is ticking
  bool inGame = false;        // a story is running (not the title screen or a loading screen)
  bool replay = false;        // ... and it's a gallery replay (the game throws its changes away)
  std::string minigame;       // name of the minigame on screen, empty if none
  int minigameState = kMgNone;
  bool won = false;           // kMgDone: the result is a win
  bool storyPause = false;    // kMgPaused because a story line is playing (not a menu)
  bool winning = false;       // Win or Auto-win is finishing this minigame
  float progress = -1.f;      // the minigame's progress bar, 0..1, -1 if it has none
  std::string detail;         // one more fact for the info overlay ("Code 4821", "Red light", ...)
  int score = -1;
  std::vector<GirlEntry> girls;
  Avail avail[F_Count]{};
  int count[F_Count]{};       // how many times each feature acted this session
  std::string note[F_Count];  // replaces a feature's "waiting" text while it can't act, if set
  std::string toast;
  double toastTime = 0;
  int toastSerial = 0;
};

Snapshot GetSnapshot();
// Edits the shared snapshot under its lock.
template <class Fn>
void EditSnapshot(Fn&& fn);
void Toast(const std::string& text);

// Implementation detail for EditSnapshot.
std::mutex& SnapshotMutex();
Snapshot& SnapshotRef();
template <class Fn>
void EditSnapshot(Fn&& fn) {
  std::lock_guard<std::mutex> lock(SnapshotMutex());
  fn(SnapshotRef());
}

// Render thread -> game thread: the menu is open (game thread frees the cursor, pauses the minigame
// and blocks game clicks).
extern std::atomic<bool> g_menuOpen;

}  // namespace mod
