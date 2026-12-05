// The six minigames: what each one is doing, and how Win, No fail and Autoplay drive it.
// Everything here runs on Unity's main thread.
//
// Win never skips the story: every minigame pauses at set points of its progress bar to play a story
// line (the scene moves on there). Win fills the bar up to the next of those points, waits until the
// player has clicked through the line, and goes on, so the result is a normal win.
#pragma once
#include "mono.h"

namespace mod::minigames {

enum class Kind { None, TugOfWar, RedLight, Honeycomb, Marbles, NumPad, Rummage };

// Resolves the minigames' classes and fields. Logs what it found. Returns how many minigames it knows.
int Resolve();

struct State {
  Kind kind = Kind::None;
  const char* name = "";    // "Tug of War"; empty for a minigame the mod doesn't know
  bool known = false;       // the mod can read and drive this minigame
  bool finished = false;    // the result is in
  bool won = false;         // ... and it's a win
  bool paused = false;      // a story line or a menu is showing over it
  bool storyPause = false;  // paused for a story line
  float progress = -1.f;    // its progress bar, 0..1, -1 if it has none
  std::string detail;       // one short fact for the info overlay
};
State Inspect(MonoObject* game);

// Win: one step toward the win, called every tick until the result is in. Waits while the minigame is
// paused and never fills past a story point it hasn't played yet.
void WinStep(MonoObject* game);
// No fail, one tick: keeps a running minigame from being lost. True if this minigame can be lost at all.
bool NoFailStep(MonoObject* game);
// Autoplay, one frame (Time.deltaTime = dt): the inputs a player would give. Returns how many it gave.
int PlayFrame(MonoObject* game, double now, float dt);
// Lets go of anything Autoplay holds (Honeycomb's pressed spot). Call when Autoplay stops.
void StopPlaying();

}  // namespace mod::minigames
