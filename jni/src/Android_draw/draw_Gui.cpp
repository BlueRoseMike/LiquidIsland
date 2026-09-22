/**
 * 液态灵动岛 UI 套件 - 演示层
 * 把这里当模板: 4 个 Tab 的内容随便替换成你自己的功能开关.
 */
#include "draw.h"

#include <string.h>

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
    static const char* presetNames[] = { "purple", "blue", "green", "red", "orange", "mono", "clear" };
    for (int i = 1; i < argc; ++i) {
        const char* a = argv[i];
        const char* v = (i + 1 < argc) ? argv[i + 1] : nullptr;
        if (strcmp(a, "--open") == 0) { g_launch.open = true; }
        else if (strcmp(a, "--logo") == 0) { g_launch.logo = true; }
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
    }
}

static void apply_launch_options() {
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
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;
    config.SizePixels           = SizePixels;
    config.OversampleH          = 1;
    ::zh_font = io.Fonts->AddFontFromMemoryTTF(
        (void*)OPPOSans_H, OPPOSans_H_size, 0.0f,
        &config, io.Fonts->GetGlyphRangesChineseFull());

    // FontAwesome 合并进 zh_font (MergeMode), 所以 icon_font_* 和 zh_font 是同一个 ImFont
    static const ImWchar icon_range[] = {ICON_MIN_FA, ICON_MAX_FA, 0};
    ImFontConfig ic;
    ic.MergeMode = true; ic.PixelSnapH = true;
    ic.OversampleH = 3;  ic.OversampleV = 3;
    ic.SizePixels  = SizePixels;
    ::icon_font_0 = io.Fonts->AddFontFromMemoryCompressedTTF(
        &font_awesome_brands_compressed_data,
        sizeof(font_awesome_brands_compressed_data), 0.0f, &ic, icon_range);
    ::icon_font_1 = io.Fonts->AddFontFromMemoryCompressedTTF(
        &font_awesome_regular_compressed_data,
        sizeof(font_awesome_regular_compressed_data), 0.0f, &ic, icon_range);
    ::icon_font_2 = io.Fonts->AddFontFromMemoryCompressedTTF(
        &font_awesome_solid_compressed_data,
        sizeof(font_awesome_solid_compressed_data), 0.0f, &ic, icon_range);

    io.Fonts->AddFontDefault();
    return zh_font != nullptr;
}

void init_My_drawdata() {
    ImGui::StyleColorsDark();
    ImGui::My_Android_LoadSystemFont(40.0f);
    M_Android_LoadFont(40.0f);
    ImGui::GetStyle().ScaleAllSizes(3.25f);
    ::Aekun_image = graphics->LoadTextureFromMemory(
        (void*)picture_ZhenAiKun_PNG_H, sizeof(picture_ZhenAiKun_PNG_H));

    // 液态灵动岛: GL + ImGui + 字体都就绪之后初始化 (Surface 重建后会再走一次)
    screen_config();
    li::GetConfig().enableGlass = (strcmp(graphics->RenderName, "OpenGL") == 0);   // Vulkan 时退化平面
    li::Init((float)displayInfo.width, (float)displayInfo.height, zh_font, icon_font_2);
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
} Demo;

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
        { ICON_FA_PEN,        "绘制" },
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
                { ICON_FA_CIRCLE_CHECK, "游戏进程", "运行中",                         T.green  },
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
            li::ToggleRow("box",   L.Row(92.0f), ICON_FA_EYE,          "方框",     &Demo.espBox);
            li::ToggleRow("bone",  L.Row(92.0f), ICON_FA_SKULL,        "骨骼",     &Demo.espBone);
            li::ToggleRow("hp",    L.Row(92.0f), ICON_FA_HEART,        "血条",     &Demo.espHealth);
            li::ToggleRow("dist",  L.Row(92.0f), ICON_FA_LOCATION_CROSSHAIRS, "距离", &Demo.espDistance);
            li::SliderRow("lw",    L.Row(92.0f), ICON_FA_SLIDERS,      "线宽",     &Demo.espLineWidth, 1.0f, 6.0f, "%.1f");
        }

        // ── Tab 2: 自瞄 ──────────────────────
        else if (tab == 2) {
            li::ToggleRow("aim",   L.Row(92.0f), ICON_FA_CROSSHAIRS,   "启用自瞄", &Demo.aimEnable);
            li::ToggleRow("vis",   L.Row(92.0f), ICON_FA_EYE,          "仅可见",   &Demo.aimVisibleOnly);
            li::SliderRow("fov",   L.Row(92.0f), ICON_FA_BULLSEYE,     "FOV",      &Demo.aimFov, 10.0f, 360.0f, "%.0f");
            li::SliderRow("smooth",L.Row(92.0f), ICON_FA_WAND_MAGIC_SPARKLES, "平滑", &Demo.aimSmooth, 0.0f, 100.0f, "%.0f");
        }

        // ── Tab 3: 设置 ──────────────────────
        else if (tab == 3) {
            // 防止录屏: 翻转后需要重建 Surface (框架原有逻辑)
            if (li::ToggleRow("perm", L.Row(92.0f), ICON_FA_HAND_POINTER, "防止录屏", &permeate_record))
                permeate_record_ini = true;
            li::ToggleRow("safe", L.Row(92.0f), ICON_FA_SHIELD, "安全模式", &Demo.safeMode);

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
