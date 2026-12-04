// Autoplay: plays the current minigame with the inputs a player would give (lane buttons, taps,
// charge and release), at the right moment. Runs every frame on Unity's main thread.
#pragma once
#include "mono.h"

namespace mod::autoplay {

// Resolves the minigames' classes once. Logs what it found. False if no minigame can be played.
bool Resolve();

// True if autoplay can play the minigame run by this controller (MiniGamesController.MiniGameInPlay()).
bool Supports(MonoObject* ctrl);

// One frame. `on` is the setting; when it goes off, held buttons are released.
// ctrl/data/state: the current minigame's controller, its data and its MiniGameStates value.
// Returns how many inputs it gave this frame.
int Frame(bool on, MonoObject* ctrl, MonoObject* data, int state, double now);

}  // namespace mod::autoplay
