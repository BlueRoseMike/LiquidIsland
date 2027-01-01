// LiquidIsland 的 Windows 示例: Win32 窗口 + Direct3D 11 + Dear ImGui.
//
// 和安卓版用的是同一份 liquid_island.cpp, 玻璃换成 D3D11 后端 (ytbl_dx11.cpp).
// 接到自己工程里要做的事都在这个文件里, 按 [1] .. [5] 的标记找:
//   [1] 字体: 一个文字字体 (合并 FontAwesome 实心图标), 可选再给一个常规字重的标签字体
//   [2] li::Init(宽, 高, 文字字体, 图标字体, ID3D11Device*)
//   [3] 每帧: li::NewFrame() 在 ImGui::NewFrame() 之前
//   [4] 一个全屏透明的 ImGui 窗口, 里面 li::BeginIsland() .. li::EndIsland()
//   [5] 窗口尺寸变了: li::SetScreen(); 退出: li::Shutdown() 在设备释放之前
//
// 启动参数:
//   --lang zh|en           界面语言. 不写 = 跟系统: 系统界面是中文就中文, 否则英文; 设置页里也能切
//   --tour                 自动演示 (开合 / 换页 / 换主题), 12 秒一轮循环
//   --dump-frames N       不显示窗口, 固定 60 帧步长跑 N 帧, 每 2 帧把画面 (RGBA 原始数据)
//                          写到标准输出; README 里的预览图就是这样录的:
//                          LiquidIslandDemo.exe --tour --dump-frames 720 | ffmpeg -f rawvideo
//                            -pix_fmt rgba -s 1280x800 -r 30 -i - preview.mp4
#include <imgui.h>
#include <imgui_impl_win32.h>
#include <imgui_impl_dx11.h>
#include <d3d11.h>
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "LiquidIsland/liquid_island.h"
#include "gui_icon.h"             // ICON_FA_xxx
#include "fontawesome-solid.h"    // font_awesome_solid_compressed_data / _size

// ---------------------------------------------------------------------------
// D3D11 设备 (照 Dear ImGui 的 example_win32_directx11)
// ---------------------------------------------------------------------------
static ID3D11Device*           g_pd3dDevice = nullptr;
static ID3D11DeviceContext*    g_pd3dDeviceContext = nullptr;
static IDXGISwapChain*         g_pSwapChain = nullptr;
static ID3D11RenderTargetView* g_mainRenderTargetView = nullptr;
static UINT g_ResizeWidth = 0, g_ResizeHeight = 0;

static void CreateRenderTarget() {
    ID3D11Texture2D* backBuffer = nullptr;
    g_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
    if (backBuffer) {
        g_pd3dDevice->CreateRenderTargetView(backBuffer, nullptr, &g_mainRenderTargetView);
        backBuffer->Release();
    }
}

static void CleanupRenderTarget() {
    if (g_mainRenderTargetView) { g_mainRenderTargetView->Release(); g_mainRenderTargetView = nullptr; }
}

static bool CreateDeviceD3D(HWND hWnd) {
    DXGI_SWAP_CHAIN_DESC sd = {};
    sd.BufferCount = 2;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hWnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    const D3D_FEATURE_LEVEL levels[2] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };
    D3D_FEATURE_LEVEL got;
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2,
                                               D3D11_SDK_VERSION, &sd, &g_pSwapChain, &g_pd3dDevice, &got, &g_pd3dDeviceContext);
    if (hr == DXGI_ERROR_UNSUPPORTED)   // 没有硬件设备 (远程桌面 / 虚拟机): 退到软件渲染
        hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 2,
                                           D3D11_SDK_VERSION, &sd, &g_pSwapChain, &g_pd3dDevice, &got, &g_pd3dDeviceContext);
    if (FAILED(hr)) return false;
    CreateRenderTarget();
    return true;
}

static void CleanupDeviceD3D() {
    CleanupRenderTarget();
    if (g_pSwapChain)        { g_pSwapChain->Release();        g_pSwapChain = nullptr; }
    if (g_pd3dDeviceContext) { g_pd3dDeviceContext->Release(); g_pd3dDeviceContext = nullptr; }
    if (g_pd3dDevice)        { g_pd3dDevice->Release();        g_pd3dDevice = nullptr; }
}

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

static LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam)) return true;
    switch (msg) {
    case WM_SIZE:
        if (wParam == SIZE_MINIMIZED) return 0;
        g_ResizeWidth = (UINT)LOWORD(lParam);
        g_ResizeHeight = (UINT)HIWORD(lParam);
        return 0;
    case WM_SYSCOMMAND:
        if ((wParam & 0xfff0) == SC_KEYMENU) return 0;   // 不要 Alt 菜单
        break;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

// ---------------------------------------------------------------------------
// 演示状态
// ---------------------------------------------------------------------------
static struct {
    bool  toggleA = true, toggleB = false, closeOutside = false;
    float sliderA = 42.0f, sliderB = 0.6f;
    int   segment = 1;
    bool  tour = false;
    bool  quit = false;
    bool  en = false;          // 界面语言: false 中文, true 英文 (--lang, 设置页的 "语言" 一行)
} Demo;

// 演示自己的文字: 两种语言各写一份, 按当前语言取
static const char* TR(const char* zh, const char* en) { return Demo.en ? en : zh; }

// 玻璃身后的画面. 玻璃折射 / 模糊的是同一帧里先画进渲染目标的内容, 所以背后得有东西才看得出效果;
// 接到游戏或工具里时, 背后就是你自己的画面.
static void DrawBackdrop(ImDrawList* dl, float w, float h, float t) {
    dl->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(w, h),
                                IM_COL32(12, 18, 44, 255), IM_COL32(28, 14, 52, 255),
                                IM_COL32(8, 30, 48, 255),  IM_COL32(10, 10, 26, 255));
    // 慢慢漂的色块
    static const ImU32 cols[6] = {
        IM_COL32( 56, 189, 248, 150), IM_COL32(167, 139, 250, 150), IM_COL32(244, 114, 182, 135),
        IM_COL32( 52, 211, 153, 135), IM_COL32(251, 191,  36, 120), IM_COL32( 96, 165, 250, 150),
    };
    for (int i = 0; i < 11; ++i) {
        const float fx = 0.5f + 0.46f * sinf(t * (0.11f + 0.017f * i) + i * 1.7f);
        const float fy = 0.5f + 0.44f * cosf(t * (0.09f + 0.013f * i) + i * 2.3f);
        const float r = h * (0.05f + 0.035f * (float)((i * 7) % 5));
        dl->AddCircleFilled(ImVec2(fx * w, fy * h), r, cols[i % 6], 48);
    }
    // 细格子和斜条纹: 有直线才看得出边缘的折射
    const float step = h / 16.0f;
    for (float x = fmodf(t * 12.0f, step); x < w; x += step)
        dl->AddLine(ImVec2(x, 0), ImVec2(x, h), IM_COL32(255, 255, 255, 14));
    for (float y = 0; y < h; y += step)
        dl->AddLine(ImVec2(0, y), ImVec2(w, y), IM_COL32(255, 255, 255, 14));
    for (int i = -6; i < 30; ++i) {
        const float x = i * step * 2.0f + fmodf(t * 20.0f, step * 2.0f);
        dl->AddLine(ImVec2(x, h), ImVec2(x + h * 0.6f, 0), IM_COL32(255, 255, 255, 10), step * 0.35f);
    }
}

// 自动演示: 按时间点调接口 (和手点是同一套动画)
static void RunTour(double t) {
    static double last = -1.0;
    struct Step { double at; int kind; int arg; };   // kind: 0 开合, 1 换页, 2 换主题, 3 开关, 4 分段
    static const Step steps[] = {
        { 0.8, 0, 1 }, { 2.6, 1, 1 }, { 3.2, 3, 0 }, { 4.8, 4, 3 }, { 5.6, 1, 2 },
        { 6.4, 2, (int)li::Preset::Purple }, { 7.4, 2, (int)li::Preset::Clear },
        { 8.4, 2, (int)li::Preset::Orange }, { 9.4, 2, (int)li::Preset::Glacier },
        { 10.2, 1, 0 }, { 10.8, 0, 0 },
    };
    const double period = 12.0;
    const double now = fmod(t, period);
    if (now < last) last = -1.0;   // 新一轮
    for (const Step& s : steps) {
        if (s.at > last && s.at <= now) {
            if (s.kind == 0) li::SetOpen(s.arg != 0);
            if (s.kind == 1) li::SetTab(s.arg);
            if (s.kind == 2) li::ApplyPreset((li::Preset)s.arg);
            if (s.kind == 3) { Demo.toggleA = !Demo.toggleA; Demo.toggleB = !Demo.toggleB; }
            if (s.kind == 4) Demo.segment = s.arg;
        }
    }
    if (now >= 3.6 && now <= 4.6) Demo.sliderA = 20.0f + 70.0f * (float)(now - 3.6);   // 滑块拖一段
    last = now;
}

// [4] 一帧的界面
static void DrawUI(float sw, float sh) {
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImVec2(sw, sh));
    ImGui::SetNextWindowBgAlpha(0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::Begin("##ui", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove |
                 ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoBackground);

    const li::TabDesc tabs[3] = {
        { ICON_FA_HOUSE,   TR("主页", "Home") },
        { ICON_FA_SLIDERS, TR("组件", "Widgets") },
        { ICON_FA_GEAR,    TR("设置", "Settings") },
    };
    li::SetStatusDot(Demo.toggleA ? li::GetTheme().green : li::GetTheme().accent);

    if (li::BeginIsland("main", tabs, 3)) {
        const li::Theme& T = li::GetTheme();
        li::Layout L = li::ContentLayout();
        const int tab = li::GetIsland().tab;
        li::PageTitle(L, tabs[tab].title);

        if (tab == 0) {
            char fps[32], res[32];
            snprintf(fps, sizeof(fps), "%.0f fps", ImGui::GetIO().Framerate);
            snprintf(res, sizeof(res), "%.0f x %.0f", sw, sh);
            struct CardDesc { const char* id; const char* ico; const char* lbl; const char* val; ImU32 col; };
            const CardDesc cards[4] = {
                { "fps",     ICON_FA_GAUGE,     TR("帧率", "Frame rate"), fps,                             T.accent },
                { "window",  ICON_FA_DISPLAY,   TR("窗口", "Window"),     res,                             T.textSecondary },
                { "backend", ICON_FA_MICROCHIP, TR("后端", "Backend"),    "Direct3D 11",                   T.green },
                { "theme",   ICON_FA_PALETTE,   TR("主题", "Theme"),      li::PresetName(li::GetPreset()), T.accentSoft },
            };
            ImRect cells[4];
            L.Grid(2, 150.0f, 12.0f, cells, 4);
            for (int i = 0; i < 4; ++i)
                li::Card(cards[i].id, cells[i], cards[i].ico, cards[i].lbl, cards[i].val, cards[i].col);

            L.Space(6.0f);
            char info[128];
            snprintf(info, sizeof(info), TR("玻璃任务 %d / %d  ·  点上面的岛收起 / 展开",
                                            "Glass jobs %d / %d  ·  click the island above to close / open"),
                     ytbl::GetGlassJobCount(), ytbl::GetGlassJobCapacity());
            const ImRect row = L.Row(32.0f);
            li::Text(ImGui::GetWindowDrawList(), li::Pt(26.0f), ImVec2(row.Min.x + li::Pt(6.0f), row.Min.y),
                     li::WithAlpha(T.textMuted, li::GetIsland().contentAlpha), info);
        }
        else if (tab == 1) {
            li::ToggleRow("a", L.Row(92.0f), ICON_FA_BOLT,        TR("开关", "Toggle"),               &Demo.toggleA);
            li::ToggleRow("b", L.Row(92.0f), ICON_FA_VOLUME_HIGH, TR("另一个开关", "Another toggle"), &Demo.toggleB);
            li::SliderRow("s1", L.Row(92.0f), ICON_FA_ARROWS_UP_DOWN,     TR("滑块", "Slider"),    &Demo.sliderA, 0.0f, 100.0f, "%.0f");
            li::SliderRow("s2", L.Row(92.0f), ICON_FA_CIRCLE_HALF_STROKE, TR("透明度", "Opacity"), &Demo.sliderB, 0.0f, 1.0f, "%.2f");
            const char* opts[4] = { TR("一", "One"), TR("二", "Two"), TR("三", "Three"), TR("四", "Four") };
            li::SegmentedRow("seg", L.Row(132.0f), ICON_FA_EYE, TR("分段选择 (点或者拖)", "Segmented control (tap or drag)"), opts, 4, &Demo.segment);
            L.Space(6.0f);
            ImRect c[2];
            L.Grid(2, 80.0f, 12.0f, c, 2);
            if (li::Button("reset", c[0], TR("恢复默认", "Reset"), T.accent)) {
                Demo.toggleA = true; Demo.toggleB = false; Demo.sliderA = 42.0f; Demo.sliderB = 0.6f; Demo.segment = 1;
            }
            li::Button("noop", c[1], TR("按钮", "Button"), T.green);
        }
        else {
            // 主题预设: 点一下换下一个. 也可以 li::ApplyAccent(任意颜色) 自动推导整套
            if (li::ValueRow("theme", L.Row(92.0f), ICON_FA_PALETTE, TR("主题", "Theme"), li::PresetName(li::GetPreset())))
                li::ApplyPreset((li::Preset)(((int)li::GetPreset() + 1) % (int)li::Preset::Count_));
            // 语言: 点一下换. li::SetLanguage 管套件自带的文字 (岛上的 "菜单" / "关闭"、标题、主题名), 演示自己的文字走 TR()
            if (li::ValueRow("lang", L.Row(92.0f), ICON_FA_GLOBE, TR("语言", "Language"), Demo.en ? "English" : "中文")) {
                Demo.en = !Demo.en;
                li::SetLanguage(Demo.en ? li::Lang::English : li::Lang::Chinese);
            }
            const char* qualityNames[3] = { TR("高", "High"), TR("中", "Medium"), TR("低", "Low") };
            int q = (int)li::GetConfig().quality;
            if (li::SegmentedRow("quality", L.Row(132.0f), ICON_FA_IMAGE,
                                 TR("玻璃质量 (高 = 全部折射, 低 = 平面)", "Glass quality (High = full refraction, Low = flat)"), qualityNames, 3, &q))
                li::GetConfig().quality = (li::Quality)q;
            if (li::ToggleRow("below", L.Row(92.0f), ICON_FA_ARROWS_UP_DOWN, TR("面板贴在岛下面", "Panel under the island"), &li::GetConfig().panelBelowIsland))
                li::SetScreen(sw, sh);   // 版式参数改了: 重新算一遍
            if (li::ToggleRow("outside", L.Row(92.0f), ICON_FA_EYE, TR("点面板外面收起", "Tap outside to close"), &Demo.closeOutside))
                li::GetConfig().closeOnTapOutside = Demo.closeOutside;
            L.Space(12.0f);
            ImRect c[2];
            L.Grid(2, 80.0f, 12.0f, c, 2);
            if (li::Button("tour", c[0], Demo.tour ? TR("停止自动演示", "Stop the tour") : TR("自动演示", "Tour"), T.accent)) Demo.tour = !Demo.tour;
            if (li::Button("exit", c[1], TR("退出", "Exit"), T.red)) Demo.quit = true;
        }
    }
    li::EndIsland();

    ImGui::End();
    ImGui::PopStyleVar(2);
}

// --dump-frames: 把后台缓冲读回来写到标准输出 (RGBA, 从上到下)
static void DumpFrame(int w, int h) {
    static ID3D11Texture2D* staging = nullptr;
    ID3D11Texture2D* back = nullptr;
    g_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&back));
    if (!back) return;
    if (!staging) {
        D3D11_TEXTURE2D_DESC d;
        back->GetDesc(&d);
        d.Usage = D3D11_USAGE_STAGING;
        d.BindFlags = 0;
        d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        d.MiscFlags = 0;
        g_pd3dDevice->CreateTexture2D(&d, nullptr, &staging);
    }
    if (staging) {
        g_pd3dDeviceContext->CopyResource(staging, back);
        D3D11_MAPPED_SUBRESOURCE m;
        if (SUCCEEDED(g_pd3dDeviceContext->Map(staging, 0, D3D11_MAP_READ, 0, &m))) {
            for (int y = 0; y < h; ++y)
                fwrite((const unsigned char*)m.pData + (size_t)y * m.RowPitch, 1, (size_t)w * 4, stdout);
            g_pd3dDeviceContext->Unmap(staging, 0);
        }
    }
    back->Release();
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int) {
    int dumpFrames = 0;
    Demo.en = PRIMARYLANGID(GetUserDefaultUILanguage()) != LANG_CHINESE;   // 默认跟系统的界面语言, --lang 可以改
    for (int i = 1; i < __argc; ++i) {   // wWinMain 下只有宽字符的 __wargv, __argv 是空的
        if (!wcscmp(__wargv[i], L"--tour")) Demo.tour = true;
        else if (!wcscmp(__wargv[i], L"--dump-frames") && i + 1 < __argc) dumpFrames = _wtoi(__wargv[++i]);
        else if (!wcscmp(__wargv[i], L"--lang") && i + 1 < __argc) Demo.en = _wcsicmp(__wargv[++i], L"zh") != 0;
    }
    const bool dumping = dumpFrames > 0;
    if (dumping) _setmode(_fileno(stdout), _O_BINARY);
    else ImGui_ImplWin32_EnableDpiAwareness();   // 录预览时不开: 窗口固定按 1280x800 像素

    WNDCLASSEXW wc = { sizeof(wc), CS_CLASSDC, WndProc, 0L, 0L, hInst, nullptr, LoadCursor(nullptr, IDC_ARROW),
                       nullptr, nullptr, L"LiquidIslandDemo", nullptr };
    RegisterClassExW(&wc);
    RECT rc = { 0, 0, 1280, 800 };
    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"LiquidIsland  ·  Direct3D 11", WS_OVERLAPPEDWINDOW,
                                CW_USEDEFAULT, CW_USEDEFAULT, rc.right - rc.left, rc.bottom - rc.top,
                                nullptr, nullptr, hInst, nullptr);
    if (!CreateDeviceD3D(hwnd)) {
        CleanupDeviceD3D();
        UnregisterClassW(wc.lpszClassName, hInst);
        MessageBoxW(nullptr, Demo.en ? L"Failed to create the Direct3D 11 device" : L"Direct3D 11 设备创建失败",
                    L"LiquidIsland", MB_ICONERROR);
        return 1;
    }
    if (!dumping) { ShowWindow(hwnd, SW_SHOWDEFAULT); UpdateWindow(hwnd); }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    ImGui::StyleColorsDark();
    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(g_pd3dDevice, g_pd3dDeviceContext);

    // [1] 字体. 标签用常规字重, 标题 / 数值 / 按钮用粗体; 图标合并进粗体 (只取私用区, 不碰汉字).
    //     ImGui 1.92 起字形按需烘焙, 不用给字形范围; 更早的版本要自己传 GetGlyphRangesChineseFull() 之类
    //     中文界面用微软雅黑. 英文界面把 Segoe UI 排在前面 (拉丁字母和数字用它), 雅黑合并在后面兜底汉字:
    //     几个字体合并成一个时, 同一个字谁先加谁说了算
    ImFontConfig merge;
    merge.MergeMode = true;
    ImFont* labelFont = Demo.en ? io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 16.0f) : nullptr;
    const ImFontConfig* labelCjk = labelFont ? &merge : nullptr;   // 前面已经有 Segoe UI: 雅黑合并进去; 没有: 雅黑自己当字体
    ImFont* yahei = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\msyh.ttc", 16.0f, labelCjk);
    if (!yahei) yahei = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\simhei.ttf", 16.0f, labelCjk);
    if (!labelFont) labelFont = yahei;
    if (!labelFont) labelFont = io.Fonts->AddFontDefault();

    ImFont* textFont = Demo.en ? io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\seguisb.ttf", 32.0f) : nullptr;   // Segoe UI Semibold
    if (Demo.en && !textFont) textFont = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeuib.ttf", 32.0f);   // 没有就用 Bold
    const ImFontConfig* textCjk = textFont ? &merge : nullptr;
    ImFont* yaheiBold = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\msyhbd.ttc", 32.0f, textCjk);
    if (!yaheiBold) yaheiBold = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\msyh.ttc", 32.0f, textCjk);
    if (!yaheiBold) yaheiBold = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\simhei.ttf", 32.0f, textCjk);
    if (!textFont) textFont = yaheiBold;
    if (!textFont) textFont = labelFont;
    {
        static const ImWchar faRange[] = { 0xE000, 0xF8FF, 0 };
        ImFontConfig ic;
        ic.MergeMode = true;
        ic.PixelSnapH = true;
        io.Fonts->AddFontFromMemoryCompressedTTF(font_awesome_solid_compressed_data, (int)font_awesome_solid_compressed_size,
                                                 32.0f, &ic, faRange);
    }

    // [2] 套件初始化. 设计单位是手机稿 (1pt = 短边 / 1264 像素); 800 高的窗口里岛约 165x63, 面板约 886x633.
    //     想让它在大屏上小一点 (比如盖在游戏上), 把 designShortSide 调大
    RECT cr;
    GetClientRect(hwnd, &cr);
    float sw = (float)(cr.right - cr.left), sh = (float)(cr.bottom - cr.top);
    li::Config& cfg = li::GetConfig();
    cfg.notchCenterYRatio = 0.06f;   // 岛离窗口顶边的距离 (手机上这个数对的是挖孔)
    li::Init(sw, sh, textFont, textFont, g_pd3dDevice);
    li::SetLabelFont(labelFont);
    // 套件自带的文字 (岛上的 "菜单" / "关闭"、标题 "液态灵动岛"、主题名) 跟着这个语言走;
    // 想换成自己的: li::SetTitle("...") / li::SetCollapsedLabel("收起时", "展开时")
    li::SetLanguage(Demo.en ? li::Lang::English : li::Lang::Chinese);
    if (!Demo.tour) li::SetOpen(true);

    double tourTime = 0.0;
    int frame = 0;
    bool done = false;
    while (!done) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0U, 0U, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (msg.message == WM_QUIT) done = true;
        }
        if (done || Demo.quit) break;

        // [5] 窗口尺寸变了
        if (g_ResizeWidth != 0 && g_ResizeHeight != 0) {
            CleanupRenderTarget();
            g_pSwapChain->ResizeBuffers(0, g_ResizeWidth, g_ResizeHeight, DXGI_FORMAT_UNKNOWN, 0);
            sw = (float)g_ResizeWidth;
            sh = (float)g_ResizeHeight;
            g_ResizeWidth = g_ResizeHeight = 0;
            CreateRenderTarget();
            li::SetScreen(sw, sh);
        }

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        if (dumping) io.DeltaTime = 1.0f / 60.0f;   // 录预览: 固定步长, 和机器快慢无关
        tourTime += io.DeltaTime;
        if (Demo.tour) RunTour(tourTime);

        li::NewFrame();        // [3] 在 ImGui::NewFrame() 之前
        ImGui::NewFrame();
        DrawBackdrop(ImGui::GetBackgroundDrawList(), sw, sh, (float)tourTime);
        DrawUI(sw, sh);
        ImGui::Render();

        const float clear[4] = { 0.02f, 0.02f, 0.04f, 1.0f };
        g_pd3dDeviceContext->OMSetRenderTargets(1, &g_mainRenderTargetView, nullptr);
        g_pd3dDeviceContext->ClearRenderTargetView(g_mainRenderTargetView, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

        ++frame;
        if (dumping) {
            if ((frame & 1) == 0) DumpFrame((int)sw, (int)sh);
            if (frame >= dumpFrames) break;
            g_pSwapChain->Present(0, 0);
        } else {
            g_pSwapChain->Present(1, 0);   // 垂直同步
        }
    }
    if (dumping) fflush(stdout);

    li::Shutdown();            // [5] 设备释放之前
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    CleanupDeviceD3D();
    DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName, hInst);
    return 0;
}
