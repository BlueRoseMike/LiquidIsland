/**
 * 液态灵动岛 UI 套件 - 演示层
 * 把这里当模板: 5 个 Tab 的内容随便替换成你自己的功能开关 (第 5 个是 ytbl 组件的一行式演示).
 */
#include "draw.h"

#include <string.h>
#include <time.h>
#include <mutex>
#ifdef __ANDROID__
#include <dlfcn.h>
#include <unistd.h>
#include <sys/system_properties.h>
#endif

#include "My_font/zh_Font.h"
#include "My_font/fontawesome-brands.h"
#include "My_font/fontawesome-regular.h"
#include "My_font/fontawesome-solid.h"
#include "My_font/gui_icon.h"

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

// Surface 的销毁 / 重建 和 main.cpp 里的镜像轮询线程互斥 (两边都要动 Surface 的缓存表)
std::mutex g_surface_mutex;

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
        else if (strcmp(a, "--lang") == 0 && v) { g_launch.lang = (strcasecmp(v, "zh") == 0) ? 0 : 1; ++i; }
        else if (strcmp(a, "--quality") == 0 && v) { g_launch.quality = atoi(v); ++i; }
        else if (strcmp(a, "--tab") == 0 && v)     { g_launch.tab = atoi(v); ++i; }
        else if (strcmp(a, "--fps") == 0 && v) {
            const int f = atoi(v);
            g_launch.fps = (f == 30 || f == 60 || f == 90 || f == 120) ? f : 0;
            ++i;
        }
    }
}

// ═══════════════════════════════════════════════════
//  界面语言 (中文 / 英文)
// ═══════════════════════════════════════════════════
// --lang zh|en 指定; 不写就跟手机系统的语言 (系统属性 persist.sys.locale, 没有再看 ro.product.locale):
// 以 "zh" 开头、或者读不到 = 中文, 其余 = 英文. 演示自己的文字两种语言各写一份, 用 TR() 按当前语言取;
// 套件自带的文字 (岛上的 "菜单" / "关闭"、标题、主题名) 由 li::SetLanguage 管
static bool g_en = false;
static const char* TR(const char* zh, const char* en) { return g_en ? en : zh; }

static void ui_language_init() {
    static bool done = false;
    if (done) return;
    done = true;
    if (g_launch.lang >= 0) {
        g_en = g_launch.lang == 1;
    } else {
#ifdef __ANDROID__
        char loc[PROP_VALUE_MAX] = "";
        if (__system_property_get("persist.sys.locale", loc) <= 0) __system_property_get("ro.product.locale", loc);
        g_en = loc[0] != 0 && strncasecmp(loc, "zh", 2) != 0;
#endif
    }
    if (g_en) {
        // 第 5 个 Tab (ytbl_api::DrawAll 一行式演示) 里的文字
        ytbl_api::buttonText       = "Glass button";   // 按钮宽 120dp, 再长就放不下
        ytbl_api::dialogButtonText = "Open dialog";
        ytbl_api::panelCaption     = "The glass panel refracts the stripes behind it";
        ytbl_api::tabLabel0 = "Home";  ytbl_api::tabLabel1 = "Explore";
        ytbl_api::tabLabel2 = "Inbox"; ytbl_api::tabLabel3 = "Me";
        ytbl_api::dialogTitle   = "Liquid glass dialog";
        ytbl_api::dialogMessage = "A modal liquid glass dialog:\nscrim + glass card + spring scale in / out.\n"
                                  "Tap the scrim or \"Cancel\" to close; \"OK\" returns 2.";
        ytbl_api::Dialog().cancelText = "Cancel";
        ytbl_api::Dialog().okayText   = "OK";
    }
}

static bool config_load();   // 定义在下面 "配置的保存和读取" 一节

// 保存过的配置和启动参数都只在第一次初始化时应用 (先配置, 后启动参数: 命令行写了的以命令行为准).
// init_My_drawdata 在 Surface 重建后会再走一遍, 那时不能把用户运行中改过的主题 / 质量 / 当前 Tab 又打回去.
static void apply_launch_options() {
    static bool applied = false;
    if (applied) return;
    applied = true;
    config_load();
    if (g_launch.preset >= 0 && g_launch.preset < (int)li::Preset::Count_)
        li::ApplyPreset((li::Preset)g_launch.preset);
    if (g_launch.accentSet)
        li::ApplyAccent(IM_COL32((g_launch.accent >> 16) & 0xFF, (g_launch.accent >> 8) & 0xFF, g_launch.accent & 0xFF, 255));
    if (g_launch.quality >= 0 && g_launch.quality <= 2)
        li::GetConfig().quality = (li::Quality)g_launch.quality;
    if (g_launch.tab >= 0) li::SetTab(g_launch.tab);
    if (g_launch.open) li::SetOpen(true);
}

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
static int64_t mono_ns();

void init_My_drawdata() {
    ImGui::StyleColorsDark();
    // 图集高度不凑成 2 的幂: 默认配置实际只用到两千多行, 凑成 4096 行会白占四成的纹理 (GLES3 支持非 2 的幂纹理).
    // 要在图集构建 (第一次 NewFrame) 之前设; Surface 重建后上下文是新的, 这里会再设一遍
    ImGui::GetIO().Fonts->Flags |= ImFontAtlasFlags_NoPowerOfTwoHeight;
    // 字体图集是这个程序最大的一块内存 (每个字体 x 每个字都要烘一张位图):
    // 默认只烘通用规范汉字 (--glyphs), 只用内嵌的一种字体 (--font 可以换成系统字体或两种都用)
    if (g_launch.fontMode == 0) ImGui::SystemFont = NULL;
    else ImGui::My_Android_LoadSystemFont(40.0f, ImGui::My_GetGlyphRanges(g_launch.glyphs));
    M_Android_LoadFont(40.0f);
    ImGui::GetStyle().ScaleAllSizes(3.25f);

    // 液态灵动岛: GL + ImGui + 字体都就绪之后初始化 (Surface 重建后会再走一次)
    screen_config();
    li::GetConfig().enableGlass = (strcmp(graphics->RenderName, "OpenGL") == 0);   // Vulkan 时退化平面
    li::Init((float)displayInfo.width, (float)displayInfo.height, zh_font, icon_font_2);
    // --font both 时: 行和卡片的标签用系统字体的常规字重, 标题 / 数值 / 按钮仍用 OPPO Sans 粗体.
    // 其余情况全部文字是同一种字体, 不单设标签字体
    li::SetLabelFont(g_launch.fontMode == 2 ? ImGui::SystemFont : NULL);
    // 界面语言. 套件自带的文字 (岛上的 "菜单" / "关闭"、标题 "液态灵动岛"、主题名) 跟着它走;
    // 想换成自己的: li::SetTitle("...") / li::SetCollapsedLabel("收起时", "展开时")
    ui_language_init();
    li::SetLanguage(g_en ? li::Lang::English : li::Lang::Chinese);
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
        {
            std::lock_guard<std::mutex> lk(g_surface_mutex);   // 镜像轮询线程正在用的话等它这一轮跑完
            android::ANativeWindowCreator::Destroy(::window);
            ::window = android::ANativeWindowCreator::Create(
                "AImGui", native_window_screen_x, native_window_screen_y, permeate_record);
        }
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
    // 屏幕方向 / 尺寸: 每 50ms 问一次 SurfaceFlinger 就够了.
    // (每问一次是一次同步的 binder 调用; 旧版每帧都问, 120 帧就是每秒 120 次, 问回来的几乎永远是同一个答案)
    static uint32_t orientation = -1;
    static int64_t lastPoll = 0;
    const int64_t pollNow = mono_ns();
    if (lastPoll == 0 || pollNow - lastPoll >= 50 * 1000000LL) {
        lastPoll = pollNow;
        screen_config();
    }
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
    bool  touchPassThrough = false;   // 触摸穿透: false = 点在菜单上的手指不转发给游戏 (默认)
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

// 整机内存 (GB), 给主页 "内存" 卡片用: 已占用 / 总量. 已占用 = 总量 - 可用,
// "可用" 取内核估的 MemAvailable (还能分给新程序的量, 算上了随时能回收的缓存), 比 MemFree 接近真实感受.
// 每秒读一次 /proc/meminfo; 读不到返回 false
static bool system_memory_gb(float* usedGb, float* totalGb) {
    static bool ok = false;
    static float used = 0.0f, total = 0.0f;
#ifdef __ANDROID__
    static int64_t lastNs = 0;
    const int64_t now = mono_ns();
    if (lastNs == 0 || now - lastNs >= 1000000000LL) {
        lastNs = now;
        ok = false;
        if (FILE* f = fopen("/proc/meminfo", "r")) {
            char line[128];
            long totalKb = 0, availKb = -1;
            while (fgets(line, sizeof(line), f)) {
                if (sscanf(line, "MemTotal: %ld kB", &totalKb) == 1) continue;
                if (sscanf(line, "MemAvailable: %ld kB", &availKb) == 1) break;   // 它排在 MemTotal 后面
            }
            fclose(f);
            if (totalKb > 0 && availKb >= 0 && availKb <= totalKb) {
                total = (float)totalKb / (1024.0f * 1024.0f);
                used = (float)(totalKb - availKb) / (1024.0f * 1024.0f);
                ok = true;
            }
        }
    }
#endif
    *usedGb = used;
    *totalGb = total;
    return ok;
}

// 本进程的常驻内存 (RSS, MB), 主页卡片下面那行小字用. 每秒读一次 /proc/self/statm; 读不到返回 -1
static int process_rss_mb() {
    static int cached = -1;
#ifdef __ANDROID__
    static int64_t lastNs = 0;
    const int64_t now = mono_ns();
    if (lastNs != 0 && now - lastNs < 1000000000LL) return cached;
    lastNs = now;
    cached = -1;
    if (FILE* f = fopen("/proc/self/statm", "r")) {
        long totalPages = 0, residentPages = 0;
        if (fscanf(f, "%ld %ld", &totalPages, &residentPages) == 2)
            cached = (int)((int64_t)residentPages * (int64_t)sysconf(_SC_PAGESIZE) / (1024 * 1024));
        fclose(f);
    }
#endif
    return cached;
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
    if (!fromLaunch) { fromLaunch = true; if (g_launch.fps >= 0) Demo.fpsCap = g_launch.fps; }   // 没写 --fps 就用保存过的
    apply_frame_rate_vote();
}

void frame_pace() {
    static int64_t next = 0;                 // 时间表: 下一帧该开始的时刻
    if (Demo.fpsCap <= 0) { next = 0; return; }
    const int64_t now = mono_ns();
    const int64_t period = 1000000000LL / Demo.fpsCap;
    if (next == 0) next = now;
    // 按时间表往后排一格. 旧版每帧都从 "睡醒的那一刻" 重新算, 等于每个周期都少了下面那 1.5ms:
    // 上限 30 实际跑 31, 120Hz 屏上选 60 实际跑 65, 而且出帧间隔时长时短
    next += period;
    // 比时间表早 1.5ms 醒: 留给下一帧的绘制 + swap 去赶上它该赶的那次垂直同步
    const int64_t wake = next - 1500000LL;
    if (wake > now) {
        struct timespec ts;
        ts.tv_sec = (time_t)(wake / 1000000000LL);
        ts.tv_nsec = (long)(wake % 1000000000LL);
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, nullptr);
    } else {
        // 已经晚了: 屏幕的垂直同步本来就不比上限快 (比如 60Hz 屏上选 60 / 120), 或者刚卡了一下.
        // 从现在重新排, 不攒欠账 (否则之后会连着好几帧不睡去 "追进度")
        next = now + 1500000LL;
    }
}

// ═══════════════════════════════════════════════════
//  配置的保存和读取 (设置页的 "保存" / "刷新")
// ═══════════════════════════════════════════════════
// 一个 "名字=数值" 一行的文本文件, 放在可执行文件旁边 (LiquidIsland.cfg). 存的是设置页和各功能页上能改的东西:
// 主题预设、玻璃质量、帧率上限、演示用的功能开关. 启动时读一次 (命令行参数写了的以命令行为准).
// 接入自己的功能时, 把 Demo 里的字段换掉, 这里的两张表跟着改就行.
// "防止录屏" 不在里面: 它一变就要重建 Surface, 仍然只由设置页的开关当场决定.
static const char* config_path() {
    static char path[512] = "";
    if (path[0]) return path;
#ifdef __ANDROID__
    const ssize_t n = readlink("/proc/self/exe", path, sizeof(path) - 32);
    if (n > 0) {
        path[n] = 0;
        char* slash = strrchr(path, '/');
        if (slash) slash[1] = 0; else path[0] = 0;
    } else {
        path[0] = 0;
    }
#endif
    strncat(path, "LiquidIsland.cfg", sizeof(path) - strlen(path) - 1);
    return path;
}

static bool config_save() {
    FILE* f = fopen(config_path(), "w");
    if (!f) return false;
    fprintf(f, "preset=%d\nquality=%d\nfps=%d\n", (int)li::GetPreset(), (int)li::GetConfig().quality, Demo.fpsCap);
    fprintf(f, "espBox=%d\nespBone=%d\nespHealth=%d\nespDistance=%d\nespLineWidth=%.2f\n",
            (int)Demo.espBox, (int)Demo.espBone, (int)Demo.espHealth, (int)Demo.espDistance, Demo.espLineWidth);
    fprintf(f, "aimEnable=%d\naimVisibleOnly=%d\naimFov=%.1f\naimSmooth=%.1f\n",
            (int)Demo.aimEnable, (int)Demo.aimVisibleOnly, Demo.aimFov, Demo.aimSmooth);
    fprintf(f, "safeMode=%d\ntouchPassThrough=%d\n", (int)Demo.safeMode, (int)Demo.touchPassThrough);
    const bool ok = !ferror(f);
    return fclose(f) == 0 && ok;
}

// 返回 false = 没有存档 (或者打不开). 文件里没有的项、认不出的项、越界的数都不动现有的值
static bool config_load() {
    FILE* f = fopen(config_path(), "r");
    if (!f) return false;
    char line[96];
    while (fgets(line, sizeof(line), f)) {
        char key[32];
        float v = 0.0f;
        if (sscanf(line, " %31[^= ] = %f", key, &v) != 2) continue;
        const int iv = (int)v;
        const bool on = v != 0.0f;
        if      (!strcmp(key, "preset"))  { if (iv >= 0 && iv < (int)li::Preset::Count_ && iv != (int)li::GetPreset()) li::ApplyPreset((li::Preset)iv); }
        else if (!strcmp(key, "quality")) { if (iv >= 0 && iv <= 2) li::GetConfig().quality = (li::Quality)iv; }
        else if (!strcmp(key, "fps"))     { if (iv == 0 || iv == 30 || iv == 60 || iv == 90 || iv == 120) Demo.fpsCap = iv; }
        else if (!strcmp(key, "espBox"))           Demo.espBox = on;
        else if (!strcmp(key, "espBone"))          Demo.espBone = on;
        else if (!strcmp(key, "espHealth"))        Demo.espHealth = on;
        else if (!strcmp(key, "espDistance"))      Demo.espDistance = on;
        else if (!strcmp(key, "espLineWidth"))     { if (v >= 1.0f && v <= 6.0f) Demo.espLineWidth = v; }
        else if (!strcmp(key, "aimEnable"))        Demo.aimEnable = on;
        else if (!strcmp(key, "aimVisibleOnly"))   Demo.aimVisibleOnly = on;
        else if (!strcmp(key, "aimFov"))           { if (v >= 10.0f && v <= 360.0f) Demo.aimFov = v; }
        else if (!strcmp(key, "aimSmooth"))        { if (v >= 0.0f && v <= 100.0f) Demo.aimSmooth = v; }
        else if (!strcmp(key, "safeMode"))         Demo.safeMode = on;
        else if (!strcmp(key, "touchPassThrough")) Demo.touchPassThrough = on;
    }
    fclose(f);
    apply_frame_rate_vote();   // 帧率上限可能变了 (Surface 还没建好时这里什么都不做, 建好后会再申请)
    return true;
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
    const li::TabDesc tabs[5] = {
        { ICON_FA_HOUSE,      TR("主页", "Home") },
        { ICON_FA_EYE,        TR("绘制", "Draw") },
        { ICON_FA_CROSSHAIRS, TR("自瞄", "Aim") },
        { ICON_FA_GEAR,       TR("设置", "Settings") },
        { ICON_FA_DROPLET,    TR("液态玻璃组件", "Liquid glass widgets") },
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
            // 整机内存: 已占用 / 总量 (GB), 比如 17.3 / 22.9
            char memBuf[32];
            float memUsed = 0.0f, memTotal = 0.0f;
            if (system_memory_gb(&memUsed, &memTotal)) snprintf(memBuf, sizeof(memBuf), "%.1f / %.1f G", memUsed, memTotal);
            else snprintf(memBuf, sizeof(memBuf), "--");
            struct CardDesc { const char* ico; const char* lbl; const char* val; ImU32 col; };
            const CardDesc cards[4] = {
                { ICON_FA_GAMEPAD,      TR("游戏进程", "Game process"), TR("运行中", "Running"),    T.green  },
                // 触摸穿透的真实状态 (旧版这张卡显示的其实是 "防止录屏" 的变量, 名字对不上)
                { ICON_FA_HAND_POINTER, TR("触摸穿透", "Touch pass-through"),
                  Demo.touchPassThrough ? TR("开启", "On") : TR("关闭", "Off"), Demo.touchPassThrough ? T.orange : T.green },
                { ICON_FA_GAUGE,        TR("帧率", "Frame rate"),       fpsBuf,                     T.accent },
                { ICON_FA_MEMORY,       TR("内存", "Memory"),           memBuf,                     T.textSecondary },   // 手机整机: 已占用 / 总量
            };
            ImRect cells[4];
            L.Grid(2, 150.0f, 12.0f, cells, 4);
            for (int i = 0; i < 4; ++i)
                li::Card(cards[i].lbl, cells[i], cards[i].ico, cards[i].lbl, cards[i].val, cards[i].col);

            L.Space(6.0f);
            char jobBuf[128];
            int jobLen = snprintf(jobBuf, sizeof(jobBuf), TR("玻璃任务 %d / %d%s", "Glass jobs %d / %d%s"),
                     ytbl::GetGlassJobCount(), ytbl::GetGlassJobCapacity(),
                     ytbl::GetDroppedGlassJobs() > 0 ? TR("  (已丢弃: 玻璃块超过任务池)", "  (dropped: more glass than the job pool)") : "");
            // 这个程序自己占了多少 (RSS): 上面的卡片现在是整机的数, 自己的放这里
            const int rssMb = process_rss_mb();
            if (rssMb >= 0 && jobLen > 0 && jobLen < (int)sizeof(jobBuf))
                snprintf(jobBuf + jobLen, sizeof(jobBuf) - (size_t)jobLen, TR("  ·  本程序 %d MB", "  ·  this process %d MB"), rssMb);
            const ImRect info = L.Row(32.0f);
            li::Text(ImGui::GetWindowDrawList(), li::Pt(26.0f), ImVec2(info.Min.x + li::Pt(6.0f), info.Min.y),
                     li::WithAlpha(T.textMuted, li::GetIsland().contentAlpha), jobBuf);
        }

        // ── Tab 1: 绘制 ──────────────────────
        else if (tab == 1) {
            li::ToggleRow("box",   L.Row(92.0f), ICON_FA_VECTOR_SQUARE, TR("方框", "Box"),          &Demo.espBox);
            li::ToggleRow("bone",  L.Row(92.0f), ICON_FA_BONE,         TR("骨骼", "Skeleton"),      &Demo.espBone);
            li::ToggleRow("hp",    L.Row(92.0f), ICON_FA_HEART_PULSE,  TR("血条", "Health bar"),    &Demo.espHealth);
            li::ToggleRow("dist",  L.Row(92.0f), ICON_FA_RULER_HORIZONTAL, TR("距离", "Distance"),  &Demo.espDistance);
            li::SliderRow("lw",    L.Row(92.0f), ICON_FA_PEN,          TR("线宽", "Line width"),    &Demo.espLineWidth, 1.0f, 6.0f, "%.1f");
        }

        // ── Tab 2: 自瞄 ──────────────────────
        else if (tab == 2) {
            li::ToggleRow("aim",   L.Row(92.0f), ICON_FA_CROSSHAIRS,   TR("启用自瞄", "Enable aim"),  &Demo.aimEnable);
            li::ToggleRow("vis",   L.Row(92.0f), ICON_FA_EYE,          TR("仅可见", "Visible only"),  &Demo.aimVisibleOnly);
            li::SliderRow("fov",   L.Row(92.0f), ICON_FA_CIRCLE_DOT,   "FOV",      &Demo.aimFov, 10.0f, 360.0f, "%.0f");
            li::SliderRow("smooth",L.Row(92.0f), ICON_FA_BEZIER_CURVE, TR("平滑", "Smoothing"),       &Demo.aimSmooth, 0.0f, 100.0f, "%.0f");
        }

        // ── Tab 3: 设置 ──────────────────────
        else if (tab == 3) {
            // 防止录屏: 翻转后需要重建 Surface (框架原有逻辑)
            if (li::ToggleRow("perm", L.Row(92.0f), ICON_FA_VIDEO_SLASH, TR("防止录屏", "Hide from screen recording"), &permeate_record))
                permeate_record_ini = true;
            // 触摸穿透: 关 (默认) = 点菜单的手指只给菜单, 不会同时点到底下的游戏; 开 = 所有触摸照旧全部转发
            li::ToggleRow("pass", L.Row(92.0f), ICON_FA_HAND_POINTER, TR("触摸穿透", "Touch pass-through"), &Demo.touchPassThrough);
            li::ToggleRow("safe", L.Row(92.0f), ICON_FA_SHIELD_HALVED, TR("安全模式", "Safe mode"), &Demo.safeMode);

            // 下面三行是 "值行": 点一下换下一档, 右边显示当前值. 和上面的开关隔开一点 (组内 12, 组间 24)
            L.Space(12.0f);
            // 主题预设 (冰川 / 紫 / 蓝 / 绿 / 红 / 橙 / 黑白 / 白透明玻璃); 也可以 li::ApplyAccent(任意颜色) 自动推导整套
            if (li::ValueRow("theme", L.Row(92.0f), ICON_FA_PALETTE, TR("主题", "Theme"), li::PresetName(li::GetPreset())))
                li::ApplyPreset((li::Preset)(((int)li::GetPreset() + 1) % (int)li::Preset::Count_));
            // 质量档位
            {
                const char* qualityNames[3] = { TR("高 · 全部捕获", "High · all capture"),
                                                TR("中 · 卡片不捕获", "Medium · cards don't capture"),
                                                TR("低 · 全部不捕获", "Low · nothing captures") };
                li::Quality& q = li::GetConfig().quality;
                if (li::ValueRow("quality", L.Row(92.0f), ICON_FA_LAYER_GROUP, TR("玻璃质量", "Glass quality"), qualityNames[(int)q % 3]))
                    q = (li::Quality)(((int)q + 1) % 3);
            }
            // 帧率上限: 分段选择, 点一档或者按住横着拖 (跟随屏幕 / 30 / 60 / 90 / 120).
            // 标签后面跟着实测帧率, 一眼能看出上限有没有生效
            {
                static const int caps[5] = { 0, 30, 60, 90, 120 };
                const char* capNames[5] = { TR("跟随", "Auto"), "30", "60", "90", "120" };
                char fpsLabel[64];
                snprintf(fpsLabel, sizeof(fpsLabel), TR("帧率上限  ·  实测 %.0f", "Frame rate cap  ·  measured %.0f"), Demo.fpsSmooth);
                int k = 0;
                for (int i = 0; i < 5; ++i) if (caps[i] == Demo.fpsCap) k = i;
                if (li::SegmentedRow("fpscap", L.Row(132.0f), ICON_FA_GAUGE, fpsLabel, capNames, 5, &k)) {
                    Demo.fpsCap = caps[k];
                    apply_frame_rate_vote();
                }
            }
            L.Space(12.0f);
            // 刷新 = 把上次保存的配置读回来 (没保存的改动作废); 保存 = 写到可执行文件旁边的 LiquidIsland.cfg; 退出.
            // 点完按钮上的字换成结果, 一秒半后换回来
            {
                static int noteFor = -1;
                static double noteUntil = 0.0;
                static const char* noteText = "";
                const double now = ImGui::GetTime();
                ImRect c[3];
                L.Grid(3, 80.0f, 12.0f, c, 3);
                if (li::Button("reload", c[0], (noteFor == 0 && now < noteUntil) ? noteText : TR("刷新", "Reload"), T.accent)) {
                    noteText = config_load() ? TR("已读回", "Loaded") : TR("没有存档", "Nothing saved");
                    noteFor = 0;
                    noteUntil = now + 1.5;
                }
                if (li::Button("save", c[1], (noteFor == 1 && now < noteUntil) ? noteText : TR("保存", "Save"), T.green)) {
                    noteText = config_save() ? TR("已保存", "Saved") : TR("保存失败", "Save failed");
                    noteFor = 1;
                    noteUntil = now + 1.5;
                }
                if (li::Button("exit", c[2], TR("退出", "Exit"), T.red)) {
                    *main_thread_flag = false;
                }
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

    // 告诉触摸层菜单现在占哪块屏幕: 岛一直在; 面板只要还看得见 (包括开合动画途中) 就算.
    // 没开穿透时, 按下时落在这些矩形里的手指不会转发给游戏.
    {
        const li::IslandState& st = li::GetIsland();
        Touch::UiRect rects[2];
        int n = 0;
        rects[n++] = { st.island.Min.x, st.island.Min.y, st.island.Max.x, st.island.Max.y };
        if (st.progress > 0.02f) rects[n++] = { st.rect.Min.x, st.rect.Min.y, st.rect.Max.x, st.rect.Max.y };
        Touch::SetUiRects(rects, n);
        Touch::SetPassThrough(Demo.touchPassThrough);
    }

    ImGui::End();
    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar(2);
}
