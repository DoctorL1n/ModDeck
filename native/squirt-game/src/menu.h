#pragma once

namespace mod::menu {

// Call once after ImGui::CreateContext() (loads fonts, builds the style).
void Setup(float scale);
// Rebuilds the style for a new UI scale (backbuffer height / 1080).
void Rescale(float scale);
// Draws the menu (when open or animating) and the overlays. Call between NewFrame and Render.
void Draw(float dt);

bool IsOpen();   // the menu wants input (open, or opening)
bool Visible();  // anything of the menu is on screen (includes the close animation)
void Toggle();
void SetFps(float fps);

}  // namespace mod::menu
