// Test host for InHeatMod.dll: opens a Direct3D 11 or 12 window that draws a fake "scene", loads the
// DLL, lets it render for a few seconds and saves a PNG of the window. Used to check the menu renders
// without starting the game.
//
//   inheat-host.exe --api d3d11|d3d12 --dll InHeatMod.dll --out shot.png [--size 1600x900] [--seconds 4]
//
// Set INHEATMOD_TEST_TAB=<0-4> (menu opens on that tab) and INHEATMOD_TEST_DEMO=1 (fake game data) first.
#include <windows.h>
#include <d3d11_1.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wincodec.h>

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#ifndef PW_RENDERFULLCONTENT
#define PW_RENDERFULLCONTENT 0x00000002
#endif

namespace {

struct Args {
  std::wstring api = L"d3d11", dll, out;
  int width = 1600, height = 900;
  double seconds = 4.0;
};

template <class T>
void Release(T*& p) {
  if (p) p->Release();
  p = nullptr;
}

LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_DESTROY) PostQuitMessage(0);
  return DefWindowProcW(h, m, w, l);
}

double Seconds() {
  static LARGE_INTEGER f{}, t0{};
  if (!f.QuadPart) {
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t0);
  }
  LARGE_INTEGER t;
  QueryPerformanceCounter(&t);
  return static_cast<double>(t.QuadPart - t0.QuadPart) / f.QuadPart;
}

// A fake scene: a dark room with a few coloured blocks so the menu's transparency is visible.
struct Block {
  D3D12_RECT r;
  float c[4];
};
std::vector<Block> Scene(int w, int h, double t) {
  std::vector<Block> b;
  const float pulse = 0.5f + 0.5f * static_cast<float>(std::sin(t * 2.0));
  b.push_back({{0, h * 2 / 3, w, h}, {0.10f, 0.06f, 0.12f, 1}});
  b.push_back({{w / 10, h / 5, w / 10 + w / 6, h * 2 / 3}, {0.35f, 0.12f, 0.30f, 1}});
  b.push_back({{w * 7 / 10, h / 4, w * 7 / 10 + w / 7, h * 2 / 3}, {0.12f, 0.22f, 0.40f, 1}});
  b.push_back({{w * 2 / 5, h / 8, w * 3 / 5, h / 8 + h / 10}, {0.9f * pulse, 0.3f, 0.6f, 1}});
  for (int i = 0; i < 12; ++i) b.push_back({{i * w / 12, h * 2 / 3 - 4, i * w / 12 + w / 24, h * 2 / 3}, {0.95f, 0.75f, 0.3f, 1}});
  return b;
}
const float kClear[4] = {0.05f, 0.04f, 0.07f, 1.f};

bool SavePng(HWND hwnd, const std::wstring& path) {
  RECT rc{};
  GetClientRect(hwnd, &rc);
  const int w = rc.right, h = rc.bottom;
  HDC wdc = GetDC(hwnd);
  HDC mdc = CreateCompatibleDC(wdc);
  BITMAPINFO bi{};
  bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bi.bmiHeader.biWidth = w;
  bi.bmiHeader.biHeight = -h;
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  bi.bmiHeader.biCompression = BI_RGB;
  void* bits = nullptr;
  HBITMAP bmp = CreateDIBSection(wdc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
  HGDIOBJ old = SelectObject(mdc, bmp);
  BOOL ok = PrintWindow(hwnd, mdc, PW_CLIENTONLY | PW_RENDERFULLCONTENT);
  // Fall back to the composed screen if PrintWindow returned nothing.
  bool black = true;
  const uint32_t* px = static_cast<const uint32_t*>(bits);
  for (int i = 0; i < w * h && black; i += 97) black = (px[i] & 0xFFFFFF) == 0;
  if (!ok || black) {
    POINT p{0, 0};
    ClientToScreen(hwnd, &p);
    HDC sdc = GetDC(nullptr);
    BitBlt(mdc, 0, 0, w, h, sdc, p.x, p.y, SRCCOPY);
    ReleaseDC(nullptr, sdc);
    wprintf(L"PrintWindow gave no image, used a screen copy\n");
  }
  GdiFlush();
  uint32_t* pixels = static_cast<uint32_t*>(bits);
  for (int i = 0; i < w * h; ++i) pixels[i] |= 0xFF000000;

  bool saved = false;
  IWICImagingFactory* factory = nullptr;
  IWICStream* stream = nullptr;
  IWICBitmapEncoder* encoder = nullptr;
  IWICBitmapFrameEncode* frame = nullptr;
  if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) &&
      SUCCEEDED(factory->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
      SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) &&
      SUCCEEDED(encoder->Initialize(stream, WICBitmapEncoderNoCache)) && SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) &&
      SUCCEEDED(frame->Initialize(nullptr)) && SUCCEEDED(frame->SetSize(w, h))) {
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    saved = SUCCEEDED(frame->SetPixelFormat(&fmt)) && SUCCEEDED(frame->WritePixels(h, w * 4, w * h * 4, static_cast<BYTE*>(bits))) &&
            SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
  }
  Release(frame);
  Release(encoder);
  Release(stream);
  Release(factory);
  SelectObject(mdc, old);
  DeleteObject(bmp);
  DeleteDC(mdc);
  ReleaseDC(hwnd, wdc);
  return saved;
}

// ---------------------------------------------------------------------------------------------
struct Renderer {
  virtual ~Renderer() = default;
  virtual bool Init(HWND hwnd, int w, int h) = 0;
  virtual void Frame(double t) = 0;
};

struct R11 : Renderer {
  ID3D11Device* dev = nullptr;
  ID3D11DeviceContext* ctx = nullptr;
  ID3D11DeviceContext1* ctx1 = nullptr;
  IDXGISwapChain* sc = nullptr;
  ID3D11RenderTargetView* rtv = nullptr;
  int w = 0, h = 0;
  ~R11() override {
    Release(rtv);
    Release(sc);
    Release(ctx1);
    Release(ctx);
    Release(dev);
  }
  bool Init(HWND hwnd, int width, int height) override {
    w = width;
    h = height;
    DXGI_SWAP_CHAIN_DESC d{};
    d.BufferCount = 2;
    d.BufferDesc.Width = w;
    d.BufferDesc.Height = h;
    d.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    d.OutputWindow = hwnd;
    d.SampleDesc.Count = 1;
    d.Windowed = TRUE;
    d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    if (FAILED(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &d, &sc,
                                             &dev, nullptr, &ctx)))
      return false;
    ctx->QueryInterface(IID_PPV_ARGS(&ctx1));
    ID3D11Texture2D* back = nullptr;
    sc->GetBuffer(0, IID_PPV_ARGS(&back));
    dev->CreateRenderTargetView(back, nullptr, &rtv);
    back->Release();
    return rtv != nullptr;
  }
  void Frame(double t) override {
    ctx->OMSetRenderTargets(1, &rtv, nullptr);
    ctx->ClearRenderTargetView(rtv, kClear);
    if (ctx1)
      for (const Block& b : Scene(w, h, t)) ctx1->ClearView(rtv, b.c, &b.r, 1);
    sc->Present(1, 0);
  }
};

struct R12 : Renderer {
  static constexpr UINT N = 3;
  ID3D12Device* dev = nullptr;
  ID3D12CommandQueue* queue = nullptr;
  IDXGISwapChain3* sc = nullptr;
  ID3D12DescriptorHeap* heap = nullptr;
  ID3D12CommandAllocator* alloc[N] = {};
  ID3D12Resource* buf[N] = {};
  ID3D12GraphicsCommandList* list = nullptr;
  ID3D12Fence* fence = nullptr;
  HANDLE event = nullptr;
  UINT64 value = 0, frameValue[N] = {};
  UINT rtvSize = 0;
  int w = 0, h = 0;
  ~R12() override {
    if (fence && queue) {
      queue->Signal(fence, ++value);
      fence->SetEventOnCompletion(value, event);
      WaitForSingleObject(event, 2000);
    }
    Release(list);
    for (auto& a : alloc) Release(a);
    for (auto& b : buf) Release(b);
    Release(heap);
    Release(sc);
    Release(fence);
    Release(queue);
    Release(dev);
    if (event) CloseHandle(event);
  }
  bool Init(HWND hwnd, int width, int height) override {
    w = width;
    h = height;
    if (FAILED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&dev)))) return false;
    D3D12_COMMAND_QUEUE_DESC qd{};
    qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    if (FAILED(dev->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue)))) return false;
    IDXGIFactory4* f = nullptr;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&f)))) return false;
    DXGI_SWAP_CHAIN_DESC1 sd{};
    sd.Width = w;
    sd.Height = h;
    sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = N;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    IDXGISwapChain1* sc1 = nullptr;
    const HRESULT hr = f->CreateSwapChainForHwnd(queue, hwnd, &sd, nullptr, nullptr, &sc1);
    f->Release();
    if (FAILED(hr)) return false;
    sc1->QueryInterface(IID_PPV_ARGS(&sc));
    sc1->Release();
    D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, N, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
    dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&heap));
    rtvSize = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    for (UINT i = 0; i < N; ++i) {
      sc->GetBuffer(i, IID_PPV_ARGS(&buf[i]));
      D3D12_CPU_DESCRIPTOR_HANDLE hnd = heap->GetCPUDescriptorHandleForHeapStart();
      hnd.ptr += i * rtvSize;
      dev->CreateRenderTargetView(buf[i], nullptr, hnd);
      dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&alloc[i]));
    }
    dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc[0], nullptr, IID_PPV_ARGS(&list));
    list->Close();
    dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence));
    event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    return sc && list && fence;
  }
  void Frame(double t) override {
    const UINT i = sc->GetCurrentBackBufferIndex();
    if (fence->GetCompletedValue() < frameValue[i]) {
      fence->SetEventOnCompletion(frameValue[i], event);
      WaitForSingleObject(event, 1000);
    }
    alloc[i]->Reset();
    list->Reset(alloc[i], nullptr);
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = buf[i];
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    list->ResourceBarrier(1, &b);
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = heap->GetCPUDescriptorHandleForHeapStart();
    rtv.ptr += i * rtvSize;
    list->ClearRenderTargetView(rtv, kClear, 0, nullptr);
    for (const Block& blk : Scene(w, h, t)) list->ClearRenderTargetView(rtv, blk.c, 1, &blk.r);
    std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
    list->ResourceBarrier(1, &b);
    list->Close();
    ID3D12CommandList* lists[] = {list};
    queue->ExecuteCommandLists(1, lists);
    sc->Present(1, 0);
    queue->Signal(fence, ++value);
    frameValue[i] = value;
  }
};

}  // namespace

int wmain(int argc, wchar_t** argv) {
  Args a;
  for (int i = 1; i + 1 < argc; i += 2) {
    const std::wstring k = argv[i], v = argv[i + 1];
    if (k == L"--api") a.api = v;
    else if (k == L"--dll") a.dll = v;
    else if (k == L"--out") a.out = v;
    else if (k == L"--seconds") a.seconds = _wtof(v.c_str());
    else if (k == L"--size") swscanf_s(v.c_str(), L"%dx%d", &a.width, &a.height);
  }
  if (a.dll.empty() || a.out.empty()) {
    wprintf(L"usage: inheat-host --api d3d11|d3d12 --dll InHeatMod.dll --out shot.png [--size WxH] [--seconds N]\n");
    return 2;
  }
  CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

  WNDCLASSEXW wc{sizeof(wc)};
  wc.lpfnWndProc = WndProc;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.lpszClassName = L"InHeatModTestHost";
  RegisterClassExW(&wc);
  RECT r{0, 0, a.width, a.height};
  AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
  // Shown on top but never activated, so a test run doesn't take the keyboard from the app in use.
  HWND hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, wc.lpszClassName, L"InHeatMod test host", WS_OVERLAPPEDWINDOW,
                              20, 20, r.right - r.left, r.bottom - r.top, nullptr, nullptr, wc.hInstance, nullptr);
  ShowWindow(hwnd, SW_SHOWNOACTIVATE);
  UpdateWindow(hwnd);

  Renderer* renderer = a.api == L"d3d12" ? static_cast<Renderer*>(new R12()) : new R11();
  if (!renderer->Init(hwnd, a.width, a.height)) {
    wprintf(L"couldn't start %ls\n", a.api.c_str());
    return 1;
  }
  wprintf(L"rendering with %ls at %dx%d\n", a.api.c_str(), a.width, a.height);

  const double start = Seconds();
  bool loaded = false, saved = false;
  MSG msg{};
  for (;;) {
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      if (msg.message == WM_QUIT) break;
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
    if (msg.message == WM_QUIT) break;
    const double t = Seconds() - start;
    renderer->Frame(t);
    if (!loaded && t > 0.3) {
      loaded = true;
      if (!LoadLibraryW(a.dll.c_str())) {
        wprintf(L"LoadLibrary failed (%lu)\n", GetLastError());
        return 1;
      }
      wprintf(L"DLL loaded\n");
    }
    if (!saved && t > a.seconds) {
      saved = SavePng(hwnd, a.out);
      wprintf(saved ? L"saved %ls\n" : L"couldn't save %ls\n", a.out.c_str());
      break;
    }
  }
  // Leave without unloading the DLL or tearing down D3D: its hooks stay live until the process ends.
  ExitProcess(saved ? 0 : 1);
}
