// The in-game menu: a dark, draggable window with a sidebar of game modes, a search box and grouped
// panels of rows (label on the left, control on the right). Also draws the FPS counter, the live game
// info overlay and toasts. Runs on the render thread (inside Present).
#include "menu.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

#include "imgui.h"
#include "imgui_internal.h"  // RegisterUserTexture
#include "logo_rgba.h"
#include "state.h"

namespace mod::menu {
namespace {

// ---------------------------------------------------------------------------------------------
// Look
// ---------------------------------------------------------------------------------------------
constexpr uint32_t kSide = 0x0f0b16, kBg = 0x15101e, kPanel = 0x1b1527, kRowHover = 0x231c32, kLine = 0x2a2238,
                   kBorder = 0x30273f, kField = 0x100c18, kActive = 0x211a2f;
constexpr uint32_t kAccent = 0x8b5cf6, kAccentHi = 0xa78bfa, kPink = 0xec4899;
constexpr uint32_t kText = 0xf1edf8, kDim = 0x9d95b0, kFaint = 0x6c6581;
constexpr uint32_t kGreen = 0x34d399, kAmber = 0xfbbf24, kRed = 0xf87171, kOff = 0x2f2842, kWhite = 0xffffff;

// The only text sizes the menu uses. Each size is baked once (see Prewarm), so nothing is
// rasterized while the menu animates.
constexpr float kSmall = 12.5f, kBody = 13.5f, kLabel = 15.f, kTitle = 18.f, kBig = 20.f;

constexpr float kPi = 3.14159265358979f;
constexpr float kOpenTime = 0.22f, kCloseTime = 0.15f, kPageTime = 0.2f;

float S = 1.f;        // UI scale (backbuffer height / 1080)
float g_alpha = 1.f;  // fade applied to every menu colour
float g_dt = 1.f / 60.f;
ImFont* fReg = nullptr;
ImFont* fSemi = nullptr;
ImFont* fBold = nullptr;
bool g_warm = false;
ImTextureData* g_logo[2] = {};  // 48 and 96 px

std::atomic<bool> g_open{false};
float g_openT = 0.f;  // 0 closed .. 1 open, linear in time
int g_page = 0;
float g_pageT = 1.f;  // page change transition, 0 .. 1
float g_navY = -1.f;  // sliding sidebar highlight, pixels from the window top
float g_fps = 0.f;
float g_w = 600.f;  // width of the rows in the content column
bool g_demo = false;
char g_search[64] = {};
ImVec2 g_pos(-1.f, -1.f);  // window top-left; -1 = not placed yet
bool g_dragging = false;
ImVec2 g_dragOffset, g_dragStart;
ImVec2 g_menuMin, g_menuMax;  // last drawn menu rectangle (toasts sit under it)
float g_scrollTarget = 0.f, g_scrollSet = -1.f;
int g_toastSerial = 0;
std::string g_toastText;
double g_toastStart = -100.0;

struct Anim {
  float a = 0.f, b = 0.f;
  bool init = false;
};
std::unordered_map<ImGuiID, Anim> g_anims;
std::unordered_map<ImGuiID, double> g_armed;  // two-click confirm: armed until this time

float EaseOut(float t) {
  t = std::clamp(t, 0.f, 1.f);
  return 1.f - (1.f - t) * (1.f - t) * (1.f - t);
}
// Frame-rate independent exponential approach.
float Approach(float cur, float target, float speed = 16.f) {
  const float next = cur + (target - cur) * (1.f - std::exp(-speed * g_dt));
  return std::abs(next - target) < 0.001f ? target : next;
}

Anim& AnimOf(ImGuiID id, float a0, float b0 = 0.f) {
  Anim& an = g_anims[id];
  if (!an.init) {
    an.a = a0;
    an.b = b0;
    an.init = true;
  }
  return an;
}

ImU32 Col(uint32_t rgb, float a = 1.f) {
  const int alpha = static_cast<int>(std::clamp(a * g_alpha, 0.f, 1.f) * 255.f + 0.5f);
  return IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, alpha);
}
uint32_t Mix(uint32_t x, uint32_t y, float t) {
  t = std::clamp(t, 0.f, 1.f);
  auto ch = [&](int shift) {
    const float a = static_cast<float>((x >> shift) & 0xFF), b = static_cast<float>((y >> shift) & 0xFF);
    return static_cast<uint32_t>(a + (b - a) * t + 0.5f) << shift;
  };
  return ch(16) | ch(8) | ch(0);
}

ImVec2 V(float x, float y) { return ImVec2(x, y); }
ImVec2 Add(ImVec2 a, ImVec2 b) { return ImVec2(a.x + b.x, a.y + b.y); }
float Snap(float v) { return std::floor(v + 0.5f); }

ImVec2 TextSize(ImFont* f, float size, const char* t) { return f->CalcTextSizeA(size * S, FLT_MAX, 0.f, t); }
void Text(ImDrawList* dl, ImFont* f, float size, ImVec2 p, ImU32 c, const char* t) {
  dl->AddText(f, size * S, V(Snap(p.x), Snap(p.y)), c, t);
}
// Shortens text with an ellipsis so it fits maxW.
std::string Fit(ImFont* f, float size, const char* t, float maxW) {
  if (TextSize(f, size, t).x <= maxW) return t;
  const char* ell = "\xE2\x80\xA6";
  const float ew = TextSize(f, size, ell).x;
  std::string s = t;
  while (!s.empty()) {
    while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xC0) == 0x80) s.pop_back();
    if (!s.empty()) s.pop_back();
    while (!s.empty() && s.back() == ' ') s.pop_back();
    if (TextSize(f, size, s.c_str()).x + ew <= maxW) return s + ell;
  }
  return ell;
}
void TextFit(ImDrawList* dl, ImFont* f, float size, ImVec2 p, ImU32 c, const char* t, float maxW) {
  const std::string s = Fit(f, size, t, maxW);
  Text(dl, f, size, p, c, s.c_str());
}

bool ContainsNoCase(const char* hay, const char* needle) {
  if (!*needle) return true;
  for (; *hay; ++hay) {
    const char* h = hay;
    const char* n = needle;
    while (*h && *n && tolower(static_cast<unsigned char>(*h)) == tolower(static_cast<unsigned char>(*n))) ++h, ++n;
    if (!*n) return true;
  }
  return false;
}

// ---------------------------------------------------------------------------------------------
// Icons (line icons drawn with the draw list, so no icon font is needed)
// ---------------------------------------------------------------------------------------------
enum Icon { I_Shield, I_Music, I_Gamepad, I_Heart, I_Star, I_Sliders, I_Search };

void DrawIcon(ImDrawList* dl, Icon icon, ImVec2 c, float r, ImU32 col) {
  const float th = std::max(1.3f, 1.5f * S);
  switch (icon) {
    case I_Shield: {
      const ImVec2 pts[] = {V(c.x, c.y - r),       V(c.x + r * 0.85f, c.y - r * 0.6f), V(c.x + r * 0.72f, c.y + r * 0.22f),
                            V(c.x, c.y + r),       V(c.x - r * 0.72f, c.y + r * 0.22f), V(c.x - r * 0.85f, c.y - r * 0.6f)};
      dl->AddPolyline(pts, 6, col, th, ImDrawFlags_Closed);
      break;
    }
    case I_Music: {
      const float hr = r * 0.26f;
      const ImVec2 h1 = V(c.x - r * 0.45f, c.y + r * 0.62f), h2 = V(c.x + r * 0.55f, c.y + r * 0.42f);
      dl->AddCircle(h1, hr, col, 0, th);
      dl->AddCircle(h2, hr, col, 0, th);
      const ImVec2 t1 = V(h1.x + hr, c.y - r * 0.6f), t2 = V(h2.x + hr, c.y - r * 0.82f);
      dl->AddLine(V(t1.x, h1.y), t1, col, th);
      dl->AddLine(V(t2.x, h2.y), t2, col, th);
      dl->AddLine(t1, t2, col, th);
      break;
    }
    case I_Gamepad: {
      dl->AddRect(V(c.x - r, c.y - r * 0.55f), V(c.x + r, c.y + r * 0.6f), col, r * 0.45f, th);
      const float d = r * 0.26f;
      const ImVec2 dp = V(c.x - r * 0.45f, c.y + r * 0.03f);
      dl->AddLine(V(dp.x - d, dp.y), V(dp.x + d, dp.y), col, th);
      dl->AddLine(V(dp.x, dp.y - d), V(dp.x, dp.y + d), col, th);
      dl->AddCircleFilled(V(c.x + r * 0.38f, c.y - r * 0.08f), r * 0.12f, col);
      dl->AddCircleFilled(V(c.x + r * 0.6f, c.y + r * 0.16f), r * 0.12f, col);
      break;
    }
    case I_Heart: {
      const float lr = r * 0.5f;
      const ImVec2 lc = V(c.x - lr * 0.95f, c.y - r * 0.22f), rc = V(c.x + lr * 0.95f, c.y - r * 0.22f);
      dl->PathLineTo(V(c.x, c.y + r * 0.85f));
      dl->PathArcTo(lc, lr, kPi * 0.75f, kPi * 2.f);
      dl->PathArcTo(rc, lr, kPi, kPi * 2.25f);
      dl->PathStroke(col, th, ImDrawFlags_Closed);
      break;
    }
    case I_Star: {
      ImVec2 pts[10];
      for (int i = 0; i < 10; ++i) {
        const float a = -kPi * 0.5f + i * kPi / 5.f;
        const float rr = (i & 1) ? r * 0.45f : r;
        pts[i] = V(c.x + std::cos(a) * rr, c.y + std::sin(a) * rr + r * 0.06f);
      }
      dl->AddPolyline(pts, 10, col, th, ImDrawFlags_Closed);
      break;
    }
    case I_Sliders: {
      const float knobs[] = {-0.35f, 0.45f, -0.05f};
      for (int i = 0; i < 3; ++i) {
        const float y = c.y + (i - 1) * r * 0.66f;
        const ImVec2 k = V(c.x + knobs[i] * r, y);
        const float kr = r * 0.22f;
        dl->AddLine(V(c.x - r, y), V(k.x - kr, y), col, th);
        dl->AddLine(V(k.x + kr, y), V(c.x + r, y), col, th);
        dl->AddCircle(k, kr, col, 0, th);
      }
      break;
    }
    case I_Search: {
      dl->AddCircle(V(c.x - r * 0.15f, c.y - r * 0.15f), r * 0.62f, col, 0, th);
      dl->AddLine(V(c.x + r * 0.32f, c.y + r * 0.32f), V(c.x + r * 0.8f, c.y + r * 0.8f), col, th);
      break;
    }
  }
}

// ---------------------------------------------------------------------------------------------
// Dragon logo (ModDeck mark) as a user texture
// ---------------------------------------------------------------------------------------------
ImTextureData* MakeTexture(const unsigned char* rgba, int size) {
  ImTextureData* t = IM_NEW(ImTextureData)();
  t->Create(ImTextureFormat_RGBA32, size, size);
  memcpy(t->GetPixels(), rgba, static_cast<size_t>(size) * size * 4);
  t->UseColors = true;
  t->SetStatus(ImTextureStatus_WantCreate);
  ImGui::RegisterUserTexture(t);
  return t;
}

void Logo(ImDrawList* dl, ImVec2 p, float size) {
  ImTextureData* t = size <= 54.f || !g_logo[1] ? g_logo[0] : g_logo[1];
  if (!t) {
    dl->AddCircleFilled(V(p.x + size * 0.5f, p.y + size * 0.5f), size * 0.42f, Col(kAccent));
    return;
  }
  dl->AddImage(t->GetTexRef(), p, V(p.x + size, p.y + size), V(0, 0), V(1, 1), Col(kWhite));
}

// ---------------------------------------------------------------------------------------------
// Widgets
// ---------------------------------------------------------------------------------------------
constexpr float kSwitchW = 36.f, kSwitchH = 20.f;

void DrawSwitch(ImDrawList* dl, ImVec2 p, float on, float hover, bool enabled) {
  const ImVec2 size = V(kSwitchW * S, kSwitchH * S);
  const float r = size.y * 0.5f;
  const float fade = enabled ? 1.f : 0.4f;
  dl->AddRectFilled(p, Add(p, size), Col(Mix(Mix(kOff, 0x3b3352, hover), kAccent, on), fade), r);
  const float kx = p.x + r + on * (size.x - 2 * r);
  dl->AddCircleFilled(V(kx, p.y + r + 0.8f * S), r - 3 * S, Col(0x000000, 0.22f * fade));
  dl->AddCircleFilled(V(kx, p.y + r), r - 3 * S, Col(Mix(0xa69fb9, kWhite, on), fade));
}

enum class Btn { Primary, Ghost, Danger };

// A button that needs two clicks when `confirm` is set: the first arms it for three seconds.
bool Button(const char* id, const char* label, ImVec2 size, bool enabled, Btn style, bool confirm) {
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const bool clicked = ImGui::InvisibleButton(id, size) && enabled;
  const ImGuiID iid = ImGui::GetItemID();
  const bool hovered = ImGui::IsItemHovered() && enabled;
  const bool held = ImGui::IsItemActive() && enabled;
  const double now = ImGui::GetTime();
  auto it = g_armed.find(iid);
  bool armed = it != g_armed.end() && it->second > now;
  bool fire = false;
  if (clicked) {
    if (!confirm || armed) {
      fire = true;
      g_armed.erase(iid);
      armed = false;
    } else {
      g_armed[iid] = now + 3.0;
      armed = true;
    }
  }
  Anim& an = AnimOf(iid, 0.f);
  an.a = Approach(an.a, hovered ? 1.f : 0.f, 18.f);
  an.b = Approach(an.b, armed ? 1.f : 0.f, 18.f);

  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float fade = enabled ? 1.f : 0.4f;
  const ImVec2 b = Add(p, size);
  const float r = 7 * S;
  const float press = held ? 0.82f : 1.f;
  uint32_t textCol = kWhite;
  switch (style) {
    case Btn::Primary:
      dl->AddRectFilled(p, b, Col(Mix(kAccent, kAccentHi, an.a * 0.6f), fade * press), r);
      break;
    case Btn::Ghost:
      dl->AddRectFilled(p, b, Col(Mix(kField, kRowHover, an.a), fade * press), r);
      dl->AddRect(p, b, Col(kBorder, fade), r, 1.f * S);
      textCol = kText;
      break;
    case Btn::Danger:
      dl->AddRectFilled(p, b, Col(kRed, (0.06f + 0.10f * an.a) * fade * press), r);
      dl->AddRect(p, b, Col(kRed, (0.35f + 0.3f * an.a) * fade), r, 1.f * S);
      textCol = 0xfecaca;
      break;
  }
  if (an.b > 0.01f) {
    const float pulse = 0.6f + 0.4f * std::sin(static_cast<float>(now) * 7.f);
    dl->AddRect(V(p.x - 2 * S, p.y - 2 * S), V(b.x + 2 * S, b.y + 2 * S), Col(kAmber, an.b * pulse), r + 2 * S, 1.5f * S);
  }
  const char* text = armed ? "Click again" : label;
  const ImVec2 ts = TextSize(fSemi, kBody, text);
  Text(dl, fSemi, kBody, V(p.x + (size.x - ts.x) * 0.5f, p.y + (size.y - ts.y) * 0.5f), Col(textCol, fade), text);
  return fire;
}

bool Segmented(const char* id, const char* const* labels, int n, int current, int* picked, float segW) {
  ImGui::PushID(id);
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const float h = 28 * S;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(p, V(p.x + segW * n, p.y + h), Col(kField), 7 * S);
  dl->AddRect(p, V(p.x + segW * n, p.y + h), Col(kBorder), 7 * S, 1.f * S);
  Anim& an = AnimOf(ImGui::GetID("hl"), static_cast<float>(current));
  an.a = Approach(an.a, static_cast<float>(current), 18.f);
  const float hx = p.x + an.a * segW;
  dl->AddRectFilled(V(hx + 3 * S, p.y + 3 * S), V(hx + segW - 3 * S, p.y + h - 3 * S), Col(kAccent), 5 * S);
  bool changed = false;
  for (int i = 0; i < n; ++i) {
    ImGui::SetCursorScreenPos(V(p.x + i * segW, p.y));
    ImGui::PushID(i);
    if (ImGui::InvisibleButton("seg", V(segW, h)) && i != current) {
      *picked = i;
      changed = true;
    }
    const bool hov = ImGui::IsItemHovered();
    ImGui::PopID();
    const ImVec2 ts = TextSize(fSemi, kSmall, labels[i]);
    const float sel = std::clamp(1.f - std::abs(an.a - i), 0.f, 1.f);
    Text(dl, fSemi, kSmall, V(p.x + i * segW + (segW - ts.x) * 0.5f, p.y + (h - ts.y) * 0.5f),
         Col(Mix(hov ? kText : kDim, kWhite, sel)), labels[i]);
  }
  ImGui::SetCursorScreenPos(V(p.x, p.y + h));
  ImGui::Dummy(V(segW * n, 0));
  ImGui::PopID();
  return changed;
}

// A tiny screen with four clickable corners.
constexpr float kPickerW = 54.f, kPickerH = 34.f;
bool CornerPicker(const char* id, int current, int* picked) {
  ImGui::PushID(id);
  const ImVec2 size = V(kPickerW * S, kPickerH * S);
  const ImVec2 p = ImGui::GetCursorScreenPos();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(p, Add(p, size), Col(kField), 6 * S);
  dl->AddRect(p, Add(p, size), Col(kBorder), 6 * S, 1.f * S);
  bool changed = false;
  for (int i = 0; i < 4; ++i) {
    const float cx = (i & 1) ? size.x * 0.5f : 0.f, cy = (i & 2) ? size.y * 0.5f : 0.f;
    ImGui::SetCursorScreenPos(V(p.x + cx, p.y + cy));
    ImGui::PushID(i);
    if (ImGui::InvisibleButton("corner", V(size.x * 0.5f, size.y * 0.5f)) && i != current) {
      *picked = i;
      changed = true;
    }
    const bool hov = ImGui::IsItemHovered();
    ImGui::PopID();
    const float mx = 5 * S, w = 14 * S, h = 6 * S;
    const ImVec2 a = V(p.x + ((i & 1) ? size.x - mx - w : mx), p.y + ((i & 2) ? size.y - mx - h : mx));
    dl->AddRectFilled(a, V(a.x + w, a.y + h), i == current ? Col(kAccent) : Col(hov ? kDim : kOff, hov ? 0.7f : 1.f), 2 * S);
  }
  ImGui::SetCursorScreenPos(V(p.x, p.y + size.y));
  ImGui::Dummy(V(size.x, 0));
  ImGui::PopID();
  return changed;
}

// ---------------------------------------------------------------------------------------------
// Pages: every row is data, so the search box can list rows from all pages.
// ---------------------------------------------------------------------------------------------
enum class Kind : uint8_t { Toggle, Action, Custom };
using CustomFn = void (*)(const Snapshot&);
using EnableFn = bool (*)(const Snapshot&);

struct Item {
  Kind kind = Kind::Toggle;
  Feature f = F_Count;  // F_Count: not tied to a feature
  const char* title = "";
  const char* desc = "";
  const char* idle = nullptr;  // toggle: status while on but there's nothing to do yet
  const char* verb = nullptr;  // toggle: counter noun ("4 fixed")
  const char* button = nullptr;
  Action action = Action::RefreshLevels;
  bool confirm = true;
  EnableFn enable = nullptr;    // action: extra condition
  const char* disabledNote = nullptr;
  CustomFn custom = nullptr;    // custom: draws its control at the cursor
  float cw = 0.f, ch = 0.f;     // custom control size (unscaled)
};

Item Toggle(Feature f, const char* title, const char* desc, const char* idle, const char* verb = nullptr) {
  Item i;
  i.kind = Kind::Toggle;
  i.f = f, i.title = title, i.desc = desc, i.idle = idle, i.verb = verb;
  return i;
}
Item Act(Feature f, const char* title, const char* desc, const char* button, Action a) {
  Item i;
  i.kind = Kind::Action;
  i.f = f, i.title = title, i.desc = desc, i.button = button, i.action = a;
  return i;
}
Item Custom(const char* title, const char* desc, CustomFn fn, float cw, float ch) {
  Item i;
  i.kind = Kind::Custom;
  i.title = title, i.desc = desc, i.custom = fn, i.cw = cw, i.ch = ch;
  return i;
}

struct Group {
  const char* title;
  std::vector<Item> items;
};
struct Page {
  const char* name;
  const char* mode;  // Snapshot::mode while this page's mode is being played, or null
  Icon icon;
  std::vector<Group> groups;
  void (*extra)(const Snapshot&) = nullptr;
};

void FpsTargetControl(const Snapshot&) {
  static const char* labels[] = {"No cap", "60", "120", "144", "240"};
  static const int values[] = {0, 60, 120, 144, 240};
  int current = 0;
  for (int i = 0; i < 5; ++i)
    if (g_settings.fpsTarget.load() == values[i]) current = i;
  int picked = current;
  if (Segmented("fpstarget", labels, 5, current, &picked, 56 * S)) {
    g_settings.fpsTarget = values[picked];
    SaveSettings();
  }
}

void CornersControl(const Snapshot&) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const float labelW = 38 * S, gap = 18 * S;
  int picked = 0;
  Text(dl, fSemi, kSmall, V(at.x, at.y + (kPickerH * S - TextSize(fSemi, kSmall, "FPS").y) * 0.5f), Col(kDim), "FPS");
  ImGui::SetCursorScreenPos(V(at.x + labelW, at.y));
  if (CornerPicker("fpscorner", g_settings.fpsCorner.load(), &picked)) {
    g_settings.fpsCorner = picked;
    SaveSettings();
  }
  const float x2 = at.x + labelW + kPickerW * S + gap;
  Text(dl, fSemi, kSmall, V(x2, at.y + (kPickerH * S - TextSize(fSemi, kSmall, "Info").y) * 0.5f), Col(kDim), "Info");
  ImGui::SetCursorScreenPos(V(x2 + labelW, at.y));
  if (CornerPicker("infocorner", g_settings.infoCorner.load(), &picked)) {
    g_settings.infoCorner = picked;
    SaveSettings();
  }
}

void LevelsExtra(const Snapshot& s);
void LogExtra(const Snapshot& s);

const std::vector<Page>& Pages() {
  static const std::vector<Page> pages = [] {
    std::vector<Page> p;
    p.push_back({"Security Office", "Security Office", I_Shield,
                 {{"Automation",
                   {Toggle(F_AutoHazards, "Auto-fix hazards", "Fixes the valve, power panel and cleaning robot when they act up.",
                           "Waiting for a hazard", "fixed"),
                    Toggle(F_AutoThreats, "Block Misty", "Wins the door-close minigame whenever Misty tries to get in.",
                           "Waiting for Misty", "blocked"),
                    Toggle(F_AutoDoors, "Smart doors", "Shuts the left or right door while someone is at it, then opens it.",
                           "Waiting for a night", "door moves")}},
                  {"Survival",
                   {Toggle(F_InfSanity, "Infinite sanity", "Sanity stays full, so low-sanity glitches never start.",
                           "Waiting for a night"),
                    Toggle(F_UnlimitedMicrowave, "Unlimited microwave", "The microwave never breaks, however often you use it.",
                           "Waiting for a night", "uses")}}}});
    p.push_back({"Nightclub", "Nightclub", I_Music,
                 {{"Customers",
                   {Toggle(F_SmartAssign, "Smart assignment", "Matches each waiting customer with a girl they like and a free room.",
                           "Waiting for customers", "assigned"),
                    Toggle(F_InfPatience, "Infinite patience", "Waiting customers never run out of patience and leave.",
                           "Waiting for customers")}},
                  {"Staff & rooms",
                   {Toggle(F_CalmStaff, "Calm staff", "Keeps every girl's excitement at zero, so none of them turns excited.",
                           "Waiting for the staff"),
                    Toggle(F_AutoClean, "Auto-clean rooms", "Cleans a room as soon as it gets dirty.", "Waiting for a night", "cleaned"),
                    Toggle(F_AutoFuse, "Auto-fix fuses", "Fixes the fuse box and broken rooms right away.", "Waiting for a night",
                           "fixed"),
                    Toggle(F_AutoBomb, "Auto-win Jailbreak", "Beats the Jailbreak bomb game before its timer runs out.",
                           "Waiting for a bomb", "won")}}}});
    p.push_back({"Arcade", "Arcade", I_Gamepad,
                 {{"Resources",
                   {Toggle(F_InfEnergy, "Infinite energy", "Energy stays full all night.", "Waiting for an arcade night"),
                    Toggle(F_InfPsych, "Infinite psych", "Psych stays full, so Saya's abilities are always ready.",
                           "Waiting for an arcade night"),
                    Toggle(F_AntiCorruption, "No corruption", "Corruption stays at zero, so it never sets off a calamity.",
                           "Waiting for an arcade night"),
                    Toggle(F_NoNoise, "No noise", "Keeps the arcade's noise meter at zero.", "Waiting for an arcade night")}},
                  {"Hazards & games",
                   {Toggle(F_ArcadeFuses, "Fuses never break", "Stops fuses from blowing and fixes one that already has.",
                           "Waiting for an arcade night", "fixed"),
                    Toggle(F_ArcadeBomb, "Auto-defuse bombs", "Defuses Poppi's bomb and the plushie bomb.", "Waiting for a bomb",
                           "defused"),
                    Toggle(F_ArcadeAttacks, "Auto-dodge attacks", "Wins the jump, vent, card-pick and pitfall attack minigames.",
                           "Waiting for an attack", "dodged"),
                    Toggle(F_AutoMinigames, "Auto-win arcade games", "Finishes Piano Tiles, Paparazzi Panic, Corpo Crush and KTG2.",
                           "Waiting for a game", "won")}}}});
    p.push_back({"Dating Sim", nullptr, I_Heart,
                 {{"Unlocks",
                   {Act(F_DatingUnlock, "Unlock all dates", "Unlocks every Dating Sim entry. Your save is backed up first.",
                        "Unlock all", Action::UnlockDates)}}}});
    p.push_back({"Progress", nullptr, I_Star,
                 {{"Unlocks",
                   {Act(F_LevelUnlock, "Unlock all levels", "Every night and boss level in the level select. Save backed up first.",
                        "Unlock all", Action::UnlockLevels),
                    Act(F_MediaUnlock, "Unlock media & plushies", "Every media entry and plushie. Save backed up first.",
                        "Unlock all", Action::UnlockMedia),
                    Toggle(F_GalleryUnlock, "Show the full gallery", "Unlocks every character and animation in the gallery. Your save isn't changed.",
                           "Open the gallery")}}},
                 &LevelsExtra});
    Item skip = Act(F_Count, "Skip 1 hour", "Jumps the night clock ahead by one hour.", "Skip", Action::SkipHour);
    skip.enable = [](const Snapshot& s) { return s.canSkipHour; };
    skip.disabledNote = "Only during a night";
    p.push_back({"General", nullptr, I_Sliders,
                 {{"Night", {skip}},
                  {"Performance",
                   {Toggle(F_FpsUnlock, "FPS unlocker", "Removes the frame-rate cap and turns off V-Sync.", "Waiting for the game loop"),
                    Custom("Frame-rate target", "Used while the FPS unlocker is on.", &FpsTargetControl, 56.f * 5, 28.f)}},
                  {"Overlays",
                   {Toggle(F_FpsCounter, "FPS counter", "Shows your frame rate in a corner of the screen.", nullptr),
                    Toggle(F_GameInfo, "Live game info", "Shows the mode, level, time and stats in a corner.", "Waiting for a level"),
                    Custom("Overlay corners", "Where the FPS counter and game info sit.", &CornersControl,
                           38.f * 2 + kPickerW * 2 + 18.f, kPickerH)}}},
                 &LogExtra});
    return p;
  }();
  return pages;
}

// ---------------------------------------------------------------------------------------------
// Rows
// ---------------------------------------------------------------------------------------------
struct Status {
  std::string text;
  uint32_t color = kFaint;
  bool live = false;
};

std::string StatValue(Feature f, const Snapshot& s) {
  char buf[48] = {};
  auto fmt = [&](float v) {
    if (v >= 0) snprintf(buf, sizeof(buf), " \xC2\xB7 %.0f", v);
  };
  switch (f) {
    case F_InfSanity: fmt(s.sanity); break;
    case F_InfEnergy: fmt(s.energy); break;
    case F_InfPsych: fmt(s.psych); break;
    case F_AntiCorruption: fmt(s.corruption); break;
    case F_NoNoise: fmt(s.noise); break;
    case F_FpsUnlock: {
      const int target = g_settings.fpsTarget.load();
      if (target > 0) snprintf(buf, sizeof(buf), " \xC2\xB7 %d cap", target);
      break;
    }
    default: break;
  }
  return buf;
}

Status ToggleStatus(const Item& it, const Snapshot& s, bool on) {
  Avail av = s.avail[it.f];
  if (it.f == F_FpsCounter) return on ? Status{"Showing", kGreen, true} : Status{};
  if (av == Avail::Missing) return {"Unavailable", kRed, false};
  if (!on) return {};
  if (!s.runtimeReady) return {s.gameFound ? "Loading\xE2\x80\xA6" : "Waiting for the game", kFaint, false};
  // These don't report activity: they work as soon as the game loop runs.
  if (av == Avail::Unknown && s.mainThread && (it.f == F_FpsUnlock || it.f == F_GalleryUnlock)) av = Avail::Active;
  if (!s.mainThread || av == Avail::Unknown) return {"Starting\xE2\x80\xA6", kAmber, false};
  if (av == Avail::Idle) return {it.idle ? it.idle : "Waiting", kAmber, false};
  std::string text = "Active";
  if (it.verb && s.count[it.f] > 0) text += " \xC2\xB7 " + std::to_string(s.count[it.f]) + " " + it.verb;
  text += StatValue(it.f, s);
  return {text, kGreen, true};
}

constexpr float kRowH = 60.f, kRowPad = 16.f;

ImDrawFlags Corners(bool first, bool last) {
  if (first && last) return ImDrawFlags_RoundCornersAll;
  if (first) return ImDrawFlags_RoundCornersTop;
  if (last) return ImDrawFlags_RoundCornersBottom;
  return ImDrawFlags_RoundCornersNone;
}

void DrawRow(const Item& it, const Snapshot& s, ImVec2 p, bool first, bool last) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float h = kRowH * S, pad = kRowPad * S, w = g_w, r = 10 * S;
  const ImVec2 b = V(p.x + w, p.y + h);
  ImGui::PushID(&it);
  const bool missing = it.f != F_Count && s.avail[it.f] == Avail::Missing;
  const bool ready = s.runtimeReady && s.mainThread && !missing;

  // Whole-row click target for toggles.
  bool hovered;
  bool on = it.kind == Kind::Toggle && g_settings.on[it.f].load();
  if (it.kind == Kind::Toggle) {
    ImGui::SetCursorScreenPos(p);
    const bool clicked = ImGui::InvisibleButton("row", V(w, h));
    hovered = ImGui::IsItemHovered() && !missing;
    if (clicked && !missing) {
      on = !on;
      g_settings.on[it.f] = on;
      SaveSettings();
    }
  } else {
    hovered = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(p, b);
  }
  Anim& an = AnimOf(ImGui::GetID("anim"), on ? 1.f : 0.f);
  an.a = Approach(an.a, on ? 1.f : 0.f, 18.f);
  an.b = Approach(an.b, hovered ? 1.f : 0.f, 18.f);

  if (an.b > 0.01f) dl->AddRectFilled(p, b, Col(kRowHover, an.b), first || last ? r : 0.f, Corners(first, last));
  if (!first) dl->AddLine(V(p.x + pad, p.y), V(b.x - pad, p.y), Col(kLine), 1.f * S);

  // Control on the right.
  float controlW = 0.f;
  Status st;
  if (it.kind == Kind::Toggle) {
    controlW = kSwitchW * S;
    DrawSwitch(dl, V(b.x - pad - controlW, p.y + (h - kSwitchH * S) * 0.5f), an.a, an.b, !missing);
    st = ToggleStatus(it, s, on);
  } else if (it.kind == Kind::Action) {
    const bool extra = !it.enable || it.enable(s);
    controlW = 104 * S;
    ImGui::SetCursorScreenPos(V(b.x - pad - controlW, p.y + (h - 30 * S) * 0.5f));
    if (Button("act", it.button, V(controlW, 30 * S), ready && extra, Btn::Primary, it.confirm)) PostAction(it.action);
    if (missing) st = {"Unavailable", kRed, false};
    else if (!s.runtimeReady) st = {s.gameFound ? "Loading\xE2\x80\xA6" : "Waiting for the game", kFaint, false};
    else if (!extra && it.disabledNote) st = {it.disabledNote, kFaint, false};
    else if (it.f != F_Count && s.count[it.f] > 0) st = {"Done", kGreen, false};
  } else {
    controlW = it.cw * S;
    ImGui::SetCursorScreenPos(V(b.x - pad - controlW, p.y + (h - it.ch * S) * 0.5f));
    it.custom(s);
  }

  // Status text, right-aligned next to the control.
  float textRight = b.x - pad - controlW - 14 * S;
  if (!st.text.empty()) {
    const std::string t = Fit(fReg, kSmall, st.text.c_str(), 190 * S);
    const ImVec2 ts = TextSize(fReg, kSmall, t.c_str());
    const float x = textRight - ts.x;
    const float cy = p.y + h * 0.5f;
    const float pulse = st.live ? 0.6f + 0.4f * std::sin(static_cast<float>(ImGui::GetTime()) * 3.f) : 1.f;
    dl->AddCircleFilled(V(x - 9 * S, cy), 3.f * S, Col(st.color, pulse));
    Text(dl, fReg, kSmall, V(x, cy - ts.y * 0.5f), Col(st.color, 0.95f), t.c_str());
    textRight = x - 22 * S;
  }

  // Label and description.
  const float fade = missing ? 0.5f : 1.f;
  const float maxW = textRight - (p.x + pad);
  TextFit(dl, fSemi, kLabel, V(p.x + pad, p.y + h * 0.5f - 19 * S), Col(kText, fade), it.title, maxW);
  TextFit(dl, fReg, kBody, V(p.x + pad, p.y + h * 0.5f + 1 * S), Col(kDim, fade), it.desc, maxW);
  ImGui::PopID();
}

// A group: small title, then a rounded panel of rows.
void DrawGroup(const char* title, const std::vector<const Item*>& items, const Snapshot& s) {
  if (items.empty()) return;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  ImVec2 p = ImGui::GetCursorScreenPos();
  Text(dl, fSemi, kSmall, V(p.x + 2 * S, p.y), Col(kDim), title);
  ImGui::Dummy(V(g_w, 20 * S));
  p = ImGui::GetCursorScreenPos();
  const float h = kRowH * S * items.size(), r = 10 * S;
  dl->AddRectFilled(p, V(p.x + g_w, p.y + h), Col(kPanel), r);
  for (size_t i = 0; i < items.size(); ++i)
    DrawRow(*items[i], s, V(p.x, p.y + i * kRowH * S), i == 0, i + 1 == items.size());
  dl->AddRect(p, V(p.x + g_w, p.y + h), Col(kBorder, 0.85f), r, 1.f * S);
  ImGui::SetCursorScreenPos(V(p.x, p.y + h));
  ImGui::Dummy(V(g_w, 18 * S));
}

// ---------------------------------------------------------------------------------------------
// Page extras: the level list and the recent log
// ---------------------------------------------------------------------------------------------
void LevelsExtra(const Snapshot& s) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float w = g_w, pad = kRowPad * S, r = 10 * S;
  const bool ready = s.runtimeReady && s.mainThread && s.avail[F_LevelReset] != Avail::Missing;

  ImVec2 p = ImGui::GetCursorScreenPos();
  char title[48];
  snprintf(title, sizeof(title), "Levels (%zu)", s.levels.size());
  Text(dl, fSemi, kSmall, V(p.x + 2 * S, p.y + 6 * S), Col(kDim), title);
  ImGui::SetCursorScreenPos(V(p.x + w - 196 * S, p.y));
  if (Button("refresh", "Refresh", V(88 * S, 26 * S), s.runtimeReady && s.mainThread, Btn::Ghost, false))
    PostAction(Action::RefreshLevels);
  ImGui::SameLine(0, 8 * S);
  if (Button("resetall", "Reset all", V(100 * S, 26 * S), ready && !s.levels.empty(), Btn::Danger, true))
    PostAction(Action::ResetAllLevels);
  ImGui::SetCursorScreenPos(V(p.x, p.y + 34 * S));

  if (s.levels.empty()) {
    p = ImGui::GetCursorScreenPos();
    const char* msg = !s.runtimeReady ? "The level list appears once the game has loaded."
                                      : "No levels found yet. Open the level select once, then press Refresh.";
    const float h = 52 * S;
    dl->AddRectFilled(p, V(p.x + w, p.y + h), Col(kPanel), r);
    dl->AddRect(p, V(p.x + w, p.y + h), Col(kBorder, 0.85f), r, 1.f * S);
    TextFit(dl, fReg, kBody, V(p.x + pad, p.y + (h - TextSize(fReg, kBody, msg).y) * 0.5f), Col(kDim), msg, w - pad * 2);
    ImGui::Dummy(V(w, h + 18 * S));
    return;
  }

  // Rows grouped under small headers, all inside one panel.
  const float rowH = 46 * S, headH = 30 * S;
  float h = 0.f;
  std::string group = "\x01";
  for (const LevelEntry& e : s.levels) {
    if (e.group != group) h += headH, group = e.group;
    h += rowH;
  }
  p = ImGui::GetCursorScreenPos();
  dl->AddRectFilled(p, V(p.x + w, p.y + h), Col(kPanel), r);
  float y = p.y;
  group = "\x01";
  for (const LevelEntry& e : s.levels) {
    if (e.group != group) {
      group = e.group;
      if (y > p.y) dl->AddLine(V(p.x, y), V(p.x + w, y), Col(kLine), 1.f * S);
      Text(dl, fSemi, kSmall, V(p.x + pad, y + (headH - TextSize(fSemi, kSmall, "A").y) * 0.5f + 2 * S), Col(kFaint),
           group.empty() ? "Other" : group.c_str());
      y += headH;
    }
    ImGui::PushID(e.guid.c_str());
    const bool hovered = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(V(p.x, y), V(p.x + w, y + rowH));
    Anim& an = AnimOf(ImGui::GetID("row"), 0.f);
    an.a = Approach(an.a, hovered ? 1.f : 0.f, 18.f);
    if (an.a > 0.01f) dl->AddRectFilled(V(p.x + 1, y), V(p.x + w - 1, y + rowH), Col(kRowHover, an.a));
    dl->AddLine(V(p.x + pad, y), V(p.x + w - pad, y), Col(kLine, 0.6f), 1.f * S);

    const char* chip;
    uint32_t chipCol;
    if (e.alwaysAvailable) chip = "Always open", chipCol = kDim;
    else if (e.completed) chip = "Completed", chipCol = kGreen;
    else if (e.unlocked) chip = "Unlocked", chipCol = kAccentHi;
    else chip = "Locked", chipCol = kFaint;
    const ImVec2 cs = TextSize(fSemi, kSmall, chip);
    const float btnW = 76 * S;
    const float chipW = cs.x + 18 * S;
    const ImVec2 ca = V(p.x + w - pad - btnW - 12 * S - chipW, y + (rowH - 22 * S) * 0.5f);
    dl->AddRectFilled(ca, V(ca.x + chipW, ca.y + 22 * S), Col(chipCol, 0.14f), 11 * S);
    Text(dl, fSemi, kSmall, V(ca.x + 9 * S, ca.y + (22 * S - cs.y) * 0.5f), Col(chipCol == kFaint ? kDim : chipCol), chip);
    TextFit(dl, fSemi, kLabel, V(p.x + pad, y + (rowH - TextSize(fSemi, kLabel, "A").y) * 0.5f), Col(kText), e.name.c_str(),
            ca.x - 12 * S - (p.x + pad));

    const bool canReset = ready && !e.alwaysAvailable && (e.unlocked || e.completed);
    ImGui::SetCursorScreenPos(V(p.x + w - pad - btnW, y + (rowH - 26 * S) * 0.5f));
    if (Button("reset", "Reset", V(btnW, 26 * S), canReset, Btn::Danger, true)) PostAction(Action::ResetLevel, e.guid);
    ImGui::PopID();
    y += rowH;
  }
  dl->AddRect(p, V(p.x + w, p.y + h), Col(kBorder, 0.85f), r, 1.f * S);
  ImGui::SetCursorScreenPos(V(p.x, p.y + h));
  ImGui::Dummy(V(w, 18 * S));
}

void LogExtra(const Snapshot&) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const std::vector<std::string> lines = RecentLog(8);
  const float w = g_w, pad = kRowPad * S, lineH = 19 * S;
  ImVec2 p = ImGui::GetCursorScreenPos();
  Text(dl, fSemi, kSmall, V(p.x + 2 * S, p.y), Col(kDim), "Recent log");
  ImGui::Dummy(V(w, 20 * S));
  p = ImGui::GetCursorScreenPos();
  const float h = pad * 1.5f + lineH * std::max<size_t>(1, lines.size());
  dl->AddRectFilled(p, V(p.x + w, p.y + h), Col(kField), 10 * S);
  dl->AddRect(p, V(p.x + w, p.y + h), Col(kBorder, 0.85f), 10 * S, 1.f * S);
  if (lines.empty()) Text(dl, fReg, kSmall, V(p.x + pad, p.y + pad * 0.75f), Col(kFaint), "Nothing logged yet.");
  for (size_t i = 0; i < lines.size(); ++i)
    TextFit(dl, fReg, kSmall, V(p.x + pad, p.y + pad * 0.75f + i * lineH), Col(kDim, 0.55f + 0.45f * (i + 1) / lines.size()),
            lines[i].c_str(), w - pad * 2);
  ImGui::Dummy(V(w, h + 18 * S));
}

// ---------------------------------------------------------------------------------------------
// Menu window
// ---------------------------------------------------------------------------------------------
std::string LiveText(const Snapshot& s, uint32_t* col) {
  if (!s.gameFound) return *col = kRed, "Game not detected";
  if (!s.runtimeReady) return *col = kAmber, "Loading game data";
  if (!s.mainThread) return *col = kAmber, "Waiting for the game loop";
  *col = kGreen;
  if (s.mode.empty()) return "In menus";
  std::string t = s.mode;
  if (!s.level.empty()) t += " \xC2\xB7 " + s.level;
  return t;
}

void Sidebar(ImDrawList* dl, const Snapshot& s, ImVec2 pos, ImVec2 end, float side) {
  const auto& pages = Pages();
  // Logo, with room between the mark and the name.
  const float logo = 38 * S;
  Logo(dl, V(pos.x + 18 * S, pos.y + 20 * S), logo);
  const float tx = pos.x + 18 * S + logo + 14 * S;
  Text(dl, fBold, kTitle, V(tx, pos.y + 21 * S), Col(kText), "IN HEAT");
  Text(dl, fReg, kSmall, V(tx, pos.y + 44 * S), Col(kFaint), "ModDeck");

  // Navigation: modes, then the rest.
  const float x0 = pos.x + 12 * S, x1 = pos.x + side - 12 * S, itemH = 38 * S;
  auto itemY = [&](int i) { return 104 * S + i * itemH + (i >= 4 ? 36 * S : 0.f); };
  Text(dl, fSemi, 11.f, V(x0 + 10 * S, pos.y + 82 * S), Col(kFaint), "MODES");
  Text(dl, fSemi, 11.f, V(x0 + 10 * S, pos.y + itemY(4) - 22 * S), Col(kFaint), "MORE");

  const bool searching = g_search[0] != 0;
  if (g_navY < 0.f) g_navY = itemY(g_page);
  g_navY = Approach(g_navY, itemY(g_page), 20.f);
  const float hl = searching ? 0.35f : 1.f;
  dl->AddRectFilled(V(x0, pos.y + g_navY), V(x1, pos.y + g_navY + itemH - 4 * S), Col(kActive, hl), 8 * S);
  dl->AddRectFilled(V(x0, pos.y + g_navY + 9 * S), V(x0 + 3 * S, pos.y + g_navY + itemH - 13 * S), Col(kAccent, hl), 2 * S);

  for (int i = 0; i < static_cast<int>(pages.size()); ++i) {
    const ImVec2 a = V(x0, pos.y + itemY(i));
    ImGui::SetCursorScreenPos(a);
    ImGui::PushID(i);
    if (ImGui::InvisibleButton("nav", V(x1 - x0, itemH - 4 * S)) && (g_page != i || searching)) {
      if (g_page != i) g_pageT = 0.f;
      g_page = i;
      g_search[0] = 0;
      g_scrollTarget = 0.f;
    }
    const bool hov = ImGui::IsItemHovered();
    Anim& an = AnimOf(ImGui::GetItemID(), 0.f);
    an.a = Approach(an.a, hov && g_page != i ? 1.f : 0.f, 18.f);
    ImGui::PopID();
    if (an.a > 0.01f) dl->AddRectFilled(a, V(x1, a.y + itemH - 4 * S), Col(kWhite, 0.035f * an.a), 8 * S);
    const float active = std::clamp(1.f - std::abs(g_navY - itemY(i)) / itemH, 0.f, 1.f) * hl;
    const uint32_t c = Mix(Mix(kDim, kText, an.a), kWhite, active);
    const float cy = a.y + (itemH - 4 * S) * 0.5f;
    DrawIcon(dl, pages[i].icon, V(a.x + 22 * S, cy), 7.5f * S, Col(Mix(c, kAccentHi, active)));
    const ImVec2 ts = TextSize(fSemi, kBody, pages[i].name);
    Text(dl, fSemi, kBody, V(a.x + 42 * S, cy - ts.y * 0.5f), Col(c), pages[i].name);
    if (pages[i].mode && s.mode == pages[i].mode) {
      dl->AddCircleFilled(V(x1 - 14 * S, cy), 3.5f * S, Col(kGreen));
      dl->AddCircleFilled(V(x1 - 14 * S, cy), 7.f * S, Col(kGreen, 0.15f));
    }
  }

  // Footer: connection and version.
  const float fy = end.y - 56 * S;
  dl->AddLine(V(pos.x + 20 * S, fy), V(pos.x + side - 20 * S, fy), Col(kLine), 1.f * S);
  uint32_t col;
  const std::string live = LiveText(s, &col);
  const char* state = col == kGreen ? "Connected" : live.c_str();
  dl->AddCircleFilled(V(pos.x + 24 * S, fy + 18 * S), 3.f * S, Col(col));
  TextFit(dl, fSemi, kSmall, V(pos.x + 34 * S, fy + 18 * S - TextSize(fSemi, kSmall, "A").y * 0.5f), Col(kText), state,
          side - 54 * S);
  Text(dl, fReg, kSmall, V(pos.x + 20 * S, fy + 30 * S), Col(kFaint), "v" INHEATMOD_VERSION "  \xC2\xB7  INSERT to hide");
}

// Top bar: search box, breadcrumb, live chip and close button. Returns true if the search box used ESC.
bool TopBar(ImDrawList* dl, const Snapshot& s, ImVec2 pos, ImVec2 end, float side, int results) {
  const float x = pos.x + side + 20 * S, barH = 58 * S;
  const float sw = 230 * S, sh = 32 * S, sy = pos.y + (barH - sh) * 0.5f;
  // Search field.
  const bool searching = g_search[0] != 0;
  dl->AddRectFilled(V(x, sy), V(x + sw, sy + sh), Col(kField), 8 * S);
  ImGui::SetCursorScreenPos(V(x + 30 * S, sy));
  ImGui::PushFont(fReg, kBody);
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, V(0, (sh - kBody * S) * 0.5f - 1 * S));
  ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.f);
  ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, IM_COL32(0, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_FrameBgActive, IM_COL32(0, 0, 0, 0));
  ImGui::SetNextItemWidth(sw - 40 * S);
  const char* before = g_search;
  char prev[sizeof(g_search)];
  memcpy(prev, before, sizeof(prev));
  ImGui::InputTextWithHint("##search", "Search features", g_search, sizeof(g_search), ImGuiInputTextFlags_EscapeClearsAll);
  const bool focused = ImGui::IsItemActive();
  const bool usedEsc = focused || ImGui::IsItemDeactivated();
  if (strcmp(prev, g_search) != 0) g_scrollTarget = 0.f;
  ImGui::PopStyleColor(3);
  ImGui::PopStyleVar(2);
  ImGui::PopFont();
  dl->AddRect(V(x, sy), V(x + sw, sy + sh), Col(focused ? kAccent : kBorder, focused ? 0.9f : 1.f), 8 * S, 1.f * S);
  DrawIcon(dl, I_Search, V(x + 16 * S, sy + sh * 0.5f), 6.5f * S, Col(focused ? kAccentHi : kFaint));

  // Close button.
  const ImVec2 ca = V(end.x - 44 * S, pos.y + (barH - 28 * S) * 0.5f);
  ImGui::SetCursorScreenPos(ca);
  if (ImGui::InvisibleButton("close", V(28 * S, 28 * S))) g_open = false;
  {
    Anim& an = AnimOf(ImGui::GetItemID(), 0.f);
    an.a = Approach(an.a, ImGui::IsItemHovered() ? 1.f : 0.f, 18.f);
    const ImVec2 c = V(ca.x + 14 * S, ca.y + 14 * S);
    dl->AddRectFilled(ca, V(ca.x + 28 * S, ca.y + 28 * S), Col(kRowHover, an.a), 7 * S);
    const float d = 4.5f * S;
    const ImU32 xc = Col(Mix(kDim, kWhite, an.a));
    dl->AddLine(V(c.x - d, c.y - d), V(c.x + d, c.y + d), xc, 1.6f * S);
    dl->AddLine(V(c.x + d, c.y - d), V(c.x - d, c.y + d), xc, 1.6f * S);
  }

  // Breadcrumb text: IN HEAT › Page (or the search result count). Measured first, so the live chip
  // gets all the room the breadcrumb leaves.
  const char* root = searching ? "Search" : "IN HEAT";
  char leaf[64];
  if (searching) snprintf(leaf, sizeof(leaf), "%d result%s", results, results == 1 ? "" : "s");
  else snprintf(leaf, sizeof(leaf), "%s", Pages()[g_page].name);
  const float crumbW = TextSize(fReg, kBody, root).x + 8 * S + TextSize(fReg, kBody, "\xE2\x80\xBA").x + 8 * S +
                       TextSize(fSemi, kBody, leaf).x;

  // Live chip, right-aligned before the close button.
  uint32_t col;
  std::string live = LiveText(s, &col);
  const float bx = x + sw + 20 * S;
  const float chipMax = std::max(60 * S, (ca.x - 10 * S) - (bx + crumbW + 16 * S));
  live = Fit(fSemi, kSmall, live.c_str(), chipMax - 30 * S);
  const ImVec2 ls = TextSize(fSemi, kSmall, live.c_str());
  const float chipW = ls.x + 30 * S, chipH = 24 * S;
  const ImVec2 cp = V(ca.x - 10 * S - chipW, pos.y + (barH - chipH) * 0.5f);
  dl->AddRectFilled(cp, V(cp.x + chipW, cp.y + chipH), Col(col, 0.10f), chipH * 0.5f);
  dl->AddCircleFilled(V(cp.x + 13 * S, cp.y + chipH * 0.5f), 3.f * S, Col(col));
  Text(dl, fSemi, kSmall, V(cp.x + 22 * S, cp.y + (chipH - ls.y) * 0.5f), Col(col), live.c_str());

  // Breadcrumb.
  const float by = pos.y + (barH - TextSize(fSemi, kBody, "A").y) * 0.5f;
  float bxx = bx;
  Text(dl, fReg, kBody, V(bxx, by), Col(kFaint), root);
  bxx += TextSize(fReg, kBody, root).x + 8 * S;
  Text(dl, fReg, kBody, V(bxx, by), Col(kFaint), "\xE2\x80\xBA");
  bxx += TextSize(fReg, kBody, "\xE2\x80\xBA").x + 8 * S;
  TextFit(dl, fSemi, kBody, V(bxx, by), Col(kText), leaf, cp.x - 12 * S - bxx);

  dl->AddLine(V(pos.x + side, pos.y + barH), V(end.x, pos.y + barH), Col(kLine), 1.f * S);
  return usedEsc;
}

int CountResults() {
  int n = 0;
  for (const Page& pg : Pages())
    for (const Group& g : pg.groups)
      for (const Item& it : g.items)
        if (ContainsNoCase(it.title, g_search) || ContainsNoCase(it.desc, g_search) || ContainsNoCase(pg.name, g_search)) ++n;
  return n;
}

void Content(const Snapshot& s) {
  if (g_search[0]) {
    int shown = 0;
    for (const Page& pg : Pages()) {
      std::vector<const Item*> items;
      for (const Group& g : pg.groups)
        for (const Item& it : g.items)
          if (ContainsNoCase(it.title, g_search) || ContainsNoCase(it.desc, g_search) || ContainsNoCase(pg.name, g_search))
            items.push_back(&it);
      DrawGroup(pg.name, items, s);
      shown += static_cast<int>(items.size());
    }
    if (shown == 0) {
      ImDrawList* dl = ImGui::GetWindowDrawList();
      const ImVec2 p = ImGui::GetCursorScreenPos();
      const std::string msg = std::string("Nothing matches \xE2\x80\x9C") + g_search + "\xE2\x80\x9D.";
      const ImVec2 ts = TextSize(fReg, kBody, msg.c_str());
      Text(dl, fReg, kBody, V(p.x + (g_w - ts.x) * 0.5f, p.y + 40 * S), Col(kDim), msg.c_str());
      ImGui::Dummy(V(g_w, 80 * S));
    }
    return;
  }
  const Page& pg = Pages()[g_page];
  for (const Group& g : pg.groups) {
    std::vector<const Item*> items;
    for (const Item& it : g.items) items.push_back(&it);
    DrawGroup(g.title, items, s);
  }
  if (pg.extra) pg.extra(s);
}

void DrawMenu(const Snapshot& s) {
  const float e = EaseOut(g_openT);
  ImGuiIO& io = ImGui::GetIO();
  ImVec2 size = V(Snap(900 * S), Snap(600 * S));
  size.x = std::min(size.x, io.DisplaySize.x - 24 * S);
  size.y = std::min(size.y, io.DisplaySize.y - 24 * S);

  // Position: saved, or centred the first time. Dragging moves it; it always stays on screen.
  if (g_pos.x < 0.f) {
    const int sx = g_settings.menuX.load(), sy = g_settings.menuY.load();
    g_pos = sx >= 0 && sy >= 0 ? V(static_cast<float>(sx), static_cast<float>(sy))
                               : V((io.DisplaySize.x - size.x) * 0.5f, (io.DisplaySize.y - size.y) * 0.5f);
  }
  if (g_dragging) {
    if (ImGui::IsMouseDown(ImGuiMouseButton_Left) && g_open) {
      g_pos = V(io.MousePos.x - g_dragOffset.x, io.MousePos.y - g_dragOffset.y);
    } else {
      g_dragging = false;
      // Only a real move is saved: a plain click keeps the menu centred (it re-centres for a new resolution).
      if (std::fabs(g_pos.x - g_dragStart.x) >= 1.f || std::fabs(g_pos.y - g_dragStart.y) >= 1.f) {
        g_settings.menuX = static_cast<int>(g_pos.x);
        g_settings.menuY = static_cast<int>(g_pos.y);
        SaveSettings();
      }
    }
  }
  g_pos.x = std::clamp(g_pos.x, 0.f, std::max(0.f, io.DisplaySize.x - size.x));
  g_pos.y = std::clamp(g_pos.y, 0.f, std::max(0.f, io.DisplaySize.y - size.y));
  const ImVec2 pos = V(Snap(g_pos.x), Snap(g_pos.y + (1.f - e) * 10 * S));
  const ImVec2 end = Add(pos, size);
  g_menuMin = pos, g_menuMax = end;
  const float round = 14 * S, side = 210 * S;

  // Backdrop and soft shadow.
  g_alpha = e;
  ImDrawList* bg = ImGui::GetBackgroundDrawList();
  bg->AddRectFilled(V(0, 0), io.DisplaySize, Col(0x05020a, 0.35f));
  for (int i = 1; i <= 6; ++i) {
    const float g = i * 4.f * S;
    bg->AddRectFilled(V(pos.x - g, pos.y - g + 8 * S), V(end.x + g, end.y + g + 8 * S), Col(0x000000, 0.05f), round + g);
  }

  ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
  ImGui::SetNextWindowSize(size, ImGuiCond_Always);
  ImGui::PushStyleVar(ImGuiStyleVar_Alpha, e);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, V(0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
  ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                           ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNav;
  if (!g_open) flags |= ImGuiWindowFlags_NoInputs;
  ImGui::Begin("##InHeatMod", nullptr, flags);
  ImDrawList* dl = ImGui::GetWindowDrawList();

  // Body and sidebar.
  dl->AddRectFilled(pos, end, Col(kBg, 0.985f), round);
  dl->AddRectFilled(pos, V(pos.x + side, end.y), Col(kSide, 0.985f), round, ImDrawFlags_RoundCornersLeft);
  dl->AddLine(V(pos.x + side, pos.y), V(pos.x + side, end.y), Col(kLine), 1.f * S);

  Sidebar(dl, s, pos, end, side);
  const int results = g_search[0] ? CountResults() : 0;
  const bool searchUsedEsc = TopBar(dl, s, pos, end, side, results);

  // Content column (scrolls smoothly; fades and slides in when the page changes).
  const float barH = 58 * S;
  const ImVec2 padding = V(24 * S, 18 * S);
  const float scrollW = 6 * S;
  const ImVec2 childSize = V(size.x - side - 1 * S, size.y - barH - 1 * S);
  g_w = Snap(childSize.x - padding.x * 2 - scrollW);
  ImGui::SetCursorScreenPos(V(pos.x + side + 1 * S, pos.y + barH + 1 * S));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, padding);
  ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, scrollW);
  ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarRounding, 3 * S);
  ImGui::BeginChild("##content", childSize, ImGuiChildFlags_AlwaysUseWindowPadding,
                    ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse | (g_open ? 0 : ImGuiWindowFlags_NoInputs));
  ImGui::PopStyleVar(3);
  {
    // Smooth wheel scrolling; the scrollbar still works (we follow it when it moves).
    const float cur = ImGui::GetScrollY();
    if (g_scrollSet >= 0.f && std::abs(cur - g_scrollSet) > 0.5f) g_scrollTarget = cur;
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && io.MouseWheel != 0.f && g_open)
      g_scrollTarget -= io.MouseWheel * 80.f * S;
    g_scrollTarget = std::clamp(g_scrollTarget, 0.f, ImGui::GetScrollMaxY());
    const float next = Approach(cur, g_scrollTarget, 18.f);
    ImGui::SetScrollY(next);
    g_scrollSet = std::min(next, ImGui::GetScrollMaxY());
  }
  const float pe = EaseOut(g_pageT);
  g_alpha = e * pe;
  ImGui::PushStyleVar(ImGuiStyleVar_Alpha, e * pe);
  ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (1.f - pe) * 8 * S);
  Content(s);
  ImGui::PopStyleVar();
  ImGui::EndChild();
  g_alpha = e;

  // Drag the window by any empty part of the sidebar or the top bar.
  if (g_open && !g_dragging && ImGui::IsWindowHovered() && !ImGui::IsAnyItemHovered() &&
      ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
    g_dragging = true;
    g_dragOffset = V(io.MousePos.x - g_pos.x, io.MousePos.y - g_pos.y);
    g_dragStart = g_pos;
  }
  // ESC closes the menu (the search box uses it first to clear itself).
  if (g_open && !searchUsedEsc && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) g_open = false;

  dl->AddRect(pos, end, Col(kBorder), round, 1.f * S);
  ImGui::End();
  ImGui::PopStyleVar(3);
}

// ---------------------------------------------------------------------------------------------
// Overlays and toasts
// ---------------------------------------------------------------------------------------------
std::string FormatTime(float seconds) {
  const int t = std::max(0, static_cast<int>(seconds));
  char buf[24];
  snprintf(buf, sizeof(buf), "%d:%02d", t / 60, t % 60);
  return buf;
}
std::string FormatHour(int hour) {
  const int h12 = hour % 12 == 0 ? 12 : hour % 12;
  return std::to_string(h12) + (hour % 24 < 12 ? " AM" : " PM");
}

ImVec2 CornerPos(int corner, ImVec2 size, float* stack) {
  const ImVec2 d = ImGui::GetIO().DisplaySize;
  const float m = 16 * S;
  const float x = (corner & 1) ? d.x - m - size.x : m;
  const float y = (corner & 2) ? d.y - m - size.y - stack[corner] : m + stack[corner];
  stack[corner] += size.y + 8 * S;
  return V(Snap(x), Snap(y));
}

void DrawOverlays(const Snapshot& s) {
  ImDrawList* dl = ImGui::GetBackgroundDrawList();
  float stack[4] = {};
  g_alpha = 1.f;
  if (g_settings.on[F_FpsCounter].load()) {
    char text[32];
    snprintf(text, sizeof(text), "%.0f", g_fps);
    const ImVec2 ts = TextSize(fBold, kBig, text);
    const ImVec2 ls = TextSize(fSemi, kSmall, "FPS");
    const ImVec2 size = V(ts.x + ls.x + 40 * S, 36 * S);
    const ImVec2 p = CornerPos(g_settings.fpsCorner.load(), size, stack);
    const uint32_t c = g_fps >= 55.f ? kGreen : g_fps >= 30.f ? kAmber : kRed;
    dl->AddRectFilled(p, Add(p, size), Col(kSide, 0.85f), 9 * S);
    dl->AddRect(p, Add(p, size), Col(kBorder), 9 * S, 1.f * S);
    dl->AddCircleFilled(V(p.x + 14 * S, p.y + size.y * 0.5f), 3.5f * S, Col(c));
    Text(dl, fBold, kBig, V(p.x + 26 * S, p.y + (size.y - ts.y) * 0.5f), Col(kText), text);
    Text(dl, fSemi, kSmall, V(p.x + 30 * S + ts.x, p.y + (size.y - ls.y) * 0.5f + 2 * S), Col(kDim), "FPS");
  }
  if (g_settings.on[F_GameInfo].load()) {
    std::vector<std::pair<std::string, std::string>> rows;
    std::string title;
    if (!s.runtimeReady) title = s.gameFound ? "Loading game data" : "Waiting for the game";
    else title = s.mode.empty() ? "In menus" : s.mode;
    if (!s.level.empty()) rows.emplace_back("Level", s.level);
    if (s.hour >= 0) rows.emplace_back("Time", FormatHour(s.hour));
    if (s.duration > 0) rows.emplace_back("Survived", FormatTime(s.elapsed) + " / " + FormatTime(s.duration));
    else if (s.elapsed > 0) rows.emplace_back("Survived", FormatTime(s.elapsed));
    char buf[32];
    auto stat = [&](const char* name, float v) {
      if (v < 0) return;
      snprintf(buf, sizeof(buf), "%.0f", v);
      rows.emplace_back(name, buf);
    };
    stat("Sanity", s.sanity);
    stat("Energy", s.energy);
    stat("Psych", s.psych);
    stat("Corruption", s.corruption);
    stat("Noise", s.noise);

    const float pad = 12 * S, lineH = 19 * S, labelW = 80 * S;
    float w = TextSize(fSemi, kLabel, title.c_str()).x;
    for (const auto& r : rows) w = std::max(w, labelW + TextSize(fSemi, kBody, r.second.c_str()).x);
    const ImVec2 size = V(std::max(w, 150 * S) + pad * 2 + 6 * S, pad * 2 + 20 * S + lineH * rows.size());
    const ImVec2 p = CornerPos(g_settings.infoCorner.load(), size, stack);
    dl->AddRectFilled(p, Add(p, size), Col(kSide, 0.85f), 10 * S);
    dl->AddRect(p, Add(p, size), Col(kBorder), 10 * S, 1.f * S);
    dl->AddRectFilled(V(p.x + 1, p.y + 12 * S), V(p.x + 3 * S, p.y + size.y - 12 * S), Col(kAccent), 1.5f * S);
    Text(dl, fSemi, kLabel, V(p.x + pad + 6 * S, p.y + pad - 2 * S), Col(kText), title.c_str());
    for (size_t i = 0; i < rows.size(); ++i) {
      const float y = p.y + pad + 20 * S + i * lineH;
      Text(dl, fReg, kBody, V(p.x + pad + 6 * S, y), Col(kDim), rows[i].first.c_str());
      Text(dl, fSemi, kBody, V(p.x + pad + 6 * S + labelW, y), Col(kText), rows[i].second.c_str());
    }
  }
}

void DrawToast(const Snapshot& s) {
  if (s.toastSerial != g_toastSerial) {
    g_toastSerial = s.toastSerial;
    if (!s.toast.empty()) {
      g_toastText = s.toast;
      g_toastStart = ImGui::GetTime();
    }
  }
  const float age = static_cast<float>(ImGui::GetTime() - g_toastStart);
  const float life = 4.5f;
  if (age < 0.f || age > life || g_toastText.empty()) return;
  g_alpha = 1.f;
  const float a = std::min(EaseOut(age / 0.25f), std::clamp((life - age) / 0.4f, 0.f, 1.f));
  ImDrawList* dl = ImGui::GetForegroundDrawList();
  const ImGuiIO& io = ImGui::GetIO();
  const float maxW = std::min(520 * S, io.DisplaySize.x - 40 * S);
  const std::string text = Fit(fSemi, kBody, g_toastText.c_str(), maxW - 44 * S);
  const ImVec2 ts = TextSize(fSemi, kBody, text.c_str());
  const ImVec2 size = V(ts.x + 44 * S, 38 * S);
  const bool inMenu = Visible();
  const float cx = inMenu ? (g_menuMin.x + g_menuMax.x) * 0.5f : io.DisplaySize.x * 0.5f;
  const float bottom = inMenu ? std::min(g_menuMax.y + 12 * S + size.y, io.DisplaySize.y - 12 * S) : io.DisplaySize.y - 60 * S;
  const ImVec2 p = V(Snap(cx - size.x * 0.5f), Snap(bottom - size.y + (1.f - a) * 10 * S));
  dl->AddRectFilled(V(p.x, p.y + 4 * S), V(p.x + size.x, p.y + size.y + 6 * S), Col(0x000000, 0.25f * a), 10 * S);
  dl->AddRectFilled(p, Add(p, size), Col(kPanel, 0.97f * a), 10 * S);
  dl->AddRect(p, Add(p, size), Col(kBorder, a), 10 * S, 1.f * S);
  dl->AddCircleFilled(V(p.x + 18 * S, p.y + size.y * 0.5f), 3.5f * S, Col(kAccentHi, a));
  Text(dl, fSemi, kBody, V(p.x + 30 * S, p.y + (size.y - ts.y) * 0.5f), Col(kText, a), text.c_str());
}

// ---------------------------------------------------------------------------------------------
// Demo data for the test host (INHEATMOD_TEST_DEMO=1); never used in the game.
// ---------------------------------------------------------------------------------------------
Snapshot DemoSnapshot() {
  Snapshot s;
  s.gameFound = s.runtimeReady = s.mainThread = true;
  s.mode = "Security Office";
  s.level = "Night 3";
  s.hour = 2;
  s.totalHours = 6;
  s.canSkipHour = true;
  s.elapsed = 221;
  s.duration = 480;
  s.sanity = 100;
  for (int i = 0; i < F_Count; ++i) s.avail[i] = Avail::Active;
  for (Feature f : {F_SmartAssign, F_InfPatience, F_CalmStaff, F_AutoClean, F_AutoFuse, F_AutoBomb, F_InfEnergy, F_InfPsych,
                    F_AntiCorruption, F_NoNoise, F_ArcadeFuses, F_ArcadeBomb, F_ArcadeAttacks, F_AutoMinigames})
    s.avail[f] = Avail::Idle;
  s.avail[F_AutoThreats] = Avail::Idle;
  s.count[F_AutoHazards] = 4;
  s.count[F_AutoDoors] = 11;
  s.count[F_UnlimitedMicrowave] = 2;
  const char* nights[] = {"Night 1", "Night 2", "Night 3", "Night 4", "Night 5"};
  for (int i = 0; i < 5; ++i) {
    LevelEntry e;
    e.guid = "night-" + std::to_string(i);
    e.name = nights[i];
    e.group = "Security Office";
    e.number = i + 1;
    e.unlocked = i < 4;
    e.completed = i < 2;
    s.levels.push_back(e);
  }
  LevelEntry boss;
  boss.guid = "boss-1";
  boss.name = "Boss: The Bouncer";
  boss.group = "Boss levels";
  boss.unlocked = true;
  s.levels.push_back(boss);
  return s;
}

// ---------------------------------------------------------------------------------------------
// Style and fonts
// ---------------------------------------------------------------------------------------------
ImVec4 C4(uint32_t rgb, float a = 1.f) {
  return ImVec4(((rgb >> 16) & 0xFF) / 255.f, ((rgb >> 8) & 0xFF) / 255.f, (rgb & 0xFF) / 255.f, a);
}

void BuildStyle(float scale) {
  ImGuiStyle& st = ImGui::GetStyle();
  st = ImGuiStyle();
  st.WindowRounding = 14;
  st.ChildRounding = 10;
  st.FrameRounding = 7;
  st.PopupRounding = 8;
  st.ScrollbarRounding = 3;
  st.GrabRounding = 6;
  st.ScrollbarSize = 6;
  st.ItemSpacing = ImVec2(8, 8);
  st.WindowBorderSize = 0;
  st.ChildBorderSize = 0;
  st.AntiAliasedFill = true;
  st.AntiAliasedLines = true;
  ImVec4* c = st.Colors;
  c[ImGuiCol_Text] = C4(kText);
  c[ImGuiCol_TextDisabled] = C4(kFaint);
  c[ImGuiCol_TextSelectedBg] = C4(kAccent, 0.4f);
  c[ImGuiCol_InputTextCursor] = C4(kAccentHi);
  c[ImGuiCol_WindowBg] = C4(kBg, 0.98f);
  c[ImGuiCol_ChildBg] = C4(kBg, 0.f);
  c[ImGuiCol_PopupBg] = C4(kBg, 0.98f);
  c[ImGuiCol_Border] = C4(kBorder);
  c[ImGuiCol_ScrollbarBg] = C4(kBg, 0.f);
  c[ImGuiCol_ScrollbarGrab] = C4(kBorder);
  c[ImGuiCol_ScrollbarGrabHovered] = C4(kAccent, 0.6f);
  c[ImGuiCol_ScrollbarGrabActive] = C4(kAccent, 0.85f);
  c[ImGuiCol_FrameBg] = C4(kField);
  c[ImGuiCol_Button] = C4(kAccent, 0.8f);
  c[ImGuiCol_ButtonHovered] = C4(kAccentHi, 0.9f);
  c[ImGuiCol_ButtonActive] = C4(kAccent);
  st.ScaleAllSizes(scale);
  st.FontSizeBase = 15.f;
  st.FontScaleMain = scale;
}

ImFont* LoadFont(const char* file) {
  char dir[MAX_PATH] = {};
  if (!GetWindowsDirectoryA(dir, MAX_PATH)) return nullptr;
  const std::string path = std::string(dir) + "\\Fonts\\" + file;
  if (GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES) return nullptr;
  ImFontConfig cfg;
  cfg.OversampleH = 2;
  cfg.OversampleV = 1;
  return ImGui::GetIO().Fonts->AddFontFromFileTTF(path.c_str(), 15.f, &cfg);
}

// Bakes every glyph the menu uses at every size it uses, once, while the menu is closed. Without this
// the first frames that show new text rasterize glyphs on the spot, which is what made opening and
// switching pages stutter.
void Prewarm() {
  static const float sizes[] = {11.f, kSmall, kBody, kLabel, kTitle, kBig};
  static const ImWchar extra[] = {0x2026, 0x00B7, 0x203A, 0x201C, 0x201D, 0x2019};
  for (ImFont* f : {fReg, fSemi, fBold}) {
    if (!f) continue;
    for (float size : sizes) {
      ImFontBaked* baked = f->GetFontBaked(size * S);
      if (!baked) continue;
      for (ImWchar c = 32; c < 127; ++c) baked->FindGlyph(c);
      for (ImWchar c : extra) baked->FindGlyph(c);
    }
  }
}

}  // namespace

void Setup(float scale) {
  S = scale;
  fReg = LoadFont("segoeui.ttf");
  fSemi = LoadFont("seguisb.ttf");
  fBold = LoadFont("segoeuib.ttf");
  ImFont* fallback = fReg ? fReg : ImGui::GetIO().Fonts->AddFontDefault();
  if (!fReg) fReg = fallback;
  if (!fSemi) fSemi = fReg;
  if (!fBold) fBold = fSemi;
  ImGui::GetIO().FontDefault = fReg;
  BuildStyle(scale);
  g_logo[0] = MakeTexture(logo::kRgba48, logo::kSize48);
  g_logo[1] = MakeTexture(logo::kRgba96, logo::kSize96);

  // Test hooks for the screenshot host (not set when the game runs normally).
  char buf[64] = {};
  if (GetEnvironmentVariableA("INHEATMOD_TEST_DEMO", buf, sizeof(buf)) && buf[0] == '1') {
    // Show some switches on and both overlays (in memory only; nothing is saved unless clicked).
    g_demo = true;
    for (Feature f : {F_AutoHazards, F_AutoDoors, F_InfSanity, F_UnlimitedMicrowave, F_InfEnergy, F_AutoMinigames, F_FpsUnlock,
                      F_FpsCounter, F_GameInfo})
      g_settings.on[f] = true;
  }
  if (GetEnvironmentVariableA("INHEATMOD_TEST_TAB", buf, sizeof(buf))) {
    g_page = std::clamp(atoi(buf), 0, static_cast<int>(Pages().size()) - 1);
    g_open = true;
    g_openT = 1.f;
  }
  if (GetEnvironmentVariableA("INHEATMOD_TEST_SEARCH", buf, sizeof(buf))) snprintf(g_search, sizeof(g_search), "%s", buf);
  LOG("menu: ready (scale %.2f)", scale);
}

void Rescale(float scale) {
  S = scale;
  BuildStyle(scale);
  g_warm = false;
  g_navY = -1.f;
}

void Draw(float dt) {
  g_dt = std::clamp(dt, 0.f, 0.05f);
  if (!g_warm) {
    Prewarm();
    g_warm = true;
  }
  g_openT = g_open ? std::min(1.f, g_openT + g_dt / kOpenTime) : std::max(0.f, g_openT - g_dt / kCloseTime);
  g_pageT = std::min(1.f, g_pageT + g_dt / kPageTime);
  if (!g_open) g_dragging = false;
  const Snapshot s = g_demo ? DemoSnapshot() : GetSnapshot();
  DrawOverlays(s);
  if (g_openT > 0.f) DrawMenu(s);
  DrawToast(s);
  g_alpha = 1.f;
}

bool IsOpen() { return g_open.load(); }
bool Visible() { return g_open.load() || g_openT > 0.f; }
void Toggle() {
  g_open = !g_open.load();
  LOG("menu: %s", g_open.load() ? "opened" : "closed");
}
void SetFps(float fps) { g_fps = fps; }

}  // namespace mod::menu
