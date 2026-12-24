/**
 * 液态灵动岛 UI 套件 - 演示层
 * 把这里当模板: 4 个 Tab 的内容随便替换成你自己的功能开关.
 */
#include "draw.h"

#include <string.h>
#include <time.h>
#ifdef __ANDROID__
#include <dlfcn.h>
#endif

#include "My_font/zh_Font.h"
#include "My_font/fontawesome-brands.h"
#include "My_font/fontawesome-regular.h"
#include "My_font/fontawesome-solid.h"
#include "My_font/gui_icon.h"

#include "My_icon/pic_ZhenAiKun_png.h"
#include "My_icon/scp_logo_png.h"     // 面板背景水印 (SCP 基金会 logo, 白笔画 + alpha)

#include "LiquidIsland/liquid_island.h"
#include "ytbl/ytbl_api.h"   // "液态玻璃" Tab: 一行式演示 DrawAll()

// ═══════════════════════════════════════════════════
//  全局变量 (框架原有)
// ═══════════════════════════════════════════════════
bool permeate_record     = false;
bool permeate_record_ini = false;
struct Last_ImRect LastCoordinate = {0, 0, 0, 0};

std::unique_ptr<AndroidImgui> graphics;
ANativeWindow* window = NULL;
android::ANativeWindowCreator::DisplayInfo displayInfo;
ImGuiWindow* g_window      = NULL;
int abs_ScreenX            = 0, abs_ScreenY = 0;
int native_window_screen_x = 0, native_window_screen_y = 0;

LaunchOptions g_launch;

void parse_launch_args(int argc, char* argv[]) {
    static const char* presetNames[] = { "purple", "blue", "green", "red", "orange", "mono", "clear", "glacier" };
    for (int i = 1; i < argc; ++i) {
        const char* a = argv[i];
        const char* v = (i + 1 < argc) ? argv[i + 1] : nullptr;
        if (strcmp(a, "--open") == 0) { g_launch.open = true; }
        else if (strcmp(a, "--logo") == 0) { g_launch.logo = true; }
        else if (strcmp(a, "--font") == 0 && v) {
            if (strcasecmp(v, "system") == 0) g_launch.fontMode = 1;
            else if (strcasecmp(v, "both") == 0) g_launch.fontMode = 2;
            else g_launch.fontMode = 0;
            ++i;
        }
        else if (strcmp(a, "--glyphs") == 0 && v) {
            if (strcasecmp(v, "full") == 0) g_launch.glyphs = 0;
            else if (strcasecmp(v, "common") == 0) g_launch.glyphs = 2;
            else g_launch.glyphs = 1;
            ++i;
        }
        else if (strcmp(a, "--preset") == 0 && v) {
            for (int k = 0; k < (int)(sizeof(presetNames) / sizeof(presetNames[0])); ++k)
                if (strcasecmp(v, presetNames[k]) == 0) g_launch.preset = k;
            ++i;
        }
        else if (strcmp(a, "--accent") == 0 && v) {
            g_launch.accent = (unsigned int)strtoul(v, nullptr, 16) & 0xFFFFFF;
            g_launch.accentSet = true;
            ++i;
        }
        else if (strcmp(a, "--quality") == 0 && v) { g_launch.quality = atoi(v); ++i; }
        else if (strcmp(a, "--tab") == 0 && v)     { g_launch.tab = atoi(v); ++i; }
        else if (strcmp(a, "--fps") == 0 && v) {
            const int f = atoi(v);
            g_launch.fps = (f == 30 || f == 60 || f == 90 || f == 120) ? f : 0;
            ++i;
        }
    }
}

// 启动参数只在第一次初始化时应用. init_My_drawdata 在 Surface 重建后会再走一遍,
// 那时不能把用户运行中改过的主题 / 质量 / 当前 Tab 又打回启动参数.
static void apply_launch_options() {
    static bool applied = false;
    if (applied) return;
    applied = true;
    if (g_launch.preset >= 0 && g_launch.preset < (int)li::Preset::Count_)
        li::ApplyPreset((li::Preset)g_launch.preset);
    if (g_launch.accentSet)
        li::ApplyAccent(IM_COL32((g_launch.accent >> 16) & 0xFF, (g_launch.accent >> 8) & 0xFF, g_launch.accent & 0xFF, 255));
    if (g_launch.quality >= 0 && g_launch.quality <= 2)
        li::GetConfig().quality = (li::Quality)g_launch.quality;
    if (g_launch.tab >= 0) li::SetTab(g_launch.tab);
    if (g_launch.open) li::SetOpen(true);
}

TextureInfo Aekun_image{};
ImFont* zh_font     = NULL;
ImFont* icon_font_0 = NULL;
ImFont* icon_font_1 = NULL;
ImFont* icon_font_2 = NULL;

// ═══════════════════════════════════════════════════
//  字体加载
// ═══════════════════════════════════════════════════
bool M_Android_LoadFont(float SizePixels) {
    ImGuiIO& io = ImGui::GetIO();
    if (g_launch.fontMode == 1 && ImGui::SystemFont != NULL) {
        // 只用系统字体: 它刚刚已经加进图集, 是最后一个字体, 下面的图标直接合并进它
        ::zh_font = ImGui::SystemFont;
    } else {
        ImFontConfig config;
        config.FontDataOwnedByAtlas = false;
        config.SizePixels           = SizePixels;
        config.OversampleH          = 1;
        ::zh_font = io.Fonts->AddFontFromMemoryTTF(
            (void*)OPPOSans_H, OPPOSans_H_size, 0.0f,
            &config, ImGui::My_GetGlyphRanges(g_launch.glyphs));
    }

    // FontAwesome 合并进 zh_font (MergeMode), 所以 icon_font_* 和 zh_font 是同一个 ImFont
    static const ImWchar icon_range[] = {ICON_MIN_FA, ICON_MAX_FA, 0};
    ImFontConfig ic;
    ic.MergeMode = true; ic.PixelSnapH = true;
    ic.OversampleH = 3;  ic.OversampleV = 3;
    ic.SizePixels  = SizePixels;
    // 合并顺序 = 同一个码位谁先命中用谁. solid 放最前: 所有图标统一成实心.
    // (旧顺序 brands -> regular -> solid 下, regular 里有的图标是线框、没有的是实心, 一页里两种风格混着)
    ::icon_font_2 = io.Fonts->AddFontFromMemoryCompressedTTF(
        &font_awesome_solid_compressed_data,
        sizeof(font_awesome_solid_compressed_data), 0.0f, &ic, icon_range);
    ::icon_font_0 = io.Fonts->AddFontFromMemoryCompressedTTF(
        &font_awesome_brands_compressed_data,
        sizeof(font_awesome_brands_compressed_data), 0.0f, &ic, icon_range);
    ::icon_font_1 = io.Fonts->AddFontFromMemoryCompressedTTF(
        &font_awesome_regular_compressed_data,
        sizeof(font_awesome_regular_compressed_data), 0.0f, &ic, icon_range);

    io.Fonts->AddFontDefault();
    return zh_font != nullptr;
}

static void frame_rate_on_surface_ready();   // 定义在下面 "帧率上限" 一节

void init_My_drawdata() {
    ImGui::StyleColorsDark();
    // 字体图集是这个程序最大的一块内存 (每个字体 x 每个字都要烘一张位图):
    // 默认只烘通用规范汉字 (--glyphs), 只用内嵌的一种字体 (--font 可以换成系统字体或两种都用)
    if (g_launch.fontMode == 0) ImGui::SystemFont = NULL;
    else ImGui::My_Android_LoadSystemFont(40.0f, ImGui::My_GetGlyphRanges(g_launch.glyphs));
    M_Android_LoadFont(40.0f);
    ImGui::GetStyle().ScaleAllSizes(3.25f);
    ::Aekun_image = graphics->LoadTextureFromMemory(
        (void*)picture_ZhenAiKun_PNG_H, sizeof(picture_ZhenAiKun_PNG_H));

    // 液态灵动岛: GL + ImGui + 字体都就绪之后初始化 (Surface 重建后会再走一次)
    screen_config();
    li::GetConfig().enableGlass = (strcmp(graphics->RenderName, "OpenGL") == 0);   // Vulkan 时退化平面
    li::Init((float)displayInfo.width, (float)displayInfo.height, zh_font, icon_font_2);
    // --font both 时: 行和卡片的标签用系统字体的常规字重, 标题 / 数值 / 按钮仍用 OPPO Sans 粗体.
    // 其余情况全部文字是同一种字体, 不单设标签字体
    li::SetLabelFont(g_launch.fontMode == 2 ? ImGui::SystemFont : NULL);
    li::SetTitle("液态灵动岛");
    li::SetCollapsedLabel("菜单");
    // 面板背景水印, 仅 --logo 时启用 (Surface 重建后纹理会重新上传, 所以每次 init 都重设)
    if (g_launch.logo) {
        static TextureInfo logoTex{};
        logoTex = graphics->LoadTextureFromMemory((void*)scp_logo_PNG_H, sizeof(scp_logo_PNG_H));
        if (logoTex.DS) li::SetBackgroundImage((ImTextureID)logoTex.DS, logoTex.w, logoTex.h);
    } else {
        li::SetBackgroundImage(0, 0, 0);
    }
    apply_launch_options();
    frame_rate_on_surface_ready();
}

void screen_config() { ::displayInfo = android::ANativeWindowCreator::GetDisplayInfo(); }

void drawBegin() {
    if (::permeate_record_ini) {
        // 旧版这里直接解引用 g_window (全屏布局下它一直是 NULL) 且从不清 permeate_record_ini,
        // 会导致空指针 + 每帧重建 Surface. 这里都修掉.
        if (::g_window != NULL) {
            LastCoordinate.Pos_x  = ::g_window->Pos.x;
            LastCoordinate.Pos_y  = ::g_window->Pos.y;
            LastCoordinate.Size_x = ::g_window->Size.x;
            LastCoordinate.Size_y = ::g_window->Size.y;
        }
        li::Shutdown();                 // GL 上下文还在时释放玻璃资源
        graphics->Shutdown();
        android::ANativeWindowCreator::Destroy(::window);
        ::window = android::ANativeWindowCreator::Create(
            "AImGui", native_window_screen_x, native_window_screen_y, permeate_record);
        graphics->Init_Render(::window, native_window_screen_x, native_window_screen_y);
        ::init_My_drawdata();
        ::permeate_record_ini = false;
    }
    // 字体图集上传到 GPU 之后 (第一帧渲染完), 内存里的像素副本 (Alpha8 + RGBA32) 和字体文件副本就没用了, 释放掉.
    // 必须在两帧之间做 (NewFrame 到 Render 之间图集是锁着的), 所以放在这里.
    // Surface 重建后上下文和字体都会重来, 这里按 "还有没有副本" 判断, 会再释放一遍.
    if (ImGui::GetCurrentContext() != nullptr) {
        ImFontAtlas* atlas = ImGui::GetIO().Fonts;
        if (atlas->TexID != 0 && (atlas->TexPixelsAlpha8 != nullptr || atlas->TexPixelsRGBA32 != nullptr)) {
            atlas->ClearInputData();
            atlas->ClearTexData();
        }
    }
    static uint32_t orientation = -1;
    screen_config();
    if (orientation != displayInfo.orientation) {
        orientation = displayInfo.orientation;
        Touch::setOrientation((int)displayInfo.orientation);
        li::SetScreen((float)displayInfo.width, (float)displayInfo.height);
    }
}

// ═══════════════════════════════════════════════════
//  演示用的功能开关 (替换成你自己的)
// ═══════════════════════════════════════════════════
static struct {
    bool  espBox = true, espBone = false, espHealth = true, espDistance = true;
    float espLineWidth = 2.0f;
    bool  aimEnable = false, aimVisibleOnly = true;
    float aimFov = 120.0f, aimSmooth = 35.0f;
    bool  safeMode = true;
    int   quality = 0;
    float fpsSmooth = 0.0f;
    int   fpsCap = 0;          // 帧率上限: 0 = 跟随屏幕, 或 30 / 60 / 90 / 120
} Demo;

// ═══════════════════════════════════════════════════
//  帧率上限
// ═══════════════════════════════════════════════════
// 悬浮窗每帧 eglSwapBuffers 都跟屏幕的垂直同步走, 所以不设上限时帧率 = 屏幕当前的刷新率
// (屏幕跑 60Hz 就是 60, 跑 120Hz 就是 120), 高不过屏幕.
//   - 上限低于屏幕刷新率 (比如 60Hz 屏上选 30): 靠每帧之间睡眠来限
//   - 上限高于屏幕当前刷新率 (比如屏幕在 60Hz, 选 120): 只能向系统 "申请" 更高的刷新率
//     (ANativeWindow_setFrameRate, Android 11+). 系统 / 厂商的游戏模式把屏幕锁死在某一档时, 申请不会生效.
static int64_t mono_ns() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

static void apply_frame_rate_vote() {
#ifdef __ANDROID__
    // 工程的最低 API 是 22, 这个函数 API 30 才有, 所以运行时查符号
    typedef int32_t (*SetFrameRateFn)(ANativeWindow*, float, int8_t);
    static SetFrameRateFn fn = (SetFrameRateFn)dlsym(RTLD_DEFAULT, "ANativeWindow_setFrameRate");
    if (fn == nullptr || ::window == NULL) return;
    // 只在选 90 / 120 时申请; 30 / 60 和 "跟随屏幕" 传 0 (不表态), 免得把整个屏幕拉到低刷新率连累游戏.
    // (申请是否送达可以在 dumpsys SurfaceFlinger 的图层表里看 bbq-wrapper 那一行的 Frame Rate 列)
    fn(::window, Demo.fpsCap >= 90 ? (float)Demo.fpsCap : 0.0f, 0 /* COMPATIBILITY_DEFAULT */);
#endif
}

// Surface (重) 建好之后调用: 启动参数只在第一次生效; 向系统的申请是挂在 Surface 上的, 每次都要重新申请
static void frame_rate_on_surface_ready() {
    static bool fromLaunch = false;
    if (!fromLaunch) { fromLaunch = true; Demo.fpsCap = g_launch.fps; }
    apply_frame_rate_vote();
}

void frame_pace() {
    static int64_t last = 0;
    int64_t now = mono_ns();
    if (Demo.fpsCap > 0 && last != 0) {
        // 比理论间隔早 1.5ms 醒: 留给下一帧的绘制 + swap 去赶上它该赶的那次垂直同步
        const int64_t target = last + 1000000000LL / Demo.fpsCap - 1500000LL;
        if (target > now) {
            struct timespec ts;
            ts.tv_sec = (time_t)(target / 1000000000LL);
            ts.tv_nsec = (long)(target % 1000000000LL);
            clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, nullptr);
            now = mono_ns();
        }
    }
    last = now;
}

// ═══════════════════════════════════════════════════
//  Layout_tick_UI
// ═══════════════════════════════════════════════════
void Layout_tick_UI(bool* main_thread_flag) {
    const float sw = (float)displayInfo.width;
    const float sh = (float)displayInfo.height;
    static float lastW = 0, lastH = 0;
    if (sw != lastW || sh != lastH) { lastW = sw; lastH = sh; li::SetScreen(sw, sh); }

    // FPS 平滑显示
    {
        const float fps = ImGui::GetIO().Framerate;
        Demo.fpsSmooth += (fps - Demo.fpsSmooth) * 0.05f;
    }
    // 启动参数里的质量档位同步到演示状态 (只做一次)
    static bool launchSynced = false;
    if (!launchSynced) {
        launchSynced = true;
        if (g_launch.quality >= 0 && g_launch.quality <= 2) Demo.quality = g_launch.quality;
    }

    // ── 全屏无边框透明窗口 ─────────────────────
    ImGui::SetNextWindowPos (ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImVec2(sw, sh));
    ImGui::SetNextWindowBgAlpha(0.0f);
    ImGui::PushStyleVar  (ImGuiStyleVar_WindowPadding,    ImVec2(0, 0));
    ImGui::PushStyleVar  (ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg,     ImVec4(0,0,0,0));
    ImGui::PushStyleColor(ImGuiCol_Border,       ImVec4(0,0,0,0));
    ImGui::PushStyleColor(ImGuiCol_BorderShadow, ImVec4(0,0,0,0));

    ImGui::Begin("##ui", nullptr,
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus |
        ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoDecoration);

    // ═══════════════════════════════════════════
    //  液态灵动岛
    // ═══════════════════════════════════════════
    static const li::TabDesc tabs[5] = {
        { ICON_FA_HOUSE,      "主页" },
        { ICON_FA_EYE,        "绘制" },
        { ICON_FA_CROSSHAIRS, "自瞄" },
        { ICON_FA_GEAR,       "设置" },
        { ICON_FA_DROPLET,    "液态玻璃组件" },
    };
    li::SetStatusDot(Demo.aimEnable ? li::GetTheme().green : li::GetTheme().accent);
    // 岛上计数演示: 左 己方剩余 (绿) / 右 敌方剩余 (红). 接入时换成真实数据即可
    li::SetIslandCounters(4, 20);

    if (li::BeginIsland("main", tabs, 5)) {
        const li::Theme& T = li::GetTheme();
        li::Layout L = li::ContentLayout();
        const int tab = li::GetIsland().tab;
        li::PageTitle(L, tabs[tab].title);

        // ── Tab 0: 主页 ──────────────────────
        if (tab == 0) {
            char fpsBuf[32];
            snprintf(fpsBuf, sizeof(fpsBuf), "%.0f fps", Demo.fpsSmooth);
            struct CardDesc { const char* ico; const char* lbl; const char* val; ImU32 col; };
            const CardDesc cards[4] = {
                { ICON_FA_GAMEPAD,      "游戏进程", "运行中",                         T.green  },
                { ICON_FA_HAND_POINTER, "穿透模式", permeate_record ? "开启" : "关闭", permeate_record ? T.green : T.orange },
                { ICON_FA_GAUGE,        "帧率",     fpsBuf,                           T.accent },
                { ICON_FA_MEMORY,       "内存",     "正常",                           T.textSecondary },
            };
            ImRect cells[4];
            L.Grid(2, 150.0f, 14.0f, cells, 4);
            for (int i = 0; i < 4; ++i)
                li::Card(cards[i].lbl, cells[i], cards[i].ico, cards[i].lbl, cards[i].val, cards[i].col);

            L.Space(6.0f);
            char jobBuf[64];
            snprintf(jobBuf, sizeof(jobBuf), "玻璃任务 %d / %d%s",
                     ytbl::GetGlassJobCount(), ytbl::GetGlassJobCapacity(),
                     ytbl::GetDroppedGlassJobs() > 0 ? "  (已丢弃, 请降质量)" : "");
            const ImRect info = L.Row(30.0f);
            li::Text(ImGui::GetWindowDrawList(), li::Pt(24.0f), ImVec2(info.Min.x + li::Pt(6.0f), info.Min.y),
                     li::WithAlpha(T.textMuted, li::GetIsland().contentAlpha), jobBuf);
        }

        // ── Tab 1: 绘制 ──────────────────────
        else if (tab == 1) {
            li::ToggleRow("box",   L.Row(92.0f), ICON_FA_VECTOR_SQUARE, "方框",    &Demo.espBox);
            li::ToggleRow("bone",  L.Row(92.0f), ICON_FA_BONE,         "骨骼",     &Demo.espBone);
            li::ToggleRow("hp",    L.Row(92.0f), ICON_FA_HEART_PULSE,  "血条",     &Demo.espHealth);
            li::ToggleRow("dist",  L.Row(92.0f), ICON_FA_RULER_HORIZONTAL, "距离", &Demo.espDistance);
            li::SliderRow("lw",    L.Row(92.0f), ICON_FA_PEN,          "线宽",     &Demo.espLineWidth, 1.0f, 6.0f, "%.1f");
        }

        // ── Tab 2: 自瞄 ──────────────────────
        else if (tab == 2) {
            li::ToggleRow("aim",   L.Row(92.0f), ICON_FA_CROSSHAIRS,   "启用自瞄", &Demo.aimEnable);
            li::ToggleRow("vis",   L.Row(92.0f), ICON_FA_EYE,          "仅可见",   &Demo.aimVisibleOnly);
            li::SliderRow("fov",   L.Row(92.0f), ICON_FA_CIRCLE_DOT,   "FOV",      &Demo.aimFov, 10.0f, 360.0f, "%.0f");
            li::SliderRow("smooth",L.Row(92.0f), ICON_FA_BEZIER_CURVE, "平滑",     &Demo.aimSmooth, 0.0f, 100.0f, "%.0f");
        }

        // ── Tab 3: 设置 ──────────────────────
        else if (tab == 3) {
            // 防止录屏: 翻转后需要重建 Surface (框架原有逻辑)
            if (li::ToggleRow("perm", L.Row(92.0f), ICON_FA_VIDEO_SLASH, "防止录屏", &permeate_record))
                permeate_record_ini = true;
            li::ToggleRow("safe", L.Row(92.0f), ICON_FA_SHIELD_HALVED, "安全模式", &Demo.safeMode);

            // 主题预设 (紫/蓝/绿/红/橙/黑白), 也可以 li::ApplyAccent(任意颜色) 自动推导整套
            static int presetIdx = (g_launch.preset >= 0 && g_launch.preset < (int)li::Preset::Count_) ? g_launch.preset : 0;
            if (li::Button("theme", L.Row(80.0f), li::PresetName((li::Preset)presetIdx))) {
                presetIdx = (presetIdx + 1) % (int)li::Preset::Count_;
                li::ApplyPreset((li::Preset)presetIdx);
            }
            L.Space(6.0f);
            // 质量档位
            static const char* qualityNames[3] = { "玻璃质量: 高 (全部捕获)", "玻璃质量: 中 (卡片不捕获)", "玻璃质量: 低 (全部不捕获)" };
            if (li::Button("quality", L.Row(80.0f), qualityNames[Demo.quality])) {
                Demo.quality = (Demo.quality + 1) % 3;
                li::GetConfig().quality = (li::Quality)Demo.quality;
            }
            L.Space(6.0f);
            // 帧率上限: 跟随屏幕 -> 30 -> 60 -> 90 -> 120. 后面跟着实测帧率, 一眼能看出上限有没有生效
            {
                static const int caps[5] = { 0, 30, 60, 90, 120 };
                static char fpsLabel[96];
                if (Demo.fpsCap == 0) snprintf(fpsLabel, sizeof(fpsLabel), "帧率上限: 跟随屏幕  (当前 %.0f fps)", Demo.fpsSmooth);
                else snprintf(fpsLabel, sizeof(fpsLabel), "帧率上限: %d  (当前 %.0f fps)", Demo.fpsCap, Demo.fpsSmooth);
                if (li::Button("fpscap", L.Row(80.0f), fpsLabel)) {
                    int k = 0;
                    for (int i = 0; i < 5; ++i) if (caps[i] == Demo.fpsCap) k = i;
                    Demo.fpsCap = caps[(k + 1) % 5];
                    apply_frame_rate_vote();
                }
            }
            L.Space(6.0f);
            if (li::Button("exit", L.Row(80.0f), "退出程序", T.red)) {
                *main_thread_flag = false;
            }
        }

        // ── Tab 4: 液态玻璃组件演示 (ytbl_api::DrawAll) ──
        else if (tab == 4) {
            // 放进一个透明子窗口, 让 DrawAll 里的 ImGui 布局 (Spacing/Dummy/Button) 有正确的可用宽度
            const ImRect& c = li::GetIsland().content;
            const float pad = li::Pt(18.0f);
            const ImVec2 sz(c.GetWidth() - pad * 2.0f, c.Max.y - L.y - pad);
            if (sz.x > 10.0f && sz.y > 10.0f && li::GetIsland().contentAlpha > 0.5f) {
                ImGui::SetCursorScreenPos(ImVec2(c.Min.x + pad, L.y));
                ImGui::BeginChild("##ytbl_orig", sz, ImGuiChildFlags_None,
                                  ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
                                  ImGuiWindowFlags_NoBackground);
                ytbl_api::DrawAll();
                ImGui::EndChild();
            }
        }
    }
    li::EndIsland();

    ImGui::End();
    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar(2);
}
