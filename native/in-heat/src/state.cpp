#include "state.h"

#include <cstdio>
#include <cstring>
#include <deque>

namespace mod {

Settings g_settings;
std::atomic<bool> g_menuOpen{false};

namespace {
std::mutex g_snapMutex;
Snapshot g_snap;
std::mutex g_actionMutex;
std::deque<std::pair<Action, std::string>> g_actions;

// Names used in settings.ini, in Feature order.
const char* const kKeys[F_Count] = {
    "auto_hazards", "auto_threats", "auto_doors", "infinite_sanity", "infinite_energy", "anti_corruption",
    "smart_assignment", "auto_cleaning", "auto_fuse", "auto_bomb", "infinite_psych", "dating_unlock",
    "auto_minigames", "level_unlock", "level_reset", "media_unlock", "gallery_unlock", "fps_unlock",
    "fps_counter", "game_info", "unlimited_microwave", "infinite_patience", "calm_staff", "no_noise",
    "arcade_fuses", "arcade_bomb", "arcade_attacks"};

std::wstring SettingsPath() { return DataDir() + L"\\settings.ini"; }
}  // namespace

std::mutex& SnapshotMutex() { return g_snapMutex; }
Snapshot& SnapshotRef() { return g_snap; }

Snapshot GetSnapshot() {
  std::lock_guard<std::mutex> lock(g_snapMutex);
  return g_snap;
}

void Toast(const std::string& text) {
  LOG("%s", text.c_str());
  EditSnapshot([&](Snapshot& s) {
    s.toast = text;
    s.toastTime = Now();
    ++s.toastSerial;
  });
}

void LoadSettings() {
  FILE* f = _wfopen(SettingsPath().c_str(), L"r");
  if (!f) return;
  char line[256];
  while (fgets(line, sizeof(line), f)) {
    char key[128];
    int value = 0;
    if (sscanf_s(line, "%127[^=]=%d", key, static_cast<unsigned>(sizeof(key)), &value) != 2) continue;
    for (int i = 0; i < F_Count; ++i)
      if (strcmp(key, kKeys[i]) == 0) g_settings.on[i] = value != 0;
    if (strcmp(key, "fps_corner") == 0) g_settings.fpsCorner = value & 3;
    if (strcmp(key, "fps_target") == 0) g_settings.fpsTarget = value < 0 ? 0 : value;
    if (strcmp(key, "info_corner") == 0) g_settings.infoCorner = value & 3;
    if (strcmp(key, "menu_x") == 0) g_settings.menuX = value;
    if (strcmp(key, "menu_y") == 0) g_settings.menuY = value;
  }
  fclose(f);
}

void SaveSettings() {
  FILE* f = _wfopen(SettingsPath().c_str(), L"w");
  if (!f) return;
  for (int i = 0; i < F_Count; ++i) fprintf(f, "%s=%d\n", kKeys[i], g_settings.on[i].load() ? 1 : 0);
  fprintf(f, "fps_corner=%d\nfps_target=%d\ninfo_corner=%d\nmenu_x=%d\nmenu_y=%d\n", g_settings.fpsCorner.load(),
          g_settings.fpsTarget.load(), g_settings.infoCorner.load(), g_settings.menuX.load(), g_settings.menuY.load());
  fclose(f);
}

void PostAction(Action a, const std::string& arg) {
  std::lock_guard<std::mutex> lock(g_actionMutex);
  g_actions.emplace_back(a, arg);
}

bool PopAction(Action& a, std::string& arg) {
  std::lock_guard<std::mutex> lock(g_actionMutex);
  if (g_actions.empty()) return false;
  a = g_actions.front().first;
  arg = g_actions.front().second;
  g_actions.pop_front();
  return true;
}

}  // namespace mod
