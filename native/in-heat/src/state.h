// State shared between the game thread (features) and the render thread (menu).
#pragma once
#include "common.h"

namespace mod {

enum Feature : int {
  F_AutoHazards,
  F_AutoThreats,
  F_AutoDoors,
  F_InfSanity,
  F_InfEnergy,
  F_AntiCorruption,
  F_SmartAssign,
  F_AutoClean,
  F_AutoFuse,
  F_AutoBomb,
  F_InfPsych,
  F_DatingUnlock,
  F_AutoMinigames,
  F_LevelUnlock,
  F_LevelReset,
  F_MediaUnlock,
  F_GalleryUnlock,
  F_FpsUnlock,
  F_FpsCounter,
  F_GameInfo,
  // Added in 0.3.0. New features go at the end so settings.ini stays compatible.
  F_UnlimitedMicrowave,
  F_InfPatience,
  F_CalmStaff,
  F_NoNoise,
  F_ArcadeFuses,
  F_ArcadeBomb,
  F_ArcadeAttacks,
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

enum class Action { UnlockDates, UnlockLevels, UnlockMedia, ResetLevel, ResetAllLevels, RefreshLevels, SkipHour };
void PostAction(Action a, const std::string& arg = {});
bool PopAction(Action& a, std::string& arg);

struct LevelEntry {
  std::string guid, name, group;
  int number = 0;
  bool unlocked = false, completed = false, alwaysAvailable = false;
};

// Why a feature isn't doing anything right now (shown under its toggle).
enum class Avail : uint8_t { Unknown, Missing, Idle, Active };

struct Snapshot {
  bool gameFound = false;     // GameAssembly.dll present
  bool runtimeReady = false;  // il2cpp ready + classes resolved
  bool mainThread = false;    // main-thread hook is ticking
  std::string mode;           // "Security Office", "Nightclub", "Arcade" or empty on menus
  std::string level;          // level/night name
  int hour = -1;              // in-game clock hour (0-23)
  int totalHours = 0;
  bool canSkipHour = false;   // a level clock is running
  float elapsed = 0, duration = 0;
  float sanity = -1, energy = -1, psych = -1, corruption = -1, noise = -1;
  Avail avail[F_Count]{};
  int count[F_Count]{};       // how many times each feature acted this session
  std::vector<LevelEntry> levels;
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

// Render thread -> game thread: the menu is open (game thread frees the cursor).
extern std::atomic<bool> g_menuOpen;

}  // namespace mod
