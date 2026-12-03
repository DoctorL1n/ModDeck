#pragma once

namespace mod::game {

// Called once from the init thread (attached to il2cpp) after the runtime is ready.
// Resolves the game's classes and hooks a few main-thread methods; all features run from there.
bool Setup();

}  // namespace mod::game
