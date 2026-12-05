#pragma once

namespace mod::game {

// Called once from the init thread (attached to il2cpp) after the runtime is ready.
// Resolves the game's classes and hooks a few main-thread methods; all features run from there.
bool Setup();

// Unity's graphics API (UnityEngine.Rendering.GraphicsDeviceType: 2 Direct3D 11, 18 Direct3D 12,
// 21 Vulkan, 17 OpenGL Core), read on the game's main thread the first time it ticks.
// -1 until then (a first start can take a minute or more), -2 if the mod can't ask Unity.
int GraphicsDevice();

}  // namespace mod::game
