/**
 * 液态灵动岛 UI 开发套件  (LiquidIsland)
 * 2026/9/22
 *
 * 以 ytbl 液态玻璃为渲染底座的灵动岛式悬浮菜单:
 *   - 顶部挖孔处一个常驻的胶囊形玻璃 "岛"; 点一下, 面板玻璃体从岛里长出来、落到屏幕中央
 *     (位置 / 大小 / 圆角 / 玻璃参数弹簧插值), 再点岛缩回岛里
 *   - 面板左侧竖排图标 Tab (玻璃指示器弹簧滑动), 右侧内容区
 *   - 内容区组件: 玻璃卡片 / 开关行 / 值行 / 滑块行 / 按钮 / 占位
 *   - 三档质量 (每块 "捕获玻璃" = 一次 glCopyTexSubImage2D, 是主要开销):
 *       High   全部玻璃都捕获帧缓冲 (折射身后内容)
 *       Medium 岛 / 面板 / 指示器 捕获, 开关滑块的拇指只在按着时捕获; 卡片 / 行 不捕获
 *              (只有底色 + 高光 + 内阴影), Button 退成平面按钮
 *       Low    全部不捕获. 岛 / 面板 / 指示器 / Button 是平面画的 (Theme::flat* 的颜色, 接近不透明, 没有极光);
 *              卡片 / 行 / 拇指仍由玻璃着色器画, 只是不捕获
 *     Vulkan 后端 (ytbl 未初始化) 自动退化为平面绘制, 不会空白
 *
 * 2026/12/24 修订:
 *   - 新增 SegmentedRow (分段选择: 点选 + 拖动, 指示器走弹簧)
 * 2026/12/26 修订:
 *   - 同一份代码也跑在 Direct3D 11 上 (Windows, 见 windows/): Init 多一个可选的设备参数
 *   - 新增 Config::panelBelowIsland (面板落在岛正下方), IslandState 多了 panelTarget / islandBase
 *   - 兼容 ImGui 1.92 起的动态字体 (图标对中的度量改从 ImFontBaked 取)
 * 2026/12/23 修订:
 *   - ToggleRow 整行可点 (开关两侧的边距不再是死区); 初值为开的开关第一次出现时直接到位
 *   - 开关 / 滑块 / 按钮随内容透明度淡入淡出 (旧版在透明度 0.5 处从平面画法突变成玻璃画法)
 *   - SetTab 越界时指示器不再滑出面板; 面板没显示时指示器直接到位
 *   - 每帧按 Config 重算几何: 运行时改尺寸立刻生效, 不用再调 SetScreen
 *   - 去掉 PanelMode::Morph (岛本身变成面板那一套): 岛常驻, 固定在 notchCenterYRatio; 面板悬浮 (默认从岛里展开)
 *   - 默认主题改为冰川 (Preset::Glacier); 新增 ValueRow (值行) 和 GetPreset()
 *   - 图标垂直居中 (旧版所有图标偏上约一成); 行 / 卡片 / Tab 栏的版式重新对齐; 换页有淡入过渡
 *   - 平面回退 (Low / Vulkan) 的指示器、开关、按钮颜色跟主题走 (旧版写死成紫色)
 *
 * 依赖: Dear ImGui, OpenGL ES 3, C++17.  只需要编译 ytbl/ytbl.cpp 和 LiquidIsland/liquid_island.cpp
 *
 * 每帧调用顺序:
 *   li::NewFrame();                      // ImGui::NewFrame() 之前
 *   ImGui::NewFrame();
 *   ImGui::Begin(全屏透明窗口);
 *   if (li::BeginIsland("main", tabs, N)) {
 *       li::Layout L = li::ContentLayout();
 *       switch (li::GetIsland().tab) { ... 用 li::Card / ToggleRow / SliderRow ... }
 *   }
 *   li::EndIsland();
 *   ImGui::End();
 */
#pragma once

#include "ytbl/ytbl.h"
#include <imgui.h>
#include <imgui_internal.h>

namespace li {

enum class Quality { High = 0, Medium = 1, Low = 2 };

// ---------------------------------------------------------------------------
// 主题. 下面这些初值是 "紫" 的那一套; 套件第一次被用到时会自动套上冰川预设 (Preset::Glacier),
// 所以不调任何预设时看到的是冰川. ApplyPreset / ApplyAccent / 直接改 GetTheme() 随时可以, Init() 前后都行
// ---------------------------------------------------------------------------
struct Theme {
    // 强调色
    ImU32 accent      = IM_COL32(139, 92, 246, 255);
    ImU32 accentDeep  = IM_COL32( 88, 50, 180, 255);
    ImU32 accentSoft  = IM_COL32(180, 148, 255, 255);
    // 玻璃身后的 "极光" 光斑 (被玻璃折射 / 模糊, 是液态感的来源)
    ImU32 aurora0     = IM_COL32(139, 92, 246, 255);
    ImU32 aurora1     = IM_COL32( 70, 130, 255, 255);
    ImU32 aurora2     = IM_COL32(236, 72, 153, 255);
    float auroraAlpha = 0.60f;
    float auroraSpeed = 0.35f;
    // 文字
    ImU32 textPrimary   = IM_COL32(235, 228, 255, 255);
    ImU32 textSecondary = IM_COL32(150, 143, 182, 255);
    ImU32 textMuted     = IM_COL32(124, 118, 156, 255);
    ImU32 green   = IM_COL32( 52, 199,  89, 255);
    ImU32 red     = IM_COL32(255,  69,  58, 255);
    ImU32 orange  = IM_COL32(255, 159,  10, 255);
    ImU32 divider = IM_COL32(255, 255, 255,  18);
    // 玻璃: 收起的岛
    ImVec4 islandFallback = ImVec4(0.03f, 0.03f, 0.05f, 0.94f);   // 捕获区透明处的底色
    ImVec4 islandSurface  = ImVec4(0.07f, 0.05f, 0.12f, 0.30f);   // 表面着色
    float  islandBlurDp = 6.0f, islandLensHeightDp = 14.0f, islandLensAmountDp = 18.0f;
    float  islandDispersion = 0.60f;
    // 玻璃: 展开的面板
    ImVec4 panelFallback = ImVec4(0.03f, 0.03f, 0.05f, 0.84f);
    ImVec4 panelSurface  = ImVec4(0.07f, 0.05f, 0.12f, 0.40f);
    float  panelBlurDp = 12.0f, panelLensHeightDp = 30.0f, panelLensAmountDp = 30.0f;
    float  panelDispersion = 0.0f;      // 大面板关掉色散: 63 次采样/像素 -> 9 次
    float  panelShadowAlpha = 0.35f;    // 面板外阴影 (压暗游戏画面)
    // 玻璃: 卡片 / 行
    ImVec4 cardFallback = ImVec4(0.06f, 0.05f, 0.10f, 0.50f);
    ImVec4 cardSurface  = ImVec4(0.12f, 0.09f, 0.20f, 0.30f);
    float  cardBlurDp = 6.0f, cardLensHeightDp = 10.0f, cardLensAmountDp = 12.0f;
    float  cardDispersion = 0.35f;
    float  cardEdgeAlpha = 0.90f;       // 卡片 / 行 (GlassRect) 的边缘高光强度; 调低 = 描边更柔和
    // Tab 栏
    ImU32 tabBarTint   = IM_COL32(  6,   5,  12, 120);
    ImU32 tabIconOn    = IM_COL32(218, 188, 255, 255);
    ImU32 tabIconOff   = IM_COL32(105, 100, 140, 210);
    // 平面回退 (Low / Vulkan)
    ImU32 flatIsland = IM_COL32( 10, 10, 16, 250);
    ImU32 flatPanel  = IM_COL32( 13, 12, 20, 248);
    ImU32 flatCard   = IM_COL32( 20, 17, 34, 215);
    ImU32 flatBorder = IM_COL32(255, 255, 255, 20);
    // ytbl 组件强调色 (0xAARRGGBB)
    int toggleAccentArgb = 0xFF8B5CF6;
    int sliderAccentArgb = 0xFF8B5CF6;
    int trackArgb        = 0x80787880;   // 开关 (关) 和滑块 (没填满的那段) 的轨道, 带透明度
    // 按钮文字: 0 = 自动 (浅色按钮深字 / 深色按钮白字)
    ImU32 buttonText = 0;
    // 文字投影 (浅色玻璃上提升可读性): 0 = 无
    float textShadowAlpha = 0.0f;
    // 面板背景图 (水印): 见 SetBackgroundImage
    float bgImageAlpha = 0.12f;
    ImU32 bgImageTint  = 0;      // 0 = 自动 (深色玻璃上白, 白透明玻璃上深色)
    float bgImageScale = 0.9f;   // 相对面板短边
};

// 面板背景图: 传入已上传到 GPU 的纹理 (白色笔画 + alpha 的图最合适, 会用 bgImageTint 染色).
// 画在面板玻璃之上、内容之下, 随面板展开淡入. tex = 0 关闭.
void SetBackgroundImage(ImTextureID tex, int widthPx, int heightPx);

// 主题预设: 改强调色 / 极光 / 指示器颜色; Clear 额外把岛/面板/卡片改成透明清玻璃
// (低底色 + 淡白表面), 其它预设恢复深色磨砂. 模糊/折射/色散参数不动.
// Glacier (冰川): 墨蓝玻璃 + 薄荷青强调色 + 青 / 蓝 / 靛 的低饱和极光, 文字换成冷白
enum class Preset { Purple = 0, Blue, Green, Red, Orange, Mono, Clear, Glacier, Count_ };
void ApplyPreset(Preset p);                 // 作用于 GetTheme()
void ApplyAccent(ImU32 accent);             // 用任意一个主色自动推导整套 (深/浅/极光/开关)
Preset GetPreset();                         // 最近一次 ApplyPreset 的预设 (没调过 = 默认的 Glacier)
const char* PresetName(Preset p);           // 预设的名字, 给 UI 用: 中文 ("冰川" / "紫" ...) 或英文 ("Glacier" / "Purple" ...), 跟着 SetLanguage

// 套件自带文字的语言: 岛上的 "菜单" / "关闭" (Menu / Close)、默认标题 "液态灵动岛" (Liquid Island)、
// PresetName() 返回的预设名. 默认中文, 随时可以切. 自己用 SetTitle / SetCollapsedLabel 设过的文字不受影响
enum class Lang { Chinese = 0, English };
void SetLanguage(Lang lang);
Lang GetLanguage();

// ---------------------------------------------------------------------------
// 尺寸 / 行为配置.  "pt" = 设计单位, 1pt = 屏幕短边 / designShortSide 像素
// ---------------------------------------------------------------------------
// 开合动画: 点岛 -> 面板从岛里长出来, 落到屏幕中央; 再点岛 -> 缩回岛里.
// floatingFromIsland = false 换成旧版动画 (面板在屏幕中央原地缩放 + 淡入淡出).
struct Config {
    float designShortSide   = 1264.0f;  // 一加 Ace 5 Pro 短边
    float ytblDensityMul    = 2.0f;     // ytbl::Dp(1) = pt * 这个值
    float collapsedWidthPt  = 260.0f;
    float collapsedHeightPt = 99.0f;
    float notchCenterYRatio = 0.034f;   // 挖孔中心 y / 屏高
    float expandedWidthPt   = 1400.0f;
    float expandedHeightPt  = 1000.0f;
    float expandedCornerPt  = 36.0f;
    float screenMarginPt    = 16.0f;
    float tabBarWidthRatio  = 0.092f;
    bool  closeOnTapOutside = false;    // true = 点面板外也收回 (默认只靠点岛切换)
    bool  showCloseButton   = false;    // true = 面板顶栏右上角显示 X
    bool  floatingFromIsland = true;    // 开合动画: true = 从岛里展开 / 收回岛里; false = 原地缩放淡入 (旧版)
    bool  panelBelowIsland  = false;    // true = 面板落在岛正下方 (不在屏幕中央); 桌面上不挡画面中心
    bool  enableGlass       = true;     // false = 不初始化 GL 玻璃 (Vulkan 后端时设 false). 只在 Init() 时读
    Quality quality         = Quality::High;
    // 形变弹簧 (阻尼比 < 1 会轻微过冲, 就是 "液态" 的弹性)
    float openDamping = 0.80f, openStiffness = 230.0f;
    float tabDamping  = 0.78f, tabStiffness  = 360.0f;   // Tab 指示器 (滑动途中顺着方向略微拉长)
};

// Tab 竖着排在面板左边, 放不下的不画也点不到: 默认尺寸 (面板高 1000pt) 最多 6 个, 要更多就调高 expandedHeightPt
// 或调小 tabBarWidthRatio. BeginIsland 最多接受 12 个
struct TabDesc {
    const char* icon;    // FontAwesome 图标 (ICON_FA_xxx)
    const char* title;   // 页标题
};

// 只读状态快照
struct IslandState {
    bool   open = false;
    float  progress = 0.0f;       // 0 收起 .. 1 展开 (弹簧, 可能略微过冲)
    float  contentAlpha = 0.0f;   // 面板内容透明度
    int    tab = 0;
    ImRect rect;                  // 面板矩形 (像素; 开合动画途中 = 当前插值到的玻璃体)
    ImRect panelTarget;           // 面板完全展开时的矩形 (像素), 不随动画变
    ImRect islandBase;            // 岛的静止矩形 (像素), 不含按下时的缩放
    ImRect island;                // 岛矩形 (像素)
    ImRect content;               // 内容区矩形 (像素)
    float  pt = 1.0f;
};

// ---------------------------------------------------------------------------
// 生命周期
// ---------------------------------------------------------------------------
// 图形上下文 (GL 上下文 / D3D11 设备) + ImGui 上下文 + 字体 就绪后调用. 可重复调用 (Surface 重建后再调一次).
// gfxDevice: Direct3D 11 后端传 ID3D11Device*; GLES 后端不用传.
// 返回 false = 液态玻璃着色器编译失败 / 没有可用的后端, 套件自动退化为平面绘制.
// Surface 重建 (Shutdown -> 新上下文 -> Init) 之后, 旧上下文里的字体和纹理都没了:
// 除了 Init, 用过 SetLabelFont / SetBackgroundImage 的话也要重新调一次 (Shutdown 会把它们清掉).
// 主题、Config、当前 Tab、开合状态不受影响.
bool  Init(float screenW, float screenH, ImFont* textFont, ImFont* iconFont, void* gfxDevice = nullptr);
void  Shutdown();              // GL 上下文销毁 *之前* 调用
void  ShutdownLostContext();   // GL 上下文已经没了才调 (只重置状态)
bool  IsGlassAvailable();
void  SetScreen(float screenW, float screenH);   // 旋转 / 尺寸变化时
void  SetFonts(ImFont* textFont, ImFont* iconFont);
// 可选: 行 / 卡片上的 "标签" 文字单独用一个字体 (比如常规字重), 标题 / 数值 / 按钮仍用 textFont.
// 两种字重拉开主次. 传 nullptr = 标签也用 textFont (旧行为)
void  SetLabelFont(ImFont* labelFont);
Theme&  GetTheme();
Config& GetConfig();
float Pt(float v);             // 设计单位 -> 像素
float Dp(float v);             // = ytbl::Dp

// ---------------------------------------------------------------------------
// 每帧
// ---------------------------------------------------------------------------
void NewFrame();               // ImGui::NewFrame() 之前调用一次

// 在全屏透明 ImGui 窗口内调用. 返回 true = 面板内容可见, 可以画内容区组件
bool BeginIsland(const char* id, const TabDesc* tabs, int tabCount);
void EndIsland();

const IslandState& GetIsland();
void SetOpen(bool open);
void Toggle();
void SetTab(int index);
// 下面两个只保存指针, 不拷贝字符串: 传字符串常量, 或者保证它活得比套件久
void SetCollapsedLabel(const char* label, const char* openLabel = nullptr);   // 岛中间的文字: 面板收起时 / 展开时 (openLabel 不传 = 套件自带的 "关闭" / "Close")
void SetTitle(const char* title);            // 展开后标题 (不调 = 套件自带的 "液态灵动岛" / "Liquid Island")
void SetStatusDot(ImU32 color);              // 左侧呼吸点颜色
// 岛上左右两个计数 (例: 左 己方剩余 绿, 右 敌方剩余 红). ally < 0 = 关闭, 恢复 呼吸点 + 菜单图标
void SetIslandCounters(int ally, int enemy,
                       ImU32 allyColor = IM_COL32(52, 199, 89, 255),
                       ImU32 enemyColor = IM_COL32(255, 69, 58, 255));

// ---------------------------------------------------------------------------
// 内容区布局 (单位 pt)
// 注意: Layout 不裁剪也不滚动. 一页放不下时, 多出来的行会画到面板外面, 而且照样能点;
// 用 L.Remaining() 判断, 放不下就分页 / 减小行高.
// ---------------------------------------------------------------------------
struct Layout {
    ImRect area;      // 可用区域 (像素)
    float  y;         // 当前游标 (像素)
    float  gapPt;     // 行间距

    ImRect Row(float heightPt);                       // 取一整行
    void   Space(float heightPt);                     // 空行
    // n 个等宽格子, cols 列, 每格高 heightPt; out 至少 n 个
    void   Grid(int cols, float heightPt, float colGapPt, ImRect* out, int n);
    float  Remaining() const { return area.Max.y - y; }
};
Layout ContentLayout(float padPt = 18.0f);   // 基于当前内容区

// ---------------------------------------------------------------------------
// 内容区组件 (BeginIsland/EndIsland 之间调用; 自动乘以内容透明度)
// ---------------------------------------------------------------------------
void PageTitle(Layout& L, const char* title);                 // 页标题 + 分割线
void Card(const char* id, const ImRect& r, const char* icon,
          const char* label, const char* value, ImU32 valueColor);
bool ToggleRow(const char* id, const ImRect& r, const char* icon,
               const char* label, bool* value);               // 返回 true = 本帧翻转
// 值行: 左边图标 + 标签, 右边当前值 + 小箭头, 整行可点 (设置页里 "点一下换下一档" 的那种行).
// 返回 true = 本帧被点击 (松手且仍在行上); 换成哪个值、显示什么文字由调用方决定
bool ValueRow(const char* id, const ImRect& r, const char* icon,
              const char* label, const char* value);
bool SliderRow(const char* id, const ImRect& r, const char* icon,
               const char* label, float* value, float vmin, float vmax,
               const char* fmt = "%.0f");                     // 返回 true = 本帧变化
// 分段选择 (点选 + 拖动): 上面一行标签, 下面圆角玻璃轨道里 count 个等宽选项, 玻璃指示器弹簧滑到当前项.
// 点任意一项直接选中; 按住横向拖动时指示器跟手 (像滑块), 松手吸附到最近一项. count <= 8, 行高建议 ~132pt.
// *value 被外部改了 (快捷键等) 指示器也会滑过去. 返回 true = 本帧值变化
bool SegmentedRow(const char* id, const ImRect& r, const char* icon, const char* label,
                  const char* const* options, int count, int* value);
bool Button(const char* id, const ImRect& r, const char* label, ImU32 tint = 0);
void Placeholder(const ImRect& r, const char* text);
void Divider(Layout& L);

// 通用: 在任意位置画一块玻璃 (无 GLES 时自动平面回退)
//   capture=false: 不捕获帧缓冲, 只用 fallback 底色 + 高光/内阴影 (零开销的 "廉价玻璃")
void GlassRect(ImDrawList* dl, const ImRect& r, float cornerPx,
               const ImVec4& fallback, const ImVec4& surface,
               float blurDp, float lensHeightDp, float lensAmountDp,
               float dispersion, float alpha, bool withAurora = false, bool capture = true);

// 文字 / 图标工具 (字号: 像素)
ImU32 WithAlpha(ImU32 col, float a);
void  Text(ImDrawList* dl, float sizePx, const ImVec2& pos, ImU32 col, const char* text);
void  TextCentered(ImDrawList* dl, float sizePx, const ImVec2& center, ImU32 col, const char* text);
void  TextRight(ImDrawList* dl, float sizePx, const ImVec2& rightCenter, ImU32 col, const char* text);
void  Icon(ImDrawList* dl, const char* icon, const ImVec2& center, float sizePx, ImU32 col);

}
