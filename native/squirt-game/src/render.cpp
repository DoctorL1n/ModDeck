// Draws the ImGui menu on top of the game by hooking DXGI Present (D3D11 and D3D12),
// and keeps game input away from the game while the menu is open.
#include "render.h"

#include <MinHook.h>
#include <d3d11.h>
#include <d3d12.h>
#include <dxgi1_4.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_dx12.h"
#include "imgui_impl_win32.h"
#include "menu.h"
#include "state.h"

// Used by NEXTRAWINPUTBLOCK (the SDK only defines it for kernel headers).
typedef unsigned __int64 QWORD;

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace mod::render {
namespace {

using PresentFn = HRESULT(WINAPI*)(IDXGISwapChain*, UINT, UINT);
using Present1Fn = HRESULT(WINAPI*)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);
using ResizeFn = HRESULT(WINAPI*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);
using Resize1Fn = HRESULT(WINAPI*)(IDXGISwapChain3*, UINT, UINT, UINT, DXGI_FORMAT, UINT, const UINT*, IUnknown* const*);
using ExecuteFn = void(WINAPI*)(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*);
using RawDataFn = UINT(WINAPI*)(HRAWINPUT, UINT, LPVOID, PUINT, UINT);
using RawBufferFn = UINT(WINAPI*)(PRAWINPUT, PUINT, UINT);
using SetCursorPosFn = BOOL(WINAPI*)(int, int);
using ClipCursorFn = BOOL(WINAPI*)(const RECT*);
using GetCursorPosFn = BOOL(WINAPI*)(LPPOINT);
using CreateDevice12Fn = HRESULT(WINAPI*)(IUnknown*, D3D_FEATURE_LEVEL, REFIID, void**);

template <class T>
void SafeRelease(T*& p) {
  if (p) p->Release();
  p = nullptr;
}

// ---------------------------------------------------------------------------------------------
// Renderer state (render thread only, guarded by g_mutex)
// ---------------------------------------------------------------------------------------------
enum class Api { None, D3D11, D3D12 };

struct Frame12 {
  ID3D12CommandAllocator* alloc = nullptr;
  ID3D12Resource* target = nullptr;
  D3D12_CPU_DESCRIPTOR_HANDLE rtv{};
  UINT64 fence = 0;
};

struct Renderer {
  Api api = Api::None;
  IDXGISwapChain* sc = nullptr;
  HWND hwnd = nullptr;
  UINT width = 0, height = 0, buffers = 0;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  bool buffersReady = false;
  bool backendReady = false;  // ImGui_ImplDX11/DX12_Init succeeded
  double lastPresent = 0, lastFrame = 0, fpsStart = 0;
  int fpsFrames = 0;
  float scale = 1.f;
  bool hotkeyDown = false;

  ID3D11Device* dev11 = nullptr;
  ID3D11DeviceContext* ctx11 = nullptr;
  ID3D11RenderTargetView* rtv11 = nullptr;

  ID3D12Device* dev12 = nullptr;
  ID3D12DescriptorHeap* rtvHeap = nullptr;
  ID3D12DescriptorHeap* srvHeap = nullptr;
  ID3D12GraphicsCommandList* cmd = nullptr;
  ID3D12Fence* fence = nullptr;
  HANDLE fenceEvent = nullptr;
  UINT64 fenceValue = 0;
  UINT rtvSize = 0, srvSize = 0;
  std::vector<Frame12> frames;
  std::vector<int> freeSrv;
  DXGI_FORMAT backendFormat = DXGI_FORMAT_UNKNOWN;
};

Renderer R;
// Held while a frame is built and while the window procedure feeds ImGui (they run on different threads).
// Recursive: SetCapture inside the ImGui message handler can re-enter the window procedure.
std::recursive_mutex g_mutex;
std::atomic<bool> g_imgui{false};  // ImGui context + Win32 backend created
HWND g_imguiHwnd = nullptr;
WNDPROC g_origWndProc = nullptr;
bool g_failed = false;
thread_local bool t_inPresent = false;

// D3D12 command queue captured from ExecuteCommandLists.
std::atomic<ID3D12CommandQueue*> g_queue{nullptr};
std::atomic<ID3D12Device*> g_wantDevice{nullptr};
std::atomic<bool> g_queueLocked{false};  // the D3D12 backend is running on the captured queue

std::atomic<int> g_activeApi{0};
std::atomic<bool> g_presentSeen{false};

// Mouse wheel read from raw input (for games that turn off legacy mouse messages).
std::atomic<int> g_rawWheel{0};
std::atomic<double> g_lastWheelMsg{-100.0};

// Original functions.
PresentFn oPresent[2] = {};
Present1Fn oPresent1[2] = {};
ResizeFn oResize[2] = {};
Resize1Fn oResize1[2] = {};
ExecuteFn oExecute = nullptr;
RawDataFn oRawData = nullptr;
RawBufferFn oRawBuffer = nullptr;
SetCursorPosFn oSetCursorPos = nullptr;
ClipCursorFn oClipCursor = nullptr;
GetCursorPosFn oGetCursorPos = nullptr;

bool MenuWantsInput() { return g_imgui && menu::IsOpen(); }

// ---------------------------------------------------------------------------------------------
// D3D12 descriptor allocator for ImGui textures
// ---------------------------------------------------------------------------------------------
constexpr int kSrvCount = 64;

void SrvAlloc(ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE* cpu, D3D12_GPU_DESCRIPTOR_HANDLE* gpu) {
  if (R.freeSrv.empty()) {
    cpu->ptr = 0;
    gpu->ptr = 0;
    return;
  }
  const int i = R.freeSrv.back();
  R.freeSrv.pop_back();
  cpu->ptr = R.srvHeap->GetCPUDescriptorHandleForHeapStart().ptr + static_cast<SIZE_T>(i) * R.srvSize;
  gpu->ptr = R.srvHeap->GetGPUDescriptorHandleForHeapStart().ptr + static_cast<UINT64>(i) * R.srvSize;
}

void SrvFree(ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE cpu, D3D12_GPU_DESCRIPTOR_HANDLE) {
  const int i = static_cast<int>((cpu.ptr - R.srvHeap->GetCPUDescriptorHandleForHeapStart().ptr) / R.srvSize);
  R.freeSrv.push_back(i);
}

void WaitGpuIdle() {
  if (!R.fence || !R.fenceEvent || !g_queue.load()) return;
  const UINT64 v = ++R.fenceValue;
  if (FAILED(g_queue.load()->Signal(R.fence, v))) return;
  if (R.fence->GetCompletedValue() < v) {
    R.fence->SetEventOnCompletion(v, R.fenceEvent);
    WaitForSingleObject(R.fenceEvent, 1000);
  }
}

// ---------------------------------------------------------------------------------------------
// Backbuffers
// ---------------------------------------------------------------------------------------------
void ReleaseBuffers() {
  if (R.api == Api::D3D12) {
    WaitGpuIdle();
    for (Frame12& f : R.frames) SafeRelease(f.target);
  }
  SafeRelease(R.rtv11);
  R.buffersReady = false;
}

bool CreateBuffers() {
  if (R.buffersReady) return true;
  if (R.api == Api::D3D11) {
    ID3D11Texture2D* back = nullptr;
    if (FAILED(R.sc->GetBuffer(0, IID_PPV_ARGS(&back)))) return false;
    const HRESULT hr = R.dev11->CreateRenderTargetView(back, nullptr, &R.rtv11);
    back->Release();
    if (FAILED(hr)) return false;
  } else if (R.api == Api::D3D12) {
    if (R.frames.size() != R.buffers) return false;
    for (UINT i = 0; i < R.buffers; ++i) {
      Frame12& f = R.frames[i];
      if (FAILED(R.sc->GetBuffer(i, IID_PPV_ARGS(&f.target)))) return false;
      R.dev12->CreateRenderTargetView(f.target, nullptr, f.rtv);
    }
  }
  R.buffersReady = true;
  return true;
}

// ---------------------------------------------------------------------------------------------
// Backend lifetime
// ---------------------------------------------------------------------------------------------
LRESULT CALLBACK HookedWndProc(HWND, UINT, WPARAM, LPARAM);

void ShutdownBackend() {
  if (R.api == Api::None) return;
  ReleaseBuffers();
  if (R.api == Api::D3D11) {
    if (R.backendReady) ImGui_ImplDX11_Shutdown();
    SafeRelease(R.ctx11);
    SafeRelease(R.dev11);
  } else {
    if (R.backendReady) ImGui_ImplDX12_Shutdown();
    for (Frame12& f : R.frames) SafeRelease(f.alloc);
    R.frames.clear();
    SafeRelease(R.cmd);
    SafeRelease(R.rtvHeap);
    SafeRelease(R.srvHeap);
    SafeRelease(R.fence);
    if (R.fenceEvent) CloseHandle(R.fenceEvent);
    R.fenceEvent = nullptr;
    SafeRelease(R.dev12);
    g_wantDevice = nullptr;
    g_queueLocked = false;
  }
  R.backendReady = false;
  R.api = Api::None;
  LOG("renderer: backend shut down");
}

bool EnsureImGui(HWND hwnd) {
  if (!g_imgui) {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    io.ConfigErrorRecoveryEnableAssert = false;
    io.ConfigErrorRecoveryEnableTooltip = false;
    menu::Setup(R.scale);
    g_imgui = true;
  }
  if (g_imguiHwnd != hwnd) {
    if (g_imguiHwnd) {
      if (g_origWndProc) SetWindowLongPtrW(g_imguiHwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(g_origWndProc));
      ImGui_ImplWin32_Shutdown();
    }
    ImGui_ImplWin32_Init(hwnd);
    g_origWndProc = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&HookedWndProc)));
    g_imguiHwnd = hwnd;
    LOG("renderer: attached to window %p", static_cast<void*>(hwnd));
  }
  return true;
}

bool InitD3D11(ID3D11Device* dev) {
  R.api = Api::D3D11;
  R.dev11 = dev;
  dev->GetImmediateContext(&R.ctx11);
  if (!ImGui_ImplDX11_Init(R.dev11, R.ctx11)) return false;
  R.backendReady = true;
  g_activeApi = 11;
  LOG("renderer: Direct3D 11 (%ux%u, format %d)", R.width, R.height, static_cast<int>(R.format));
  return true;
}

bool InitD3D12(ID3D12Device* dev) {
  R.api = Api::D3D12;
  R.dev12 = dev;
  g_wantDevice = dev;
  ID3D12CommandQueue* queue = g_queue.load();
  if (!queue) return false;  // wait until the game submits work so we know its queue
  ID3D12Device* queueDevice = nullptr;
  if (FAILED(queue->GetDevice(IID_PPV_ARGS(&queueDevice))) || queueDevice != dev) {
    SafeRelease(queueDevice);
    return false;
  }
  queueDevice->Release();

  D3D12_DESCRIPTOR_HEAP_DESC rtvDesc{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, R.buffers, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
  D3D12_DESCRIPTOR_HEAP_DESC srvDesc{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kSrvCount,
                                     D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
  if (FAILED(dev->CreateDescriptorHeap(&rtvDesc, IID_PPV_ARGS(&R.rtvHeap))) ||
      FAILED(dev->CreateDescriptorHeap(&srvDesc, IID_PPV_ARGS(&R.srvHeap))))
    return false;
  R.rtvSize = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
  R.srvSize = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
  R.freeSrv.clear();
  for (int i = kSrvCount - 1; i >= 0; --i) R.freeSrv.push_back(i);

  R.frames.assign(R.buffers, Frame12{});
  for (UINT i = 0; i < R.buffers; ++i) {
    Frame12& f = R.frames[i];
    if (FAILED(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&f.alloc)))) return false;
    f.rtv.ptr = R.rtvHeap->GetCPUDescriptorHandleForHeapStart().ptr + static_cast<SIZE_T>(i) * R.rtvSize;
  }
  if (FAILED(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, R.frames[0].alloc, nullptr,
                                    IID_PPV_ARGS(&R.cmd))))
    return false;
  R.cmd->Close();
  if (FAILED(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&R.fence)))) return false;
  R.fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);

  ImGui_ImplDX12_InitInfo info;
  info.Device = dev;
  info.CommandQueue = queue;
  info.NumFramesInFlight = static_cast<int>(R.buffers);
  info.RTVFormat = R.format;
  info.DSVFormat = DXGI_FORMAT_UNKNOWN;
  info.SrvDescriptorHeap = R.srvHeap;
  info.SrvDescriptorAllocFn = &SrvAlloc;
  info.SrvDescriptorFreeFn = &SrvFree;
  if (!ImGui_ImplDX12_Init(&info)) return false;
  R.backendReady = true;
  g_activeApi = 12;
  R.backendFormat = R.format;
  g_queueLocked = true;
  LOG("renderer: Direct3D 12 (%ux%u, %u buffers, format %d)", R.width, R.height, R.buffers, static_cast<int>(R.format));
  return true;
}

bool InitBackend() {
  ID3D11Device* dev11 = nullptr;
  if (SUCCEEDED(R.sc->GetDevice(IID_PPV_ARGS(&dev11)))) {
    EnsureImGui(R.hwnd);
    if (InitD3D11(dev11)) return true;
    LOG("renderer: Direct3D 11 backend failed to start");
    ShutdownBackend();
    return false;
  }
  ID3D12Device* dev12 = nullptr;
  if (SUCCEEDED(R.sc->GetDevice(IID_PPV_ARGS(&dev12)))) {
    if (!g_queue.load()) {
      g_wantDevice = dev12;
      dev12->Release();
      return false;
    }
    EnsureImGui(R.hwnd);
    if (InitD3D12(dev12)) return true;
    // Partially created: undo and retry on a later frame.
    static int failures = 0;
    if (++failures <= 3) LOG("renderer: Direct3D 12 backend failed to start (attempt %d)", failures);
    ShutdownBackend();
    return false;
  }
  return false;
}

// ---------------------------------------------------------------------------------------------
// Frame
// ---------------------------------------------------------------------------------------------
void UpdateInput() {
  ImGuiIO& io = ImGui::GetIO();
  io.DisplaySize = ImVec2(static_cast<float>(R.width), static_cast<float>(R.height));
  const bool foreground = GetForegroundWindow() == R.hwnd;
  RECT rc{};
  GetClientRect(R.hwnd, &rc);
  const float cw = static_cast<float>(std::max<LONG>(1, rc.right - rc.left));
  const float ch = static_cast<float>(std::max<LONG>(1, rc.bottom - rc.top));
  POINT p{};
  if (foreground && GetCursorPos(&p) && ScreenToClient(R.hwnd, &p))
    io.AddMousePosEvent(static_cast<float>(p.x) * R.width / cw, static_cast<float>(p.y) * R.height / ch);
  if (menu::Visible() && foreground) {
    // Some games read the mouse through raw input only, so the window never sees click messages.
    io.AddMouseButtonEvent(0, (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0);
    io.AddMouseButtonEvent(1, (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0);
    const int wheel = g_rawWheel.exchange(0);
    if (wheel != 0 && Now() - g_lastWheelMsg.load() > 2.0) io.AddMouseWheelEvent(0.f, static_cast<float>(wheel) / WHEEL_DELTA);
  } else {
    g_rawWheel = 0;
  }
  // Draw our own cursor if the game keeps the system cursor hidden.
  CURSORINFO ci{sizeof(ci)};
  const bool systemCursor = GetCursorInfo(&ci) && (ci.flags & CURSOR_SHOWING) != 0;
  io.MouseDrawCursor = menu::IsOpen() && foreground && !systemCursor;
  // INSERT toggles the menu (polled: the game may consume keyboard messages).
  const bool down = foreground && (GetAsyncKeyState(VK_INSERT) & 0x8000) != 0;
  if (down && !R.hotkeyDown) menu::Toggle();
  R.hotkeyDown = down;
  g_menuOpen = menu::IsOpen();
}

void RenderD3D11(ImDrawData* dd) {
  ID3D11RenderTargetView* oldRtv[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT] = {};
  ID3D11DepthStencilView* oldDsv = nullptr;
  R.ctx11->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, oldRtv, &oldDsv);
  R.ctx11->OMSetRenderTargets(1, &R.rtv11, nullptr);
  ImGui_ImplDX11_RenderDrawData(dd);
  R.ctx11->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, oldRtv, oldDsv);
  for (auto*& v : oldRtv) SafeRelease(v);
  SafeRelease(oldDsv);
}

void RenderD3D12(ImDrawData* dd) {
  IDXGISwapChain3* sc3 = nullptr;
  if (FAILED(R.sc->QueryInterface(IID_PPV_ARGS(&sc3)))) return;
  const UINT index = sc3->GetCurrentBackBufferIndex();
  sc3->Release();
  if (index >= R.frames.size()) return;
  Frame12& f = R.frames[index];
  if (R.fence->GetCompletedValue() < f.fence) {
    R.fence->SetEventOnCompletion(f.fence, R.fenceEvent);
    WaitForSingleObject(R.fenceEvent, 100);
  }
  f.alloc->Reset();
  R.cmd->Reset(f.alloc, nullptr);

  D3D12_RESOURCE_BARRIER barrier{};
  barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
  barrier.Transition.pResource = f.target;
  barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
  barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
  barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
  R.cmd->ResourceBarrier(1, &barrier);
  R.cmd->OMSetRenderTargets(1, &f.rtv, FALSE, nullptr);
  R.cmd->SetDescriptorHeaps(1, &R.srvHeap);
  ImGui_ImplDX12_RenderDrawData(dd, R.cmd);
  std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
  R.cmd->ResourceBarrier(1, &barrier);
  R.cmd->Close();

  ID3D12CommandList* lists[] = {R.cmd};
  ID3D12CommandQueue* queue = g_queue.load();
  oExecute(queue, 1, lists);
  queue->Signal(R.fence, ++R.fenceValue);
  f.fence = R.fenceValue;
}

void PresentImpl(void* ctx) {
  IDXGISwapChain* sc = static_cast<IDXGISwapChain*>(ctx);
  const double now = Now();
  DXGI_SWAP_CHAIN_DESC desc{};
  if (FAILED(sc->GetDesc(&desc)) || !desc.OutputWindow) return;

  if (sc != R.sc) {
    // Follow the game if it recreates its swap chain; ignore other swap chains meanwhile.
    if (R.sc && now - R.lastPresent < 1.5) return;
    if (!IsWindowVisible(desc.OutputWindow)) return;
    ShutdownBackend();
    R.sc = sc;
  }
  R.lastPresent = now;

  const bool changed = desc.BufferDesc.Width != R.width || desc.BufferDesc.Height != R.height ||
                       desc.BufferCount != R.buffers || desc.BufferDesc.Format != R.format ||
                       desc.OutputWindow != R.hwnd;
  if (changed) {
    const bool needsNewBackend = R.api == Api::D3D12 && (desc.BufferCount != R.buffers || desc.BufferDesc.Format != R.backendFormat);
    ReleaseBuffers();
    if (needsNewBackend) ShutdownBackend();
    R.width = desc.BufferDesc.Width;
    R.height = desc.BufferDesc.Height;
    R.buffers = desc.BufferCount;
    R.format = desc.BufferDesc.Format;
    R.hwnd = desc.OutputWindow;
    const float scale = std::clamp(static_cast<float>(R.height) / 1080.f, 0.92f, 2.5f);
    if (g_imgui && std::abs(scale - R.scale) > 0.04f) menu::Rescale(scale);
    R.scale = scale;
  }
  if (R.api == Api::None && !InitBackend()) return;
  if (R.hwnd != g_imguiHwnd) EnsureImGui(R.hwnd);
  if (!CreateBuffers()) return;

  // Timing and FPS.
  const float dt = R.lastFrame > 0 ? static_cast<float>(std::clamp(now - R.lastFrame, 1e-4, 0.25)) : 1.f / 60.f;
  R.lastFrame = now;
  ++R.fpsFrames;
  if (now - R.fpsStart >= 0.5) {
    menu::SetFps(static_cast<float>(R.fpsFrames / (now - R.fpsStart)));
    R.fpsStart = now;
    R.fpsFrames = 0;
  }

  if (R.api == Api::D3D11) ImGui_ImplDX11_NewFrame();
  else ImGui_ImplDX12_NewFrame();
  ImGui_ImplWin32_NewFrame();
  UpdateInput();
  ImGui::GetIO().DeltaTime = dt;
  ImGui::NewFrame();
  menu::Draw(dt);
  ImGui::Render();
  ImDrawData* dd = ImGui::GetDrawData();
  if (!dd || dd->TotalVtxCount == 0) return;
  if (R.api == Api::D3D11) RenderD3D11(dd);
  else RenderD3D12(dd);
}

void OnPresent(IDXGISwapChain* sc, UINT flags) {
  g_presentSeen = true;
  if (g_failed || t_inPresent || (flags & DXGI_PRESENT_TEST)) return;
  t_inPresent = true;
  {
    std::lock_guard<std::recursive_mutex> lock(g_mutex);
    static int faults = 0;
    if (!SafeCall(PresentImpl, sc)) {
      LOG("renderer: frame faulted");
      if (++faults >= 3) {
        g_failed = true;
        LOG("renderer: disabled after repeated faults");
      }
    }
  }
  t_inPresent = false;
}

void OnResize(IDXGISwapChain* sc) {
  std::lock_guard<std::recursive_mutex> lock(g_mutex);
  if (sc == R.sc) ReleaseBuffers();
}

template <int I>
HRESULT WINAPI hkPresent(IDXGISwapChain* sc, UINT sync, UINT flags) {
  OnPresent(sc, flags);
  return oPresent[I](sc, sync, flags);
}
template <int I>
HRESULT WINAPI hkPresent1(IDXGISwapChain1* sc, UINT sync, UINT flags, const DXGI_PRESENT_PARAMETERS* params) {
  OnPresent(sc, flags);
  return oPresent1[I](sc, sync, flags, params);
}
template <int I>
HRESULT WINAPI hkResize(IDXGISwapChain* sc, UINT count, UINT w, UINT h, DXGI_FORMAT fmt, UINT flags) {
  OnResize(sc);
  return oResize[I](sc, count, w, h, fmt, flags);
}
template <int I>
HRESULT WINAPI hkResize1(IDXGISwapChain3* sc, UINT count, UINT w, UINT h, DXGI_FORMAT fmt, UINT flags,
                         const UINT* mask, IUnknown* const* queues) {
  OnResize(sc);
  return oResize1[I](sc, count, w, h, fmt, flags, mask, queues);
}

void WINAPI hkExecute(ID3D12CommandQueue* queue, UINT count, ID3D12CommandList* const* lists) {
  ID3D12CommandQueue* current = g_queue.load();
  ID3D12Device* want = g_wantDevice.load();
  if (queue != current && !g_queueLocked.load() && (!current || want)) {
    const D3D12_COMMAND_QUEUE_DESC d = queue->GetDesc();
    ID3D12Device* dev = nullptr;
    if (d.Type == D3D12_COMMAND_LIST_TYPE_DIRECT && SUCCEEDED(queue->GetDevice(IID_PPV_ARGS(&dev)))) {
      const bool fits = !want || dev == want;
      bool currentFits = false;
      if (current && want) {
        ID3D12Device* cd = nullptr;
        if (SUCCEEDED(current->GetDevice(IID_PPV_ARGS(&cd)))) {
          currentFits = cd == want;
          cd->Release();
        }
      }
      if (fits && (!current || !currentFits)) {
        queue->AddRef();
        g_queue = queue;
        LOG("renderer: captured D3D12 command queue %p", static_cast<void*>(queue));
      }
      dev->Release();
    }
  }
  oExecute(queue, count, lists);
}

// ---------------------------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------------------------
void ReadRawWheel(HRAWINPUT h) {
  RAWINPUT ri{};
  UINT size = sizeof(ri);
  const UINT r = oRawData ? oRawData(h, RID_INPUT, &ri, &size, sizeof(RAWINPUTHEADER))
                          : GetRawInputData(h, RID_INPUT, &ri, &size, sizeof(RAWINPUTHEADER));
  if (r == static_cast<UINT>(-1) || ri.header.dwType != RIM_TYPEMOUSE) return;
  if (ri.data.mouse.usButtonFlags & RI_MOUSE_WHEEL) g_rawWheel += static_cast<SHORT>(ri.data.mouse.usButtonData);
}

LRESULT CALLBACK HookedWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  if (msg == WM_MOUSEWHEEL) g_lastWheelMsg = Now();
  if (MenuWantsInput()) {
    LRESULT handled = 0;
    {
      std::lock_guard<std::recursive_mutex> lock(g_mutex);
      handled = ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam);
    }
    switch (msg) {
      case WM_INPUT:
        ReadRawWheel(reinterpret_cast<HRAWINPUT>(lParam));
        return DefWindowProcW(hwnd, msg, wParam, lParam);  // let Windows clean up, keep it from the game
      case WM_MOUSEMOVE:
      case WM_LBUTTONDOWN:
      case WM_LBUTTONUP:
      case WM_LBUTTONDBLCLK:
      case WM_RBUTTONDOWN:
      case WM_RBUTTONUP:
      case WM_RBUTTONDBLCLK:
      case WM_MBUTTONDOWN:
      case WM_MBUTTONUP:
      case WM_MBUTTONDBLCLK:
      case WM_MOUSEWHEEL:
      case WM_MOUSEHWHEEL:
      case WM_XBUTTONDOWN:
      case WM_XBUTTONUP:
      case WM_XBUTTONDBLCLK:
      case WM_KEYDOWN:
      case WM_KEYUP:
      case WM_CHAR:
        return 0;
      case WM_SETCURSOR:
        if (LOWORD(lParam) == HTCLIENT) {
          SetCursor(LoadCursorA(nullptr, IDC_ARROW));
          return TRUE;
        }
        break;
      default:
        if (handled) return handled;
        break;
    }
  }
  return CallWindowProcW(g_origWndProc, hwnd, msg, wParam, lParam);
}

void BlankRawInput(RAWINPUT* ri) {
  if (ri->header.dwType == RIM_TYPEMOUSE) {
    ri->data.mouse.lLastX = 0;
    ri->data.mouse.lLastY = 0;
    ri->data.mouse.usButtonFlags = 0;
    ri->data.mouse.usButtonData = 0;
  } else if (ri->header.dwType == RIM_TYPEKEYBOARD) {
    ri->data.keyboard.VKey = 0xFF;  // "no key": ignored by games
    ri->data.keyboard.MakeCode = 0;
  }
}

UINT WINAPI hkGetRawInputData(HRAWINPUT h, UINT cmd, LPVOID data, PUINT size, UINT header) {
  const UINT r = oRawData(h, cmd, data, size, header);
  if (MenuWantsInput() && data && cmd == RID_INPUT && r != static_cast<UINT>(-1) && r >= sizeof(RAWINPUTHEADER))
    BlankRawInput(static_cast<RAWINPUT*>(data));
  return r;
}

UINT WINAPI hkGetRawInputBuffer(PRAWINPUT data, PUINT size, UINT header) {
  const UINT r = oRawBuffer(data, size, header);
  if (MenuWantsInput() && data && r != static_cast<UINT>(-1)) {
    RAWINPUT* ri = data;
    for (UINT i = 0; i < r; ++i) {
      BlankRawInput(ri);
      ri = NEXTRAWINPUTBLOCK(ri);
    }
  }
  return r;
}

BOOL WINAPI hkSetCursorPos(int x, int y) { return MenuWantsInput() ? TRUE : oSetCursorPos(x, y); }
BOOL WINAPI hkClipCursor(const RECT* rect) { return oClipCursor(MenuWantsInput() ? nullptr : rect); }

// While the menu is open the game sees the cursor resting in the middle of its window, so moving the
// mouse to the menu (or to a screen edge) doesn't turn the camera. The menu itself reads the real
// position: it asks from inside Present, on the render thread.
BOOL WINAPI hkGetCursorPos(LPPOINT p) {
  if (!p || t_inPresent || !MenuWantsInput()) return oGetCursorPos(p);
  RECT rc{};
  HWND hwnd = g_imguiHwnd;
  if (!hwnd || !GetClientRect(hwnd, &rc)) return oGetCursorPos(p);
  POINT c{(rc.right - rc.left) / 2, (rc.bottom - rc.top) / 2};
  ClientToScreen(hwnd, &c);
  *p = c;
  return TRUE;
}

// ---------------------------------------------------------------------------------------------
// Installation
// ---------------------------------------------------------------------------------------------
std::vector<void*> g_hooked;

template <class T>
bool Hook(void* target, void* detour, T& original, const char* what) {
  if (!target) return false;
  if (std::find(g_hooked.begin(), g_hooked.end(), target) != g_hooked.end()) return true;  // already hooked
  MH_STATUS s = MH_CreateHook(target, detour, reinterpret_cast<void**>(&original));
  if (s == MH_OK) s = MH_EnableHook(target);
  LOG("hook %s: %s", what, MH_StatusToString(s));
  if (s != MH_OK) return false;
  g_hooked.push_back(target);
  return true;
}

HWND DummyWindow() {
  WNDCLASSEXW wc{sizeof(wc)};
  wc.lpfnWndProc = DefWindowProcW;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = L"SquirtGameModDummy";
  RegisterClassExW(&wc);
  return CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, nullptr, nullptr,
                         wc.hInstance, nullptr);
}

void HookSwapChain(IDXGISwapChain* sc, int slot) {
  void** vt = *reinterpret_cast<void***>(sc);
  switch (slot) {
    case 0:
      Hook(vt[8], reinterpret_cast<void*>(&hkPresent<0>), oPresent[0], "Present");
      Hook(vt[13], reinterpret_cast<void*>(&hkResize<0>), oResize[0], "ResizeBuffers");
      break;
    default:
      Hook(vt[8], reinterpret_cast<void*>(&hkPresent<1>), oPresent[1], "Present (D3D12)");
      Hook(vt[13], reinterpret_cast<void*>(&hkResize<1>), oResize[1], "ResizeBuffers (D3D12)");
      break;
  }
  IDXGISwapChain1* sc1 = nullptr;
  if (SUCCEEDED(sc->QueryInterface(IID_PPV_ARGS(&sc1)))) {
    void** vt1 = *reinterpret_cast<void***>(sc1);
    if (slot == 0) Hook(vt1[22], reinterpret_cast<void*>(&hkPresent1<0>), oPresent1[0], "Present1");
    else Hook(vt1[22], reinterpret_cast<void*>(&hkPresent1<1>), oPresent1[1], "Present1 (D3D12)");
    sc1->Release();
  }
  IDXGISwapChain3* sc3 = nullptr;
  if (SUCCEEDED(sc->QueryInterface(IID_PPV_ARGS(&sc3)))) {
    void** vt3 = *reinterpret_cast<void***>(sc3);
    if (slot == 0) Hook(vt3[39], reinterpret_cast<void*>(&hkResize1<0>), oResize1[0], "ResizeBuffers1");
    else Hook(vt3[39], reinterpret_cast<void*>(&hkResize1<1>), oResize1[1], "ResizeBuffers1 (D3D12)");
    sc3->Release();
  }
}

bool HookD3D11(HWND hwnd) {
  DXGI_SWAP_CHAIN_DESC desc{};
  desc.BufferCount = 2;
  desc.BufferDesc.Width = 64;
  desc.BufferDesc.Height = 64;
  desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  desc.OutputWindow = hwnd;
  desc.SampleDesc.Count = 1;
  desc.Windowed = TRUE;
  desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
  const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
  IDXGISwapChain* sc = nullptr;
  ID3D11Device* dev = nullptr;
  ID3D11DeviceContext* ctx = nullptr;
  HRESULT hr = E_FAIL;
  for (D3D_DRIVER_TYPE type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
    hr = D3D11CreateDeviceAndSwapChain(nullptr, type, nullptr, 0, levels, 2, D3D11_SDK_VERSION, &desc, &sc, &dev,
                                       nullptr, &ctx);
    if (SUCCEEDED(hr)) break;
  }
  if (FAILED(hr)) {
    LOG("renderer: dummy D3D11 swap chain failed (0x%08lx)", hr);
    return false;
  }
  HookSwapChain(sc, 0);
  sc->Release();
  ctx->Release();
  dev->Release();
  return true;
}

bool HookD3D12(HWND hwnd) {
  // Only if the game itself loaded Direct3D 12.
  HMODULE d3d12 = GetModuleHandleW(L"d3d12.dll");
  if (!d3d12) return false;
  auto create = reinterpret_cast<CreateDevice12Fn>(GetProcAddress(d3d12, "D3D12CreateDevice"));
  if (!create) return false;
  ID3D12Device* dev = nullptr;
  if (FAILED(create(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&dev)))) {
    LOG("renderer: dummy D3D12 device failed");
    return false;
  }
  D3D12_COMMAND_QUEUE_DESC qd{};
  qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
  ID3D12CommandQueue* queue = nullptr;
  IDXGIFactory2* factory = nullptr;
  IDXGISwapChain1* sc = nullptr;
  bool ok = false;
  if (SUCCEEDED(dev->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue)))) {
    void** vt = *reinterpret_cast<void***>(queue);
    ok = Hook(vt[10], reinterpret_cast<void*>(&hkExecute), oExecute, "ExecuteCommandLists");
    if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
      DXGI_SWAP_CHAIN_DESC1 sd{};
      sd.Width = 64;
      sd.Height = 64;
      sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
      sd.SampleDesc.Count = 1;
      sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
      sd.BufferCount = 2;
      sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
      if (SUCCEEDED(factory->CreateSwapChainForHwnd(queue, hwnd, &sd, nullptr, nullptr, &sc))) HookSwapChain(sc, 1);
    }
  }
  SafeRelease(sc);
  SafeRelease(factory);
  SafeRelease(queue);
  SafeRelease(dev);
  return ok;
}

}  // namespace

int ActiveApi() { return g_activeApi.load(); }
bool PresentSeen() { return g_presentSeen.load(); }

bool Install() {
  static bool hooked11 = false, hooked12 = false, hookedInput = false;
  static int tries12 = 0;
  if (!hookedInput) {
    Hook(reinterpret_cast<void*>(&GetRawInputData), reinterpret_cast<void*>(&hkGetRawInputData), oRawData, "GetRawInputData");
    Hook(reinterpret_cast<void*>(&GetRawInputBuffer), reinterpret_cast<void*>(&hkGetRawInputBuffer), oRawBuffer,
         "GetRawInputBuffer");
    Hook(reinterpret_cast<void*>(&SetCursorPos), reinterpret_cast<void*>(&hkSetCursorPos), oSetCursorPos, "SetCursorPos");
    Hook(reinterpret_cast<void*>(&GetCursorPos), reinterpret_cast<void*>(&hkGetCursorPos), oGetCursorPos, "GetCursorPos");
    Hook(reinterpret_cast<void*>(&ClipCursor), reinterpret_cast<void*>(&hkClipCursor), oClipCursor, "ClipCursor");
    hookedInput = true;
  }
  const bool want12 = !hooked12 && tries12 < 3 && GetModuleHandleW(L"d3d12.dll") != nullptr;
  if (hooked11 && !want12) return hooked12 || hooked11;
  HWND hwnd = DummyWindow();
  if (!hwnd) {
    LOG("renderer: couldn't create a dummy window");
    return hooked11 || hooked12;
  }
  if (!hooked11) hooked11 = HookD3D11(hwnd);
  if (want12) {
    ++tries12;
    hooked12 = HookD3D12(hwnd);
  }
  DestroyWindow(hwnd);
  LOG("renderer: hooks installed (d3d11=%d, d3d12=%d)", hooked11, hooked12);
  return hooked11 || hooked12;
}

}  // namespace mod::render
