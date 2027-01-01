[English](README.md) | **简体中文**

# 液态灵动岛 UI 开发套件

**给 Dear ImGui 用的液态玻璃 (ytbl) + 灵动岛菜单套件**。同一份代码, 两个后端:

- **Android**: OpenGL ES 3, native-surface 悬浮窗 (`jni/`)
- **Windows**: Direct3D 11 (`windows/`, 带一个能直接编译运行的示例)

![预览](docs/preview.webp)

*上面这段是 Windows 示例的自动演示 (`--tour`) 直接录下来的。两个演示都有中文和英文两套界面。*

- 顶部挖孔处一个常驻的胶囊玻璃"岛", 点一下 → 面板从岛里长出来、落到屏幕中央, 再点岛 → 面板缩回岛里 (`Config::floatingFromIsland = false` 换回旧的原地缩放 + 淡入)
- 面板可挂一张背景水印图 (`SetBackgroundImage`, 演示里是 SCP 基金会 logo, 随主题染色; 演示默认不显示, 启动加 `--logo`)
- 面板左侧竖排图标 Tab, 玻璃指示器弹簧滑动; 右侧内容区
- 内容区组件: 玻璃卡片 / 开关行 / 值行 / 滑块行 / 按钮 / 占位
- 玻璃身后有一层缓慢漂移的"极光"光斑, 被玻璃折射 + 模糊 + 色散, 这就是液态感的来源
- 三档质量, Vulkan 后端自动退化成平面绘制 (不会空白)

```
LiquidIsland/
├── build.bat                     一键编译 (中文路径下 ndk-build 需要走 junction, 脚本已处理)
├── LICENSE                       MIT
├── README.md / README.zh-CN.md   说明 (英文 / 中文)
├── libs/arm64-v8a/LiquidIsland   编译产物 (build.bat 生成, 不进仓库)
├── docs/preview.webp             上面那段预览 (preview.en.webp 是英文界面的)
├── .claude/skills/liquid-island/ 给 Claude Code 用的接入 skill (见 "让 AI 帮你接入")
├── windows/                      Windows: Win32 + Direct3D 11 (见 "Windows" 一节)
│   ├── main.cpp                  ★ 最小接入示例, 按注释里 [1]..[5] 的标记看
│   ├── ytbl_dx11.cpp             液态玻璃的 D3D11 后端 (着色器在 ytbl_shaders_hlsl.h)
│   ├── build.bat                 用 MSVC 编译
│   └── imgui/                    Dear ImGui 1.92.1, 只给这个示例用
└── jni/                          Android (套件接口和 liquid_island.cpp 两个平台共用, 也在这里面)
    ├── Android.mk / Application.mk
    ├── include/ytbl/             液态玻璃库
    ├── src/ytbl/ytbl.cpp
    ├── include/LiquidIsland/liquid_island.h   ★ 套件接口 (namespace li)
    ├── src/LiquidIsland/liquid_island.cpp
    ├── include/Android_touch/TouchPointer.h   多指 -> ImGui 单指针 (新增)
    ├── src/Android_draw/draw_Gui.cpp          ★ 演示: 5 个 Tab, 照着改成你自己的功能
    ├── src/main.cpp                           固定 OpenGL ES 3 (玻璃需要捕获帧缓冲)
    └── ... (灵动岛工程原有的 native_surface / touch / 字体 / ImGui 1.92.0 WIP)
```

带着的 ImGui 是 1.92.0 WIP 里动态字体图集**之前**的版本: 字要在启动时一次烘好 (所以才有下面 `--glyphs` 这个参数)。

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
#   --lang    zh|en  界面语言; 不写 = 跟手机系统 (系统语言是中文、或者读不到 = 中文, 其余 = 英文)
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

要装了 "使用 C++ 的桌面开发" 的 Visual Studio。鼠标点岛开合; 启动加 `--tour` 自动演示 (开合 / 换页 / 换主题, 12 秒一轮)。界面语言跟 Windows 的显示语言 (中文就中文, 其余英文), 用 `--lang zh` / `--lang en` 指定, 设置页里也能切。英文界面下拉丁字母用 Segoe UI, 微软雅黑合并在后面兜底汉字。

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
- ImGui 1.92 起字形按需烘焙, 直接加载系统里的微软雅黑就行, 不用像安卓版那样拿 `--glyphs` 选烘焙范围。
- 着色器在 `li::Init` 时用 `D3DCompile` 现编。编译失败时 `Init` 返回 false, 套件退化成平面绘制。

## 接入 (5 行)

```cpp
#include "LiquidIsland/liquid_island.h"

// 1. GL + ImGui + 字体就绪后 (Surface 重建后再调一次). Windows / D3D11: 末尾多传一个 ID3D11Device*
li::Init(screenW, screenH, zh_font, icon_font);
// li::SetLanguage(li::Lang::English);   // 套件自带的文字 (岛上的 "菜单" / "关闭"、默认标题、主题名) 默认中文, 要英文调这个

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

别的 AI 编程工具不认这个目录, 但那份 `SKILL.md` 就是一篇普通的 Markdown, 直接让它读也行。`SKILL.md` 是英文的, 旁边的 `SKILL.zh-CN.md` 是内容一样的中文版。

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
| `SetLanguage(Lang::English)` `GetLanguage()` | 套件自带文字的语言: 岛上的 "菜单" / "关闭" (Menu / Close)、默认标题 "液态灵动岛" (Liquid Island)、`PresetName()` 返回的主题名。默认中文, 随时可以切; 自己用 `SetTitle` / `SetCollapsedLabel` 设过的文字不受影响 |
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
