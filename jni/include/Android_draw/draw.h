#ifndef NATIVESURFACE_DRAW_H
#define NATIVESURFACE_DRAW_H

#include <stdio.h>
#include <stdlib.h>
#include <mutex>

#include "ImGui/imgui.h"
#include "ImGui/imgui_internal.h"
#include "native_surface/ANativeWindowCreator.h"

#include "AndroidImgui.h"
#include "TouchHelperA.h"//触摸
#include "my_imgui.h"     //字体

extern std::unique_ptr<AndroidImgui> graphics;
extern ANativeWindow *window;
extern android::ANativeWindowCreator::DisplayInfo displayInfo;// 屏幕信息
extern ImGuiWindow *g_window;// 窗口信息

extern int abs_ScreenX, abs_ScreenY;// 绝对屏幕X _ Y
extern int native_window_screen_x, native_window_screen_y;
extern std::mutex g_surface_mutex;// Surface 的销毁 / 重建 和 镜像轮询线程 互斥

extern ImFont* zh_font;
extern ImFont* icon_font_0;
extern ImFont* icon_font_1;
extern ImFont* icon_font_2;


// 上次UI位置
struct Last_ImRect {
    float Pos_x;
    float Pos_y;
    float Size_x;
    float Size_y;
};
extern struct Last_ImRect LastCoordinate;
//是否过录制
extern bool permeate_record;
extern bool permeate_record_ini;


// 启动参数 (main.cpp 解析, init_My_drawdata 应用):
//   --open            启动即展开面板
//   --preset <name>   purple|blue|green|red|orange|mono|clear|glacier
//   --accent RRGGBB   任意主色 (自动推导整套)
//   --quality 0|1|2   玻璃质量 高|中|低
//   --tab N           初始 Tab
//   --logo            面板显示 SCP 水印 (默认不显示)
//   --lang zh|en      界面语言. 不写 = 跟手机系统: 系统语言是中文 (或者读不到) 就中文, 否则英文
//   --fps N          帧率上限 0|30|60|90|120 (0 = 跟随屏幕; 不写 = 用保存过的配置, 没保存过就是跟随屏幕)
//   --glyphs <mode>   full|std|common  字体烘焙的汉字范围: 全部 2 万多字 | 通用规范 7832 字 (默认) | 2500 常用字
//   --font <which>    embedded|system|both  用哪种字体:
//                       embedded  只用内嵌的 OPPO Sans 粗体 (默认; 每台手机上长得一样)
//                       system    只用手机 /system/fonts 里的 Noto Sans CJK 常规体 (找不到就退回内嵌的)
//                       both      两种都加载: 标题 / 数值用内嵌粗体, 行 / 卡片的标签用系统常规体 (多占约 16 MB)
struct LaunchOptions {
    bool open = false;
    bool logo = false;
    int  glyphs = 1;           // 0 full / 1 std / 2 common
    int  fontMode = 0;         // 0 embedded / 1 system / 2 both
    int  fps = -1;             // 帧率上限: -1 = 没指定 (用保存过的配置, 没有就跟随屏幕), 0 = 跟随屏幕
    int  preset = -1;
    bool accentSet = false;
    unsigned int accent = 0;   // 0xRRGGBB
    int  quality = -1;
    int  tab = -1;
    int  lang = -1;            // 界面语言: -1 = 跟手机系统, 0 中文, 1 英文
};
extern LaunchOptions g_launch;
extern void parse_launch_args(int argc, char* argv[]);

extern void screen_config();// 获取屏幕信息
extern void drawBegin();// 布局UI
extern void Layout_tick_UI(bool *main_thread_flag);
extern void init_My_drawdata();// 初始化绘制数据
extern void frame_pace();      // 帧率上限: 每帧 EndFrame() 之后调用一次 (见 draw_Gui.cpp)




#endif //NATIVESURFACE_DRAW_H
