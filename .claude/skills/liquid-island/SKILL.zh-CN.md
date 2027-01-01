[English](SKILL.md) | **简体中文**

> 这是 `SKILL.md` 的中文版, 给人看的, 两份内容一样。Claude Code 加载的是 `SKILL.md`。

# 接入 LiquidIsland

LiquidIsland 是画在 Dear ImGui 上的一套菜单: 屏幕顶部一个常驻的玻璃"岛", 点一下面板从岛里展开。
接口只有一个头文件 `jni/include/LiquidIsland/liquid_island.h` (namespace `li`), 动手之前先把它读一遍,
那里的注释是最准的; 这份文档只讲顺序和容易错的地方。

两份可以照抄的完整例子:

- Windows / Direct3D 11: `windows/main.cpp`, 按注释里的 `[1]` .. `[5]` 找
- Android / OpenGL ES 3: `jni/src/Android_draw/draw_Gui.cpp` (界面) 和 `jni/src/main.cpp` (主循环)

## 第一步: 认清后端, 加对文件

| 用户的工程 | 要编译进去的 | 不要加的 |
|---|---|---|
| OpenGL ES 3 (Android) | `jni/src/LiquidIsland/liquid_island.cpp` + `jni/src/ytbl/ytbl.cpp` | `windows/ytbl_dx11.cpp` |
| Direct3D 11 (Windows) | `jni/src/LiquidIsland/liquid_island.cpp` + `windows/ytbl_dx11.cpp` (它要 `windows/ytbl_shaders_hlsl.h`) | `jni/src/ytbl/ytbl.cpp` |
| 别的 (Vulkan / D3D12 / 桌面 OpenGL ...) | 没有玻璃后端。只能 `li::GetConfig().enableGlass = false` 走平面绘制, 而且仍要编一份 ytbl 才能链接 | — |

两份 ytbl 实现的是同一个头文件, **同时加进去会重复定义**。别的后端先跟用户说清楚"只有平面效果", 别自己去写新后端。

- 包含目录: `jni/include` (套件用 `"LiquidIsland/liquid_island.h"`、`"ytbl/ytbl.h"` 这样的相对路径), 再加用户工程自己的 ImGui 目录 (要能找到 `<imgui.h>`、`<imgui_internal.h>`; D3D11 还要 `<imgui_impl_dx11.h>`)。
- C++17。Android 链接 `-lGLESv3 -llog`; Windows 链接 `d3d11.lib d3dcompiler.lib`。
- ImGui 版本: D3D11 后端用到 `ImGui_ImplDX11_RenderState`, 要 1.91.4 以上, 实际跑过的是 1.92.1。Android 这边跑过的是仓库带的 1.92.0 WIP (动态字体之前的版本)。别的版本没试过, 编不过先看是不是这里。
- 用用户工程自己的 ImGui, 不要把 `windows/imgui` 或 `jni/include/ImGui` 再拷一份进去。

## 第二步: 字体

`li::Init` 要两个 `ImFont*`: 文字字体和图标字体。Tab 和行上的图标是 FontAwesome 的 `ICON_FA_xxx`
(宏在 `jni/include/ImGui/My_font/gui_icon.h`, 字体数据在同目录的 `fontawesome-solid.h`)。

最省事的做法是把 FontAwesome 用 `MergeMode` 合并进文字字体, 两个参数传同一个指针:

```cpp
ImFont* textFont = io.Fonts->AddFontFromFileTTF(中文字体路径, 32.0f /* 1.92 之前还要传汉字的字形范围 */);
static const ImWchar faRange[] = { 0xE000, 0xF8FF, 0 };
ImFontConfig ic; ic.MergeMode = true; ic.PixelSnapH = true;
io.Fonts->AddFontFromMemoryCompressedTTF(font_awesome_solid_compressed_data,
                                         (int)font_awesome_solid_compressed_size, 32.0f, &ic, faRange);
```

- 标签是中文时, 1.92 之前的 ImGui 必须在加载字体时给汉字的字形范围, 否则全是 `?`。1.92 起按需烘焙, 不用管。
- 套件按像素字号画字。旧版 ImGui 的字体是按一个固定字号烘的, 烘得太小放大后会糊 (仓库的安卓演示烘的是 40 像素)。
- 图标显示成方块 / 问号 = FontAwesome 没合并进来, 或者合并时字形范围没包含 `0xE000..0xF8FF`。

## 第三步: 初始化和每帧的顺序

```cpp
#include "LiquidIsland/liquid_island.h"

// 图形上下文 + ImGui 上下文 + 字体都就绪之后, 一次
li::Init(screenW, screenH, textFont, iconFont);                  // GLES
li::Init(screenW, screenH, textFont, iconFont, d3d11Device);     // D3D11: 多传 ID3D11Device*
// li::SetLanguage(li::Lang::English);                           // 套件自带的文字默认中文, 要英文调这个 (见 "岛上的文字和程序控制")

// 每一帧
li::NewFrame();                       // 必须在 ImGui::NewFrame() 之前
ImGui::NewFrame();

ImGui::SetNextWindowPos(ImVec2(0, 0));
ImGui::SetNextWindowSize(ImVec2(screenW, screenH));
ImGui::SetNextWindowBgAlpha(0.0f);
ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
ImGui::Begin("##ui", nullptr,
             ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove |
             ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoBackground);

static const li::TabDesc tabs[] = { { ICON_FA_HOUSE, "主页" }, { ICON_FA_GEAR, "设置" } };
if (li::BeginIsland("main", tabs, 2)) {          // true = 面板内容可见
    li::Layout L = li::ContentLayout();
    li::PageTitle(L, tabs[li::GetIsland().tab].title);
    switch (li::GetIsland().tab) {
        case 0: /* 这一页的行 */ break;
        case 1: /* ... */ break;
    }
}
li::EndIsland();                                  // 不管 BeginIsland 返回什么都要调

ImGui::End();
ImGui::PopStyleVar(2);
ImGui::Render();
// 然后是后端自己的 RenderDrawData

// 窗口 / 屏幕尺寸变了
li::SetScreen(newW, newH);

// 退出, 图形上下文 / 设备还在的时候
li::Shutdown();
```

`li::Init` 返回 false 不是错误: 表示玻璃用不了 (着色器编译失败 / 没有可用后端), 套件自动改成平面绘制, 后面的调用照常。

## 写页面

所有尺寸的单位是 pt: `1pt = 屏幕短边 / Config::designShortSide (默认 1264) 像素`, 是按手机稿定的。

```cpp
li::Layout L = li::ContentLayout();
li::ToggleRow   ("box",  L.Row(92),  ICON_FA_EYE,     "方框", &showBox);
li::SliderRow   ("lw",   L.Row(92),  ICON_FA_SLIDERS, "线宽", &lineWidth, 1.0f, 6.0f, "%.1f");
static const char* opts[] = { "低", "中", "高" };
li::SegmentedRow("q",    L.Row(132), ICON_FA_IMAGE,   "质量", opts, 3, &quality);      // 行高 132, 最多 8 项
if (li::ValueRow("theme", L.Row(92), ICON_FA_PALETTE, "主题", li::PresetName(li::GetPreset())))
    li::ApplyPreset((li::Preset)(((int)li::GetPreset() + 1) % (int)li::Preset::Count_));
ImRect c[2];
L.Grid(2, 80, 12, c, 2);
if (li::Button("ok", c[0], "确定")) { /* 松手且还在按钮上才触发 */ }
```

- 常用行高: 开关 / 滑块 / 值行 92, 分段选择 132, 按钮 80, 状态卡片 150 (`L.Grid(2, 150, 12, cells, n)` + `li::Card`)。
- 每个组件的 `id` 在同一页里要唯一。
- **`Layout` 不裁剪也不滚动**: 一页放不下的行会画到面板外面, 而且照样能点。加行之前用 `L.Remaining()` 算一下, 放不下就分到另一个 Tab。
- Tab 竖着排, 默认尺寸最多显示 6 个; 再多就调高 `expandedHeightPt` 或调小 `tabBarWidthRatio`。
- 主题: `li::ApplyPreset(li::Preset::Glacier)` (默认) / `li::ApplyAccent(任意主色)` / 直接改 `li::GetTheme()` 里的项。`ApplyPreset` 会把大部分颜色重置, 自己改的项要放在它之后。
- 尺寸和行为在 `li::GetConfig()` 里, 运行时改, 下一帧生效。只有 `enableGlass` 是 `Init` 时读的。

## 岛上的文字和程序控制

```cpp
li::SetLanguage(li::Lang::English);              // 套件自带文字 (见下) 的语言; 默认中文, 随时可以切
li::SetTitle("我的菜单");                        // 面板展开后的标题; 套件自带的是 "液态灵动岛" / "Liquid Island"
li::SetCollapsedLabel("工具", "收起");            // 岛中间的文字: 收起时 / 展开时; 套件自带的是 "菜单" / "关闭" (Menu / Close)
li::SetStatusDot(IM_COL32(52, 199, 89, 255));    // 岛左边呼吸点的颜色
li::SetIslandCounters(4, 20);                    // 岛上左右两个计数; 第一个参数 < 0 = 关掉, 岛恢复平时的样子
li::SetOpen(true);  li::Toggle();  li::SetTab(1);       // 程序开合 / 换页 (比如绑快捷键)
const li::IslandState& st = li::GetIsland();     // 只读: open / progress / tab / rect (面板) / island (岛) / content (内容区)
```

- `SetTitle` / `SetCollapsedLabel` 只存指针, 不拷贝字符串: 传字符串常量, 或者保证那块内存一直有效。
- **套件自带的文字默认是中文, 要英文调 `li::SetLanguage(li::Lang::English)`**。管的是岛上的 "菜单" / "关闭" (Menu / Close)、默认标题 "液态灵动岛" (Liquid Island)、`li::PresetName()` 返回的主题名 ("冰川" / "Glacier" ...)。要别的语言: 标题和岛上文字用上面两个调用自己设, 主题名自己按 `li::Preset` 写一张表。
- 套件只管它自带的文字。Tab 标题和行标签是你自己的: 两个演示都是每个标签写中英两份, 用一个小函数 `TR(zh, en)` 按当前语言取 (`windows/main.cpp`、`jni/src/Android_draw/draw_Gui.cpp`), 启动参数 `--lang zh|en`。
- 英文不需要另外的字体: 拉丁字母就出自传给 `li::Init` 的那个文字字体。Windows 示例在英文界面下把 Segoe UI 排在前面, 微软雅黑合并在后面兜底汉字。

## 各后端要注意的

**Direct3D 11**

- 玻璃折射的是同一帧里**先**画进当前渲染目标的东西: 先画自己的场景, 再 `ImGui_ImplDX11_RenderDrawData`。
- 桌面上默认尺寸偏大 (按手机稿算的)。盖在大画面上时把 `designShortSide` 调大 (2528 时 1080p 下岛约 111×42), 并且 `panelBelowIsland = true` 让面板贴在岛下面、不占画面中央; `notchCenterYRatio` 控制岛离顶边多远 (示例用 0.06)。
- 设备丢失重建: 旧设备还在时 `li::Shutdown()`, 新设备好了再 `li::Init(..., 新设备)`。

**OpenGL ES 3 (Android)**

- Surface / GL 上下文重建: 上下文还在就先 `li::Shutdown()`, 已经没了就用 `li::ShutdownLostContext()`; 新上下文好了再 `li::Init`。用过 `SetLabelFont` / `SetBackgroundImage` 的话也要重新调一次 (字体和纹理都跟着旧上下文没了)。主题、Config、当前 Tab、开合状态不受影响。
- 透明悬浮窗里, 玻璃只能折射 ImGui 自己同一帧画在它身后的东西 (套件画的极光光斑), 折射不到别的 Surface 上的画面。面板"透"出底下的内容靠的是 `panelFallback.w` / `panelSurface.w` 留下的透明度。
- 用仓库自带的触摸层 (`TouchHelperA`) 时, 主循环里 `Touch::PumpImGui()` 要在 `ImGui::NewFrame()` 之前。想让点菜单不点到底下: `li::EndIsland()` 之后把 `li::GetIsland().island` 和 `.rect` 交给 `Touch::SetUiRects`, 再 `Touch::SetPassThrough(false)`; 写法在 `draw_Gui.cpp` 末尾。用户有自己的输入层时不需要这两步。

## 出了问题先看这几处

| 现象 | 多半是 |
|---|---|
| 链接时一堆 `ytbl::` 重复定义 | 两份 ytbl 后端都加进工程了 |
| 链接时 `ytbl::` 找不到 | 一份都没加, 或者加错了后端 |
| 面板是平的, 没有折射 | `quality` 设成了 `Low`; 或者 `li::IsGlassAvailable()` 为 false: D3D11 没传设备指针 / 着色器编译失败 / `enableGlass` 关了 |
| 图标是方块 | FontAwesome 没合并进字体 (见 "字体") |
| 中文是 `?` | 旧版 ImGui 加载字体时没给汉字范围 |
| 英文界面里岛上 / 标题 / 主题名还是中文 (或者是 `?`) | 套件自带的文字默认中文: 调 `li::SetLanguage(li::Lang::English)` (见 "岛上的文字和程序控制") |
| 岛和面板大得离谱 / 小得看不清 | `designShortSide` 没按目标屏幕调 |
| 跑几帧之后玻璃全没了, 主页写着 `已丢弃` | `li::NewFrame()` 没有每帧调 (它负责清空玻璃任务池) |
| 最下面几行跑到面板外面 | 一页放多了, `Layout` 不滚动 |
| 每帧都调了 `li::NewFrame()` 还是有玻璃没画出来 | 一帧里玻璃块超过任务池 (128, `ytbl::GetDroppedGlassJobs()` 不为 0): 少画几块, 或调大 ytbl 后端源文件里的 `kMaxGlassJobs` |

## 做完之后

编译一遍, 并告诉用户哪些是跑过的、哪些只是编译通过。手感 (点按、拖动、开合) 只有上手才知道, 别替用户下结论。
