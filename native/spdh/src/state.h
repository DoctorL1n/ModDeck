// State shared between the game thread (features) and the render thread (menu).
#pragma once
#include "common.h"

namespace mod {

enum Feature : int {
  F_WinMinigame,   // action: win the minigame being played
  F_AutoWin,       // win every minigame shortly after it starts
  F_NoDamage,      // rhythm game: HP stays full
  F_UltimateReady, // rhythm game: the Ultimate meter stays full
  F_Gallery,       // show every gallery scene and art card
  F_Player,        // the stats and items editor (availability only)
  F_FpsUnlock,
  F_FpsCounter,
  F_GameInfo,
  // New features go at the end so settings.ini stays compatible.
  F_AutoPlay,      // plays the current minigame (the ones autoplay.cpp knows)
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

// arg formats: AddItem "guid|amount", SetStat "name|value".
enum class Action { WinMinigame, AddItem, SetStat, RefreshPlayer };
void PostAction(Action a, const std::string& arg = {});
bool PopAction(Action& a, std::string& arg);

struct StatEntry {
  std::string name;
  int value = 0;
};

struct ItemEntry {
  std::string guid, name;
  long long owned = 0;
  int stackMax = 1;  // 1 = not stackable
};

// Why a feature isn't doing anything right now (shown under its toggle).
enum class Avail : uint8_t { Unknown, Missing, Idle, Active };

struct Snapshot {
  bool gameFound = false;     // the Mono runtime is loaded
  bool runtimeReady = false;  // game scripts loaded + classes resolved
  bool mainThread = false;    // main-thread hook is ticking
  bool inGame = false;        // a save is loaded (not on the title screen)
  std::string minigame;       // name of the minigame being played, empty if none
  int minigameState = -1;     // MiniGameStates: 0 Off, 1 Play, 2 Win, 3 Fail, 4 Paused, 5 Loading
  int hp = -1, hpMax = -1;    // rhythm game
  int ultimate = -1, ultimateMax = -1;
  int score = -1;
  std::vector<StatEntry> stats;
  std::vector<ItemEntry> items;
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

// Render thread -> game thread: the menu is open (game thread frees the cursor and blocks game clicks).
extern std::atomic<bool> g_menuOpen;

}  // namespace mod
