# 液态灵动岛 UI 开发套件

**给 Dear ImGui 用的液态玻璃 (ytbl) + 灵动岛菜单套件**。同一份代码, 两个后端:

- **Android**: OpenGL ES 3, native-surface 悬浮窗 (`jni/`)
- **Windows**: Direct3D 11 (`windows/`, 带一个能直接编译运行的示例)

![预览](docs/preview.webp)

*上面这段是 Windows 示例的自动演示 (`--tour`) 直接录下来的。*

- 顶部挖孔处一个常驻的胶囊玻璃"岛", 点一下 → 面板从岛里长出来、落到屏幕中央, 再点岛 → 面板缩回岛里 (`Config::floatingFromIsland = false` 换回旧的原地缩放 + 淡入)
- 面板可挂一张背景水印图 (`SetBackgroundImage`, 演示里是 SCP 基金会 logo, 随主题染色; 演示默认不显示, 启动加 `--logo`)
- 面板左侧竖排图标 Tab, 玻璃指示器弹簧滑动; 右侧内容区
- 内容区组件: 玻璃卡片 / 开关行 / 值行 / 滑块行 / 按钮 / 占位
- 玻璃身后有一层缓慢漂移的"极光"光斑, 被玻璃折射 + 模糊 + 色散, 这就是液态感的来源
- 三档质量, Vulkan 后端自动退化成平面绘制 (不会空白)

```
LiquidIsland/
├── build.bat                     一键编译 (中文路径下 ndk-build 需要走 junction, 脚本已处理)
├── LICENSE                       MIT (只管套件自己写的部分, 第三方内容见 "授权")
├── libs/arm64-v8a/LiquidIsland   编译产物 (build.bat 生成, 不进仓库)
├── docs/preview.webp             上面那段预览
├── .claude/skills/liquid-island/ 给 Claude Code 用的接入 skill (见 "让 AI 帮你接入")
├── windows/                      Windows: Win32 + Direct3D 11 (见 "Windows" 一节)
│   ├── main.cpp                  ★ 最小接入示例, 按注释里 [1]..[5] 的标记看
│   ├── ytbl_dx11.cpp             液态玻璃的 D3D11 后端 (着色器在 ytbl_shaders_hlsl.h)
│   ├── build.bat                 用 MSVC 编译
│   └── imgui/                    Dear ImGui 1.92.1, 只给这个示例用
└── jni/                          Android (套件接口和 liquid_island.cpp 两个平台共用, 也在这里面)
    ├── Android.mk / Application.mk
    ├── include/ytbl/             液态玻璃库 (修订版, 见下)
    ├── src/ytbl/ytbl.cpp
    ├── include/LiquidIsland/liquid_island.h   ★ 套件接口 (namespace li)
    ├── src/LiquidIsland/liquid_island.cpp
    ├── include/Android_touch/TouchPointer.h   多指 -> ImGui 单指针 (新增)
    ├── src/Android_draw/draw_Gui.cpp          ★ 演示: 5 个 Tab, 照着改成你自己的功能
    ├── src/main.cpp                           固定 OpenGL ES 3 (玻璃需要捕获帧缓冲)
    └── ... (灵动岛工程原有的 native_surface / touch / 字体 / ImGui 1.92.0 WIP)
```

带着的 ImGui 是 1.92.0 WIP 里动态字体图集**之前**的版本: 字要在启动时一次烘好 (所以才有下面 `--glyphs` 和 "内存" 一节那些事)。

## 编译 / 运行 (Android)

```bat
build.bat
```

产物 `libs\arm64-v8a\LiquidIsland`, 和原灵动岛工程一样 push 到手机后 root 运行:

```bash
adb push libs/arm64-v8a/LiquidIsland /data/local/tmp/ && adb shell "chmod 755 /data/local/tmp/LiquidIsland && su -c /data/local/tmp/LiquidIsland"
```

启动参数 (调主题不用改代码):

```bash
su -c "/data/local/tmp/LiquidIsland --preset clear --accent 8AC8FF --quality 0 --tab 0 --open"
#   --preset  purple|blue|green|red|orange|mono|clear|glacier
#   --accent  RRGGBB 任意主色, 自动推导深/浅/极光/开关色
#   --quality 0 高 | 1 中 | 2 低
#   --tab N   初始 Tab;  --open 启动即展开
#   --logo    面板显示 SCP 水印 (默认不显示)
#   --fps N   帧率上限 0|30|60|90|120 (0 = 跟随屏幕; 不写 = 用保存过的配置, 没保存过就跟随屏幕); 设置页里也能切
#   --glyphs  full|std|common  字体烘焙的汉字范围: 全部 2 万多字 | 通用规范 7832 字 (默认) | 2500 常用字
#   --font    embedded|system|both  内嵌的 OPPO Sans 粗体 (默认) | 手机 /system/fonts 里的 Noto Sans CJK 常规体 | 两种都用
```

> 直接在中文路径下跑 `ndk-build` 会报 `unable to open output file ... obj/...`, 这是 make 在 Windows 上处理中文路径的问题, `build.bat` 通过 `mklink /J C:\ndk_out\liquid_island_kit` 绕过。

## Windows (Direct3D 11)

`windows/` 是一个能直接跑的示例: Win32 窗口 + D3D11 + Dear ImGui, 岛和面板画在一块会动的背景上。

```bat
windows\build.bat
windows\build\LiquidIslandDemo.exe
```

要装了 "使用 C++ 的桌面开发" 的 Visual Studio。鼠标点岛开合; 启动加 `--tour` 自动演示 (开合 / 换页 / 换主题, 12 秒一轮)。

接到自己的 D3D11 + ImGui 工程里:

1. 把 `jni/src/LiquidIsland/liquid_island.cpp`、`windows/ytbl_dx11.cpp`、`windows/ytbl_shaders_hlsl.h` 加进工程, 包含目录加上 `jni/include`。安卓那份 `jni/src/ytbl/ytbl.cpp` 是 GLES 后端, **不要**一起加。
2. 包含目录里要能找到你自己工程的 `imgui.h`、`imgui_internal.h`、`imgui_impl_dx11.h`。玻璃在绘制回调里用 `ImGui_ImplDX11_RenderState` 拿设备上下文, 这个结构是 ImGui 1.91.4 加的; 实际测过的只有示例带的 1.92.1。
3. 用 C++17 编译, 链接 `d3d11` 和 `d3dcompiler`。
4. 初始化时多传一个设备指针, 其余和下面 "接入" 一节一样:

```cpp
li::Init(width, height, textFont, iconFont, g_pd3dDevice);   // ID3D11Device*
```

和安卓版不一样的地方:

- 玻璃折射的是**同一帧里先画进渲染目标的内容**: 先画你自己的画面, 再 `ImGui_ImplDX11_RenderDrawData`。
- 尺寸按 "手机稿" 算 (1pt = 窗口短边 / `designShortSide`)。盖在大屏幕上嫌大就把 `designShortSide` 调大, 比如 2528 时 1080p 下岛约 111×42。
- `Config::panelBelowIsland = true` 让面板贴在岛下面, 不占画面中央。
- ImGui 1.92 起字形按需烘焙, 直接加载系统里的微软雅黑就行, 没有安卓版 `--glyphs` 和 "内存" 一节里那些事。
- 着色器在 `li::Init` 时用 `D3DCompile` 现编。编译失败时 `Init` 返回 false, 套件退化成平面绘制。

## 接入 (5 行)

```cpp
#include "LiquidIsland/liquid_island.h"

// 1. GL + ImGui + 字体就绪后 (Surface 重建后再调一次). Windows / D3D11: 末尾多传一个 ID3D11Device*
li::Init(screenW, screenH, zh_font, icon_font);

// 2. 每帧
li::NewFrame();                       // ImGui::NewFrame() 之前
Touch::PumpImGui();                   // 用本工程的 TouchHelperA 时: 触摸 -> ImGui 指针事件, 也在 NewFrame 之前
ImGui::NewFrame();
ImGui::Begin("##ui", ...全屏透明窗口...);
static const li::TabDesc tabs[] = { {ICON_FA_HOUSE,"主页"}, {ICON_FA_PEN,"绘制"}, {ICON_FA_CROSSHAIRS,"自瞄"}, {ICON_FA_GEAR,"设置"} };
if (li::BeginIsland("main", tabs, 4)) {          // true = 面板内容可见
    li::Layout L = li::ContentLayout();
    li::PageTitle(L, tabs[li::GetIsland().tab].title);
    switch (li::GetIsland().tab) {
        case 1:
            li::ToggleRow("box", L.Row(92), ICON_FA_EYE,     "方框", &espBox);
            li::SliderRow("lw",  L.Row(92), ICON_FA_SLIDERS, "线宽", &lineWidth, 1, 6, "%.1f");
            break;
    }
}
li::EndIsland();
// 可选: 想让 "点菜单不点到游戏", 把岛 (GetIsland().island) 和面板 (GetIsland().rect) 的矩形告诉触摸层,
// 完整写法见 draw_Gui.cpp 末尾. 不调用 = 所有手指都转发给游戏 (旧行为)
//   Touch::SetUiRects(rects, n);  Touch::SetPassThrough(false);
ImGui::End();

// 3. 退出 / Surface 重建前 (GL 上下文还在时)
li::Shutdown();
```

Tab 竖着排在面板左边, 放不下的不画也点不到: 默认尺寸下最多 6 个 (要更多就调高 `expandedHeightPt` 或调小 `tabBarWidthRatio`)。内容区的 `Layout` 不裁剪也不滚动, 一页放不下要自己分页 (`L.Remaining()`)。Surface 重建后除了 `Init`, 用过 `SetLabelFont` / `SetBackgroundImage` 的话也要重新调一次。

完整例子见 `jni/src/Android_draw/draw_Gui.cpp` 和 `jni/src/main.cpp`。

## 让 AI 帮你接入

仓库里带了一个 [Claude Code](https://claude.com/claude-code) 的 skill: `.claude/skills/liquid-island/SKILL.md`。里面是接入要做的事: 两个后端各加哪些文件、字体怎么合并图标、初始化和每帧的调用顺序、页面怎么排、出了问题先看哪里。

- 在这个仓库里用 Claude Code: 直接生效, 说 "照 Windows 示例加一页设置" 之类的就行。
- 接到你自己的工程里: 把 `.claude/skills/liquid-island` 整个文件夹拷到你工程的 `.claude/skills/` 下面 (或者拷到 `~/.claude/skills/` 对所有工程生效), 再把本仓库放到它读得到的地方, 然后说 "把 LiquidIsland 接进来"。

别的 AI 编程工具不认这个目录, 但那份 `SKILL.md` 就是一篇普通的 Markdown, 直接让它读也行。

## 接口速查 (`li::`)

| 函数 | 说明 |
|---|---|
| `Init(w, h, textFont, iconFont, gfxDevice = nullptr)` | 初始化; D3D11 后端要传 `ID3D11Device*`, GLES 后端不用传; 返回 false = 没有可用的后端 / 着色器失败, 自动平面回退 |
| `Shutdown()` / `ShutdownLostContext()` | 前者要在 GL 上下文 / D3D 设备销毁前; 后者用于上下文已经没了的情况 |
| `SetScreen(w, h)` | 旋转 / 分辨率变化 |
| `NewFrame()` | 每帧, `ImGui::NewFrame()` 之前 |
| `BeginIsland(id, tabs, n)` / `EndIsland()` | 岛 + 面板 + Tab 栏; 返回 true 才画内容 |
| `GetIsland()` | 只读状态: `open` `progress` `contentAlpha` `tab` `rect` (面板) `island` (岛) `content` (内容区) `pt` |
| `SetOpen(bool)` `Toggle()` `SetTab(i)` | 程序控制 |
| `SetTitle` `SetCollapsedLabel` `SetStatusDot` | 展开标题 / 收起时文字 / 呼吸点颜色 |
| `SetLabelFont(font)` | 可选: 行 / 卡片的标签文字单独用一个字体 (比如常规字重), 标题 / 数值 / 按钮仍用 `Init` 传的 `textFont`; 演示里启动加 `--font both` 时标签用系统字体常规体, 默认不设 |
| `SetIslandCounters(ally, enemy, allyColor, enemyColor)` | 岛上左右两个计数 (演示里的 4 / 20); `ally < 0` 关闭, 恢复 呼吸点 + 文字 + 菜单图标 |
| `SetBackgroundImage(tex, w, h)` | 面板背景水印图 (已上传的纹理); `tex = 0` 关闭 |
| `ContentLayout(padPt)` → `Layout` | `L.Row(hPt)` 取一行, `L.Grid(cols, hPt, gapPt, out, n)` 网格, `L.Space(hPt)` |
| `PageTitle(L, text)` `Divider(L)` | 标题 + 分割线 |
| `Card(id, rect, icon, label, value, color)` | 状态卡片 |
| `ToggleRow(id, rect, icon, label, bool*)` | 开关行 (整行任何位置点一下都翻转, 开关上横向拖动跟手); 返回 true = 本帧翻转 |
| `ValueRow(id, rect, icon, label, value)` | 值行: 左边图标 + 标签, 右边当前值 + 小箭头, 整行可点 (设置页里 "点一下换下一档" 的那种); 返回 true = 本帧被点 (松手时) |
| `SliderRow(id, rect, icon, label, float*, min, max, fmt)` | 滑块行; 返回 true = 本帧变化 |
| `SegmentedRow(id, rect, icon, label, options, count, int*)` | 分段选择: 上面一行标签, 下面一条玻璃轨道里 `count` 个等宽选项 (最多 8 个), 玻璃指示器用弹簧滑到当前项。点一项直接选中; 按住横着拖时指示器跟手, 松手吸附到最近一项。行高建议 132pt; 返回 true = 本帧值变化 |
| `Button(id, rect, label, tint)` | 按钮 (`High` 档是玻璃的, `Medium` / `Low` 是平面的); 返回 true = 点击 (松手且仍在按钮上) |
| `Placeholder(rect, text)` | 灰字占位 |
| `GlassRect(dl, rect, corner, fallback, surface, blur, lensH, lensA, dispersion, alpha, aurora, capture)` | 任意位置一块玻璃 |
| `Text / TextCentered / TextRight / Icon / WithAlpha` | 绘制小工具 |
| `Pt(v)` / `Dp(v)` | 设计单位 → 像素 (1pt = 屏幕短边/1264) / ytbl 的 dp |

## 主题

默认是冰川 (Glacier) 主题, 所有颜色在 `li::Theme` 里 (冰川是在套件第一次被用到时套上的, 所以下面这些调用放在 `li::Init()` 之前还是之后都行)。ytbl 库本身只有 `SetLightTheme(bool)` 明暗开关, 主题预设是套件这一层加的:

```cpp
li::ApplyPreset(li::Preset::Blue);          // 紫 / 蓝 / 绿 / 红 / 橙 / 黑白 / 白透明玻璃 / 冰川, 运行时随时切
li::ApplyAccent(IM_COL32(255, 105, 180, 255)); // 给一个主色, 自动推导 深/浅/极光三色/开关滑块色
li::GetTheme().aurora1 = IM_COL32(...);     // 或者直接改任何一项
```

演示的"设置"页有一行 "主题", 点一下换下一个预设。`ApplyPreset` 每次先把玻璃的底色 / 表面色、文字色、Tab 栏底色、轨道色、卡片描边、水印和极光的强度等恢复成深色磨砂的初值, 再换上该预设的强调色 / 极光 / 指示器 —— 这些项自己改过的话, 要在 `ApplyPreset` 之后再改一遍。玻璃物理参数 (模糊、折射、色散) 预设不动, 单独在 `Theme` 里调。`Clear` 预设额外把岛 / 面板换成接近 ytbl `DrawPanel` 的配方 (很淡的白底色 + 淡白表面), 卡片和行用强调色的淡色玻璃, 就是"白透明玻璃"。`Glacier` (冰川, 现在的默认主题) 是一整套冷色: 墨蓝玻璃 + 薄荷青强调色 + 青 / 蓝 / 靛的低饱和极光, 文字换成冷白; 面板更通透 (约 80% 不透明, 其它深色预设约 90%), 卡片描边更柔和 (`Theme::cardEdgeAlpha`)。想要原来的紫色: `li::ApplyPreset(li::Preset::Purple)`。

演示里的图标统一成实心: FontAwesome 三套字体合并时 solid 放最前 (旧顺序下 regular 里有的图标是线框、没有的是实心, 一页里两种风格混着)。

演示的第 5 个 Tab "液态玻璃组件" 把 `ytbl_api::DrawAll()` 一行式演示放进面板 (彩色条纹 + 折射面板 + 按钮 / 开关 / 滑块 / 底部标签 / 弹窗), 方便单独看每个玻璃组件。

## 调参数

全在 `li::GetTheme()` 和 `li::GetConfig()` 里, 运行时可改 (尺寸这类几何参数每帧重算, 改完下一帧生效, 不用再调 `SetScreen`):

- **颜色**: `accent` `accentDeep` `accentSoft` (默认是冰川的薄荷青), `aurora0/1/2` 三个光斑颜色, `auroraAlpha` `auroraSpeed`, 文字色, `toggleAccentArgb` `sliderAccentArgb` `trackArgb`
- **玻璃**: 岛 / 面板 / 卡片 各自的 `*Fallback` (捕获区透明处的底色, 悬浮窗必须有) `*Surface` (表面着色) `*BlurDp` `*LensHeightDp` `*LensAmountDp` `*Dispersion`
- **尺寸** (`Config`, 单位 pt): `collapsedWidthPt/HeightPt` 岛 260×99, `notchCenterYRatio` 挖孔中心, `expandedWidthPt/HeightPt` 面板 1400×1000, `expandedCornerPt` 36, `tabBarWidthRatio`
- **弹簧**: `openDamping/openStiffness` (0.80 / 230, 阻尼 < 1 会轻微过冲), `tabDamping/tabStiffness` (0.78 / 360)
- **行为**: `closeOnTapOutside`, `showCloseButton`, `floatingFromIsland`, `panelBelowIsland` (面板贴在岛下面, 不居中), `quality`, `enableGlass` (只在 `Init()` 时读, 之后改不生效)

### 质量档位 (性能)

每块"捕获玻璃"= 一次 `glCopyTexSubImage2D`, 在 Adreno 上会触发一次 tile resolve, 这是主要开销; 着色器本身色散路径 63 次采样/像素, 非色散 9 次。

| `Config::quality` | 行为 |
|---|---|
| `High` | 全部玻璃捕获帧缓冲 (演示"绘制"页展开静止时 8 块/帧: 岛 + 面板 + Tab 指示器 + 5 行; 开关 / 滑块的拇指只在按着时才捕获) |
| `Medium` | 岛 / 面板 / Tab 指示器 捕获 (同一页 3 块/帧), 拇指只在按着时捕获; 卡片和行不捕获, 只用底色 + 高光 + 内阴影; `Button` 退成平面按钮 |
| `Low` | 全部不捕获 (0 块/帧)。岛 / 面板退成平面绘制 (`Theme::flatIsland` / `flatPanel`, 接近不透明, 没有极光), Tab 指示器和 `Button` 也是平面的; 卡片 / 行 / 拇指仍由玻璃着色器画, 只是不捕获 |

主页卡片下面有一行 `玻璃任务 n / 128` (本帧到这里为止提交的玻璃块数, 捕获和不捕获的都算)。出现 `已丢弃` 说明一帧里的玻璃块超过了任务池: 要少画几块, 或把 `ytbl.cpp` 里的 `kMaxGlassJobs` 调大 —— 降质量档位主要减少的是捕获次数, 卡片 / 行 / 拇指在任何档位都各占一个任务。大面板默认 `panelDispersion = 0` 关掉色散。

## 关于透明悬浮窗的一个事实

玻璃只能折射**同一帧里 ImGui 自己画在它身后的内容**。悬浮窗 Surface 每帧清成全透明, 游戏画面在另一个 Surface 里由 SurfaceFlinger 合成, GL 读不到。所以:

- 岛和面板身后的"极光"光斑是套件自己画的, 玻璃折射的是它 (这就是为什么看起来是活的)
- 面板里的卡片 / 拇指折射的是面板玻璃 (层叠玻璃)
- 游戏画面透过面板显示出来的部分, 是 `panelFallback.w` 和 `panelSurface.w` 叠起来之后剩下的透明度 (默认的冰川是 0.68 和 0.38, 合起来约 80% 不透明; 其它深色预设是 0.84 和 0.40, 约 90%; 面板底下还垫着一层压暗用的阴影), 是"透", 不是"磨砂"

## 授权

根目录的 `LICENSE` (MIT) **只管本套件自己写的部分**: `ytbl` 液态玻璃库 (`jni/include/ytbl`、`jni/src/ytbl`、`windows/ytbl_dx11.cpp`、`windows/ytbl_shaders_hlsl.h`)、灵动岛套件 (`jni/include/LiquidIsland`、`jni/src/LiquidIsland`, `namespace li`)、`TouchPointer.h`、演示页、Windows 示例 (`windows/main.cpp`, 其中创建设备和交换链的部分照的是 Dear ImGui 的 `example_win32_directx11`)、`build.bat`, 以及对下面各部分做的修改。仓库里带着的别人的库、框架、字体和图片各自按原来的许可, 不在 MIT 的范围里:

| 内容 | 位置 | 许可 |
|---|---|---|
| Dear ImGui 1.92.0 WIP (含 backends、`imstb_*`、`misc/freetype`) | `jni/include/ImGui`、`jni/src/ImGui` | MIT |
| Dear ImGui 1.92.1 (核心 + Win32 / DX11 后端), 只给 Windows 示例用 | `windows/imgui` | MIT, 全文在 `windows/imgui/LICENSE.txt` |
| FreeType 2.13.3 (头文件 + 预编译的 `libfreetype.a`) | `jni/*/ImGui/misc/git_freetype` | FTL / GPLv2 双许可 |
| stb_image v2.28 | `jni/*/My_Utils/stb_image.*` | public domain / MIT |
| `ANativeWindowCreator.h` | `jni/include/native_surface` | MIT, Copyright (c) 2023 AFan4724 (AndroidSurfaceImgui-Enhanced), 声明在文件头 |
| `vulkan_wrapper.h` / `.cpp` | `jni/*/Android_Graphics` | Apache-2.0, Copyright 2016 Google Inc., 声明在文件头 |
| 原灵动岛工程的框架层: `AndroidImgui`、`GraphicsManager`、`OpenGLGraphics`、`VulkanGraphics`、`my_imgui*`、`TouchHelperA`、`Utils.h`、`VectorStruct.h`、`spinlock.h` | `jni/*/Android_*` | 随原工程带来的, 文件里没有许可声明 |
| Font Awesome Free 6.5.1 (三套图标字体、`gui_icon.h`、`svgs.zip`) | `jni/include/ImGui/My_font` | 字体 SIL OFL 1.1, 图标 CC BY 4.0, 代码 MIT |
| SCP 基金会 logo (面板水印, 默认不显示, `--logo` 才开) | `jni/include/My_Utils/My_icon/scp_logo_png.h` | 出自 SCP Wiki, CC BY-SA 3.0; 这里改成了白色笔画 + 透明通道, 这个文件仍按 CC BY-SA 3.0 |

除了文件头里自带声明的和 `windows/imgui/LICENSE.txt`, 上面各项的许可证全文还没有随仓库附带。

## ytbl 液态玻璃库的修订记录

`jni/include/ytbl` 相对旧版的改动 (接口兼容, `ytbl_api.h` 的一行式用法也还在):

| 问题 | 修法 |
|---|---|
| **组件动画全是冻住的**: `LiquidToggle/Slider/BottomTabs::Draw` 从不调用 `animation.Step()`, `LiquidButton::Draw` 从不 `highlight.Step()`, 而 `ytbl_api::Tick()` 只清任务池。`Press/UpdateValue/AnimateToValue` 只改 `target`, 值永远不动: 开关拇指不滑、滑块 50% 卡死、Tab 指示器不跟 | 每个 `Draw()` 内部自己 `Step(io.DeltaTime)` (和 `LiquidDialog` 一样) |
| `DampedDragAnimation` 用 `new` 持有 5 个弹簧, 无拷贝构造 → 对象一旦拷贝 (放进容器 / 按值传) 就 double free | 弹簧改为值成员 |
| `LiquidSlider` 里 `union { accentColor; effectiveAccent; }` 无意义且带初始化器 | 删掉 |
| 着色器编译/链接失败只读 info log 不输出, 现场无法排查 | `__android_log_print` 到 logcat (tag `ytbl`) |
| 任务池 64, 满了静默丢弃 | 128 + `GetGlassJobCount()/GetDroppedGlassJobs()` |
| 片元着色器折射位移 `d/grad` 在两个分支里算两遍 | 提前算一次, 分支复用 (语义不变) |
| `DrawGlass` 写死 `GetWindowDrawList()` | 加 `ImDrawList*` 参数 (前景/背景列表也能画) |
| `LiquidButton` 每帧用主题覆盖 `contentColor`, API 参数是死的 | `autoContentColor` 开关 |
| 弹窗按钮英文写死 | `cancelText/okayText` 可配 |
| 捕获区只按模糊半径留边, 折射位移大时边缘采样被 clamp | 留边 = 2 + 折射量 + 模糊半径 |
| 渲染回调每帧重设 4 个 `glTexParameteri` | 创建/扩容时设一次 |
| 组件用 `ImGui::GetFont()` 写死 | 各组件 `ImFont* font` |

着色器已用 NDK 自带 `glslc` (`--target-env=opengl`) 离线校验通过。

## 2026-12-23 修订 (交互 / 动画)

下面每一条都先在未改动的代码上复现, 改完再跑同一个用例确认 (方法见后面的 "验证情况"):

| 问题 | 修法 |
|---|---|
| **开关有时点不动**: `LiquidToggle` 只认落在拇指矩形里的按下, 轨道其余部分、拇指上下方、开关两侧的行内边距都是死区 (按了没反应, 还把点击吃掉) | 开关的整个点击区都算数; `ToggleRow` 整行可点 |
| **手指稍微一抖, 点开关就不翻转**: 单帧位移 > 2px 就算 "拖", 而拖动没过半不翻转。真手指点一下都会抖几个像素 | 离按下点超过 8dp 才算拖 |
| 慢慢拖开关 (每帧 ≤ 2px) 反而被当成 "点", 拖回原位松手也会翻转 | 同上 (按离按下点的位移判断, 不看单帧速度) |
| **慢拖滑块 2 秒后失灵**: "按住不动 2 秒视为松手" 的保险按单帧位移判断, 每帧不到 1.5px 的慢拖被当成不动 | 改成累计位移 (开关 / 滑块 / 底部标签栏都改了)。按住**完全不动** 2 秒仍会松手, 这是原来的设计, 没动 |
| 面板打开 / 收回时 "跳" 一下: 玻璃的表面色不跟 `alpha`, 淡入第一帧面板和卡片就有三四成不透明; 开关 / 滑块 / 按钮在内容透明度 0.5 处从平面画法突变成玻璃画法 (滑块前半段干脆不画) | `GlassParams::alpha` 连表面色一起淡; 三个组件加 `alpha` / `enabled`, 全程用玻璃画法淡入, 过半才收输入 |
| 初值为 "开" 的开关第一次出现时从 "关" 滑过去 | 第一次出现直接到位 |
| `SetTab` / `--tab` 传了超出范围的下标: 当前 Tab 被夹住了, 指示器却滑到面板外面 | 指示器目标始终跟当前 Tab; 面板没显示时直接到位 |
| 运行时改 `GetConfig()` 里的尺寸不生效 (要再调一次 `SetScreen`) | 每帧按当前 Config 重算几何 |
| 演示第 5 页的 "打开弹窗" 按钮超出面板被裁掉, 弹窗点不出来 | 和玻璃按钮放同一行 |
| `LiquidDialog` 不是真的模态: 身后的滑块 / 标签栏会抢走点击 ("取消" 压在滑块上就点不动, 还把滑块拖走); 点弹窗区域以外的屏幕 (比如岛) 也会把它关掉 | 弹窗画在自己的一层顶层窗口里 |
| Surface 重建 (切 "防止录屏") 后启动参数又被应用一遍, 把运行中改过的主题 / 质量 / Tab 打回去 | 启动参数只应用一次 |
| 动画时间用 float 累加, 连续运行一天左右精度就不够一帧, 极光 / 呼吸点会卡 | 改用 double |
| 收起不像灵动岛: 面板在屏幕中央原地缩小淡出, 和岛没有关系 | 开合动画改成从岛的矩形形变到面板矩形 (位置 / 大小 / 圆角 / 玻璃参数一起插值), 内容先淡出再缩回去, 途中裁在玻璃体内。旧动画留作 `floatingFromIsland = false` |
| 玻璃按钮按下那一刻就触发, 和平面按钮 (松手才触发) 不一致, 也没法按下后滑出取消 | `LiquidButton` 改用 `InvisibleButton` 的返回值 (松手且仍在按钮上), 两者一致 |
| 竖屏时岛不在挖孔处, 挂在屏幕约 16% 高度 (`SetScreen` 把岛的 y 覆盖成了屏幕与面板的中点, `notchCenterYRatio` 算了没用) | 岛固定在 `notchCenterYRatio`; 面板仍居中, "从岛里展开" 的动画把两者连起来 |
| `PanelMode::Morph` (岛本身变成面板那一套) 默认配置下打开后无法关闭, 且已和改进后的 Floating 动画重复 | 移除 Morph 模式, 只保留 Floating |
| **点菜单的同时也点到了底下的游戏**: 程序独占触摸屏后把所有手指原样转发, `TouchHelperA.cpp` 开头的 "TODO 触摸穿透" 一直没做; 主页那张 "穿透模式" 卡片显示的其实是 "防止录屏" 的变量 | 新增 `Touch::SetUiRects()` / `Touch::SetPassThrough()`: 手指按下时落在菜单矩形里且没开穿透, 这根手指就只给菜单、不转发 (直到抬起), 落在外面的手指照常转发。设置页加 "触摸穿透" 开关 (默认关), 主页卡片改成显示它的真实状态 |
| **屏幕上还按着别的手指时菜单没反应** (比如左手在摇杆上, 右手点岛): `TouchHelperA` 把 "本包最后一个 slot 的状态" 直接写进 `io`, 只要有手指按着 `MouseDown` 就一直是 true, ImGui 看不到新的按下; 指针位置还会在两根手指之间跳 | 新增 `TouchPointer.h`: 最后按下的手指充当指针, 接管时先发抬起再发按下。触摸线程只排队, 主线程每帧 `Touch::PumpImGui()` 走 ImGui 的事件队列 (**接入时主循环要加这一行**, 见 `main.cpp`)。顺带去掉了触摸线程直接读写 ImGui 上下文的竞争 |

## 2026-12-23 修订 (整体复查: 触摸 / 性能 / 版式)

把整个工程从头过了一遍之后改的。触摸层的几条手指没法用脚本注入, 是在桌面测试台上按同样的事件序列验证的; 性能那几条的数字是真机量的 (见 "帧率" "内存" 两节)。

| 问题 | 修法 |
|---|---|
| 菜单上正拖着滑块 / 按着按钮时, 另一只手去点游戏 (落在菜单外), 指针被抢走: 拖动中断, 按着的按钮被当成松手而触发 | 指针手指按在菜单上、新手指落在菜单外时不接管 (`PointerTracker::Report` 多一个参数)。两根手指都落在菜单上时还是后按的接管, 先按的那根等于原地松手 |
| 触摸屏报的 slot 超过 10 个时, 会写到 `Finger[]` 数组外面 | 超出的 slot 直接忽略 |
| 判断一个触摸包结束只比 `code == SYN_REPORT` 不比类型, 而它和 `ABS_X` 的 code 都是 0: 带单点兼容事件的屏每个包会被多处理一次 | 加上 `type == EV_SYN` |
| `Touch::Init` 建虚拟触摸屏失败 (一般是没用 root 运行) 时, 已经独占的真触摸屏不放开, `main` 也不看返回值: 只要进程活着整块屏幕都点不动 | 失败时放开独占、关掉设备; `main` 打印提示 |
| 手指在菜单上拖动时, 每个触摸包都往虚拟触摸屏写一个空包; 坐标换算比例在读触摸的线程启动之后才算 | 没有要转发的手指时不写; 先算比例再起线程 |
| 长按一个开关 2 秒会翻两次: 保险把 `io.MouseDown` 清掉, 触摸层下一包又把它置回按下, ImGui 当成又点了一次 | 只清激活项, 不改 `io.MouseDown` |
| 滑块: 手指稍微偏在拇指上方 / 下方 (拇指只有 24dp 高) 就被当成 "点轨道", 拖的时候不跟手、松手才跳 | "按在拇指上" 只看横向, 两边各放宽 6dp |
| **开着帧率上限时每秒掉一帧**: 渲染循环每秒同步跑一次 `dumpsys display` (镜像轮询, 约 20ms) | 挪到单独的线程, 和 Surface 的销毁 / 重建互斥 |
| 帧率上限偏高而且出帧不匀: 每个周期都少算了 1.5ms, 120Hz 屏上 30 / 60 / 90 实际跑 31.3 / 64.6 / 100.9 | 按固定的时间表排帧, 实测 30.0 / 60.0 / 90.0 |
| 字体图集高度被凑成 2 的幂 (4096×4096, 四成是空的) | `ImFontAtlasFlags_NoPowerOfTwoHeight`: GPU 内存 73 → 44 MB, 启动时的峰值 139 → 81 MB |
| 开关 / 滑块的拇指平时是不透明的白, 却每帧都捕获一次帧缓冲再模糊 | 只在按着 / 淡入淡出时捕获: "绘制" 页 `High` 13 → 8 块/帧, `Medium` 8 → 3 块/帧 |
| 完全在裁剪区外的玻璃也照样捕获 + 绘制; 面板第一次展开时捕获纹理每帧重新分配一次 | 先算裁剪, 在外面的直接跳过; 纹理按 256 像素一档扩容 |
| 每帧一次 binder 调用去问屏幕方向; 启动时解码并上传一张从来没画过的图 | 50ms 问一次; 那张图连同头文件删掉 |
| 退出时从 `main` 返回, 去析构还在被触摸线程用着的全局对象 | 直接 `_exit(0)`, 独占的触摸屏由内核随进程收回 |
| `li::Init()` 会把在它之前设的主题冲成冰川 | 默认主题改在套件第一次被用到时套上 (只一次) |
| 面板的外阴影是 5 层叠出来的, 亮背景上能看到一圈圈台阶 | 换成顶点色渐变的柔和阴影 (压暗程度不变, 每帧还少 4 层整块面板的混合) |
| 所有图标都偏上约一成 (图标的视觉中心比一行文字的中线高) | `Icon()` 按字体量出偏差再补回去 |
| 主页卡片的图标离文字太远、还比文字高; 行的左右内边距比上下的窄, 圆角和卡片不一样; Tab 指示器和页标题不齐, 竖屏时整个 Tab 栏会缩小, 只有图标那一小块能点 | 卡片按高度排版; 行内边距 22pt、圆角 18pt; Tab 栏按设计宽度算、第一格对齐内容区上沿、整格可点 |
| 换页是硬切; 开合的头尾几帧岛被半透明的面板盖住, 看到的是一个被折射糊掉的岛; 内容要等弹簧走完才全显 | 新一页淡入并滑进来, 指示器滑动时顺着方向略微拉长; 先画面板后画岛; 面板长到九成时内容已全显 |
| 设置页三个 "换下一档" 的按钮和 "退出程序" 长得一样; 主页 "内存" 卡片写死 "正常" | 新增 `ValueRow` (右边显示当前值); "内存" 显示本进程实际占用 |
| 关着的开关和开着的差不多显眼; 岛上的计数会被极光光斑压住 | 关着的轨道按主题的透明度画 (`LiquidToggle::opaqueTrack`); 岛上的极光压到六成 |
| 橙 / 黑白预设按钮上的字看不清 (按 tint 的亮度选了深色字, 而按钮画出来其实是暗的); 黑白预设 "开" 的开关白拇指看不见 | 按画出来的亮度选字色; 黑白预设的开关用中灰 |
| `Low` 档 / Vulkan 的平面回退: Tab 指示器写死成紫色 (冰川主题下是一块紫方块), 按下的拇指变黑, 平面按钮比玻璃按钮亮一截 | 颜色跟主题走; 不捕获时拇指保持白色 |
| 占满一行的玻璃按钮按下去两头各伸出几十像素, 盖到面板外面 | 横向放大最多 12dp |
| ytbl: `LiquidBottomTabs` 指示器范围写死 4 个标签; 弹窗按钮按下那一刻就触发; 手势做到一半控件有几帧没画, 状态会卡住; 按压光斑的 `smoothstep` 两个边界写反了 (结果未定义); `DrawSlider` 第一次出现时从正中间滑到初值 | 范围跟标签个数走; 松手触发; 回来时收掉手势; 改成等价的正向写法; 第一次直接到位 |

## 2026-12-24 修订 (分段选择 / 保存配置 / 整机内存)

| 改了什么 | 说明 |
|---|---|
| 新增 `SegmentedRow` | 分段选择, 能点也能拖。指示器的位置是一根弹簧 (单位 "第几项"), 速度始终连续: 滑到一半改目标、拖完松手都不会停一下再走; 拖动时弹簧调硬紧跟手指, 松手恢复软弹簧带一点回弹; 滑得快时指示器顺着方向略微拉长; 选项文字的颜色跟着指示器的远近渐变 |
| 设置页的 "帧率上限" | 从 "点一下换下一档" 的值行改成分段选择 |
| 设置页底部三个按钮 | 刷新 / 保存 / 退出。保存 = 把主题预设、玻璃质量、帧率上限和各功能开关写到可执行文件旁边的 `LiquidIsland.cfg` ("名字=数值" 一行一项的文本); 刷新 = 把上次保存的读回来 (没保存的改动作废); 启动时也会读一次, 命令行参数写了的以命令行为准。"防止录屏" 不在配置里 (它一变就要重建 Surface) |
| 主页 "内存" 卡片 | 从本进程占用改成手机整机的 "已占用 / 总量" (GB, 读 `/proc/meminfo`, 已占用 = `MemTotal - MemAvailable`); 本进程的占用挪到卡片下面那行小字 |

## 2026-12-26 修订 (Windows / Direct3D 11)

| 改了什么 | 说明 |
|---|---|
| 新增 D3D11 后端 | `windows/ytbl_dx11.cpp` + `ytbl_shaders_hlsl.h`。从 GLES3 版移植: `glCopyTexSubImage2D` 换成从当前渲染目标 `CopySubresourceRegion`, GLSL 换成 HLSL, `glUniform*` 换成一个动态常量缓冲; 组件、动画、任务池的逻辑和 GLES 版相同 |
| `liquid_island.cpp` 两个平台共用 | `li::Init` 和 `ytbl::Init` 末尾多一个可选的设备指针 (D3D11 传 `ID3D11Device*`); 安卓上原来的调用不用改 |
| 兼容 ImGui 1.92 的动态字体 | 图标对中用的字形度量, 1.92 起从按字号烘焙的 `ImFontBaked` 取 (按 `IMGUI_HAS_TEXTURES` 区分新旧) |
| 新增 `Config::panelBelowIsland` | 面板贴在岛下面, 不落到画面中央; `IslandState` 多了 `panelTarget` (面板完全展开时的矩形) 和 `islandBase` (岛的静止矩形) |
| Windows 示例 | `windows/main.cpp`: 三页 (主页 / 组件 / 设置), `--tour` 自动演示, `--dump-frames N` 不开窗口把画面写到标准输出 (README 的预览就是这样录的) |

## 帧率

悬浮窗每帧 `eglSwapBuffers` 都跟屏幕的垂直同步走, 所以帧率 = 屏幕**当前**的刷新率, 高不过屏幕。屏幕跑在哪一档由系统决定: 比如厂商的游戏模式把某个游戏锁在 60Hz, 那么悬浮窗盖在上面时也是 60。

设置页的 "帧率上限" 是一行分段选择 (点一档, 或者按住横着拖; 也可以用启动参数 `--fps`): 跟随屏幕 / 30 / 60 / 90 / 120, 标签后面同时显示实测帧率:

- 上限低于屏幕刷新率时, 靠每帧之间睡眠来限 (`frame_pace()`, 主循环里 `EndFrame()` 之后调)。省电用。
- 选 90 / 120 时, 额外向系统申请这个刷新率 (`ANativeWindow_setFrameRate`, Android 11+)。**只是申请**: 系统策略把屏幕锁死在某一档时不会生效。

实测 (Adreno 750, 用 SurfaceFlinger 的出帧时间戳算的):

| 屏幕 | 设置 | 实测 |
|---|---|---|
| 120Hz | 跟随屏幕 | 120.7 fps, 收起和展开都没有长帧 |
| 120Hz | 上限 30 / 60 / 90 | 30.0 / 60.0 / 90.0 fps (90 在 120Hz 的格子上只能是 8.3 / 8.3 / 16.6ms 轮着来) |
| 被系统锁在 60Hz | 跟随屏幕 / 上限 60 | 60.4 / 60.3 fps (这一行是改帧率节拍之前量的) |
| 被系统锁在 60Hz | 选 90 / 120 | 申请送达了 (SurfaceFlinger 的图层表里能看到), 但屏幕仍是 60Hz, 实测 60.3 fps |

改之前在 120Hz 屏上同样三档是 31.3 / 64.6 / 100.9 fps, 而且每隔一秒多有一次 40 ~ 66ms 的长帧 (就是上面说的 `dumpsys display`)。不设上限时这个卡顿被缓冲队列吸收了, 出帧时间上看不出来。

## 内存 (2026-12-23 实测, Adreno 750 / Android 14 / 1116×2480)

字体是这个程序最大的一块堆内存: 每个字体 × 每个字都要烘一张位图, 旧版两种字体 (系统字体 + 内嵌字体) 都按 "全部汉字" 2 万多字烘, 而且上传到 GPU 之后内存里的像素副本和字体文件副本一直留着。现在默认只加载内嵌的一种字体、只烘通用规范汉字 7832 字 (`My_GetGlyphRanges`), 第一帧之后释放副本 (`drawBegin` 里)。

这个程序不是普通的安卓应用 (没有 Activity, 不走系统的文字渲染), 文字是 ImGui 自己把字体文件烘成位图再画的。所以 "用系统字体" 的意思只是去读手机上的字体文件来烘, 一样要占图集; 实测只用系统字体和只用内嵌字体内存没有差别。

| 组合 | 堆 | 合计 PSS |
|---|---|---|
| 旧版: 全部汉字 + 两种字体, 不释放副本 | 298 MB | 418 MB |
| 全部汉字 + 两种字体, 释放副本 (`--glyphs full`) | 114 MB | 231 MB |
| 7832 字 + 两种字体 (`--font both`) | 75 ~ 77 MB | 191 ~ 194 MB |
| **7832 字 + 只用内嵌字体 (默认)** | **55 ~ 59 MB** | **172 ~ 176 MB** |
| 7832 字 + 只用系统字体 (`--font system`) | 56 MB | 170 ~ 171 MB |
| 2500 字 + 两种字体 (`--glyphs common --font both`) | 51 MB | 167 MB |
| 2500 字 + 只用内嵌字体 (`--glyphs common`) | 41 MB | 158 MB |

每种组合量了一到三次 (启动约 10 秒后读 `dumpsys meminfo`), 有范围的是多次的结果。显存那约 95 MB 各组合都一样, 和字体无关 (推测是悬浮窗 Surface 的缓冲: 为了旋转不重建, Surface 是 "长边 × 长边" 的正方形)。

上表不含 GPU 驱动自己记账的那部分 (字体图集的纹理就在里面, `dumpsys meminfo` 看不到, 要读 `/sys/class/kgsl/kgsl/proc/<pid>/`)。默认配置下它原来是 73 MB (启动时峰值 139 MB): 图集被凑成了 4096×4096, 其实只用到两千多行。现在图集高度不再凑 2 的幂, 实测 44 MB (峰值 81 MB); 表里的堆和 PSS 不受影响 (改后 56 MB / 176 MB)。

不在范围里的字会显示成 `?`: 7832 字覆盖规范简体字, 繁体字、生僻人名用字不在内; 需要时用 `--glyphs full`, 或在 `My_GetGlyphRanges` 的补字表里加。

## 灵动岛框架层修的两个 bug

旧版 `drawBegin()` 里切换"防止录屏"时: ① 解引用 `g_window` 而全屏布局下它一直是 `NULL`; ② `permeate_record_ini` 置 true 后从不清零, 会每帧重建 Surface。两处都在 `draw_Gui.cpp` 修了, 并补上 `li::Shutdown()` (GL 上下文销毁前释放玻璃) / 重建后 `li::Init()`。

## 验证情况

2026-12-23 的修订主要是在桌面上验证的: 用 ANGLE (OpenGL ES 3.0) 离屏跑同一份 `ytbl` / `liquid_island` / 演示代码, 模拟触摸 (旧触摸层按直接写 `io.MousePos` / `io.MouseDown` 模拟, 新触摸层按 `PointerTracker` + 事件队列模拟), 逐帧截图对比修改前后。

真机 (Adreno 750, Android 14, 1116×2480) 上: 截图确认了岛和展开的面板渲染正常 (玻璃着色器在这块 GPU 上能用); 点按、拖动、多指、开合动画、配色、触摸穿透由作者上手试过 (在 "整体复查" 那一轮之前); 内存和帧率的数字是在这台机器上量的。

"整体复查" 那一轮: 桌面测试台跑了全部交互用例, 逐页截图看了八个预设、三档质量、横竖屏; 真机上量了帧率 / 内存 / CPU, 截图确认新版式渲染正常, 录屏里仍然带着悬浮窗 (镜像轮询挪到线程之后没坏)。

Windows / D3D11 那一轮 (2026-12-26): 示例用 Visual Studio 的 MSVC (x64, `/std:c++17`) 编译通过; 不开窗口跑了一轮自动演示 (720 帧, 1280×800, 一台 Intel Arc + NVIDIA 双显卡的笔记本, 用的是系统默认的显卡适配器), 抽帧看过收起的岛、三页内容、冰川 / 紫 / 白透明玻璃 / 橙四个主题, 玻璃折射和开合动画正常。改完共用代码后安卓版用 NDK 重新编译通过, 没有重新上真机。

## 还没验证的

- Windows 示例只跑过自动演示: 鼠标点按 / 拖动、拖窗口改尺寸、高缩放比的显示器, 都还没上手试
- D3D11 后端只在 ImGui 1.92.1 上编译运行过, 更早的 ImGui 没试; 也只在一台机器上跑过
- "整体复查" 那一轮里触摸层的改动 (指针不被菜单外的手指抢走、长按开关、滑块按下判定) 只在桌面测试台上验证过: 这个程序独占触摸屏, 手指没法用脚本注入, 要上手试
- 新的版式、换页过渡、开合时的绘制顺序这些观感上的改动, 作者还没在手机上看过
- 屏幕旋转、切 "防止录屏" 触发的 Surface 重建, 这一轮没有在真机上重测
- Adreno 上 `glCopyTexSubImage2D` 的实际帧耗时没有单独量过 (只看了帧率和 CPU: "绘制" 页展开时进程 CPU 从约 23% 降到约 20%)
