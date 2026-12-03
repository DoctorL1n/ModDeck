#pragma once

namespace mod::render {

// Hooks DXGI Present/ResizeBuffers (D3D11, and D3D12 once the game has loaded d3d12.dll) and the
// input functions the menu needs. Safe to call repeatedly: later calls only add hooks that are
// still missing (the init thread calls it again for a while in case Direct3D 12 loads late).
// Called from the init thread after MH_Initialize().
bool Install();

// 11 or 12 once the menu's Direct3D backend is running, 0 before that.
int ActiveApi();
// True once the game has presented a DXGI frame (so it renders with Direct3D, not Vulkan or OpenGL).
bool PresentSeen();

}  // namespace mod::render
