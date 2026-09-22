# 液态灵动岛 UI 开发套件

**液态玻璃 (ytbl) 为底座 + 灵动岛交互**, 跑在 Android native-surface ImGui 悬浮窗上。

- 顶部挖孔处一个常驻的胶囊玻璃"岛", 点一下 → 屏幕中央弹出玻璃面板 (缩放 + 淡入弹簧), 再点岛收回 (`PanelMode::Floating`, 默认)
  也可以切成 `PanelMode::Morph`: 岛本身弹簧形变成面板 (iOS 灵动岛式长大)
- 面板可挂一张背景水印图 (`SetBackgroundImage`, 演示里是 SCP 基金会 logo, 随主题染色)
- 面板左侧竖排图标 Tab, 玻璃指示器弹簧滑动; 右侧内容区
- 内容区组件: 玻璃卡片 / 开关行 / 滑块行 / 玻璃按钮 / 占位
- 玻璃身后有一层缓慢漂移的"极光"光斑, 被玻璃折射 + 模糊 + 色散, 这就是液态感的来源
- 三档质量, Vulkan 后端自动退化成平面绘制 (不会空白)

```
液态灵动岛UI套件/
├── build.bat                     一键编译 (中文路径下 ndk-build 需要走 junction, 脚本已处理)
├── libs/arm64-v8a/LiquidIsland   编译产物 (可执行文件)
└── jni/
    ├── Android.mk / Application.mk
    ├── include/ytbl/             液态玻璃库 (修订版, 见下)
    ├── src/ytbl/ytbl.cpp
    ├── include/LiquidIsland/liquid_island.h   ★ 套件接口 (namespace li)
    ├── src/LiquidIsland/liquid_island.cpp
    ├── src/Android_draw/draw_Gui.cpp          ★ 演示: 4 个 Tab, 照着改成你自己的功能
    ├── src/main.cpp                           固定 OpenGL ES 3 (玻璃需要捕获帧缓冲)
    └── ... (灵动岛工程原有的 native_surface / touch / 字体 / ImGui 1.92)
```

## 编译 / 运行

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
#   --preset  purple|blue|green|red|orange|mono|clear
#   --accent  RRGGBB 任意主色, 自动推导深/浅/极光/开关色
#   --quality 0 高 | 1 中 | 2 低
#   --tab N   初始 Tab;  --open 启动即展开
```

> 直接在中文路径下跑 `ndk-build` 会报 `unable to open output file ... obj/...`, 这是 make 在 Windows 上处理中文路径的问题, `build.bat` 通过 `mklink /J C:\ndk_out\liquid_island_kit` 绕过。

## 接入 (5 行)

```cpp
#include "LiquidIsland/liquid_island.h"

// 1. GL + ImGui + 字体就绪后 (Surface 重建后再调一次)
li::Init(screenW, screenH, zh_font, icon_font);

// 2. 每帧
li::NewFrame();                       // ImGui::NewFrame() 之前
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
ImGui::End();

// 3. 退出 / Surface 重建前 (GL 上下文还在时)
li::Shutdown();
```

完整例子见 `jni/src/Android_draw/draw_Gui.cpp` 和 `jni/src/main.cpp`。

## 接口速查 (`li::`)

| 函数 | 说明 |
|---|---|
| `Init(w, h, textFont, iconFont)` | 初始化; 返回 false = 无 GLES / 着色器失败, 自动平面回退 |
| `Shutdown()` / `ShutdownLostContext()` | 前者要在 GL 上下文销毁前; 后者用于上下文已经没了的情况 |
| `SetScreen(w, h)` | 旋转 / 分辨率变化 |
| `NewFrame()` | 每帧, `ImGui::NewFrame()` 之前 |
| `BeginIsland(id, tabs, n)` / `EndIsland()` | 岛 + 面板 + Tab 栏; 返回 true 才画内容 |
| `GetIsland()` | 只读状态: `open` `progress` `contentAlpha` `tab` `rect` `content` |
| `SetOpen(bool)` `Toggle()` `SetTab(i)` | 程序控制 |
| `SetTitle` `SetCollapsedLabel` `SetStatusDot` | 展开标题 / 收起时文字 / 呼吸点颜色 |
| `ContentLayout(padPt)` → `Layout` | `L.Row(hPt)` 取一行, `L.Grid(cols, hPt, gapPt, out, n)` 网格, `L.Space(hPt)` |
| `PageTitle(L, text)` `Divider(L)` | 标题 + 分割线 |
| `Card(id, rect, icon, label, value, color)` | 状态卡片 |
| `ToggleRow(id, rect, icon, label, bool*)` | 开关行 (整行可点, 拇指可拖); 返回 true = 本帧翻转 |
| `SliderRow(id, rect, icon, label, float*, min, max, fmt)` | 滑块行; 返回 true = 本帧变化 |
| `Button(id, rect, label, tint)` | 玻璃按钮; 返回 true = 点击 |
| `Placeholder(rect, text)` | 灰字占位 |
| `GlassRect(dl, rect, corner, fallback, surface, blur, lensH, lensA, dispersion, alpha, aurora, capture)` | 任意位置一块玻璃 |
| `Text / TextCentered / TextRight / Icon / WithAlpha` | 绘制小工具 |
| `Pt(v)` / `Dp(v)` | 设计单位 → 像素 (1pt = 屏幕短边/1264) / ytbl 的 dp |

## 主题

默认是紫色主题, 所有颜色在 `li::Theme` 里。ytbl 库本身只有 `SetLightTheme(bool)` 明暗开关, 主题预设是套件这一层加的:

```cpp
li::ApplyPreset(li::Preset::Blue);          // 紫 / 蓝 / 绿 / 红 / 橙 / 黑白 / 白透明玻璃, 运行时随时切
li::ApplyAccent(IM_COL32(255, 105, 180, 255)); // 给一个主色, 自动推导 深/浅/极光三色/开关滑块色
li::GetTheme().aurora1 = IM_COL32(...);     // 或者直接改任何一项
```

演示的"设置"页有一个按钮循环切换预设。预设只动强调色 / 极光 / 指示器, 玻璃物理参数 (模糊、折射、色散) 单独在 `Theme` 里调。`Clear` 预设额外把岛 / 面板 / 卡片换成 ytbl `DrawPanel` 的配方 (无底色 + 淡白表面), 就是"白透明玻璃"。

演示的第 5 个 Tab "液态玻璃组件" 把 `ytbl_api::DrawAll()` 一行式演示放进面板 (彩色条纹 + 折射面板 + 按钮 / 开关 / 滑块 / 底部标签 / 弹窗), 方便单独看每个玻璃组件。

## 调参数

全在 `li::GetTheme()` 和 `li::GetConfig()` 里, 运行时可改:

- **颜色**: `accent` `accentDeep` `accentSoft` (紫), `aurora0/1/2` 三个光斑颜色, `auroraAlpha` `auroraSpeed`, 文字色, `toggleAccentArgb` `sliderAccentArgb`
- **玻璃**: 岛 / 面板 / 卡片 各自的 `*Fallback` (捕获区透明处的底色, 悬浮窗必须有) `*Surface` (表面着色) `*BlurDp` `*LensHeightDp` `*LensAmountDp` `*Dispersion`
- **尺寸** (`Config`, 单位 pt): `collapsedWidthPt/HeightPt` 岛 260×66, `notchCenterYRatio` 挖孔中心, `expandedWidthPt/HeightPt` 面板 1400×1000, `expandedCornerPt` 36, `tabBarWidthRatio`
- **弹簧**: `openDamping/openStiffness` (0.80 / 230, 阻尼 < 1 会轻微过冲), `tabDamping/tabStiffness`
- **行为**: `closeOnTapOutside`, `quality`, `enableGlass`

### 质量档位 (性能)

每块"捕获玻璃"= 一次 `glCopyTexSubImage2D`, 在 Adreno 上会触发一次 tile resolve, 这是主要开销; 着色器本身色散路径 63 次采样/像素, 非色散 9 次。

| `Config::quality` | 行为 |
|---|---|
| `High` | 全部玻璃捕获帧缓冲 (演示"绘制"页约 12 块/帧) |
| `Medium` | 岛 / 面板 / Tab 指示器 / 开关滑块拇指 捕获; 卡片和行只用底色 + 高光 + 内阴影 (约 7 块/帧) |
| `Low` | 全部不捕获 (0 块/帧, 仍是玻璃着色器画的) |

主页卡片下面有一行 `玻璃任务 n / 128`, 出现 `已丢弃` 就该降档。大面板默认 `panelDispersion = 0` 关掉色散。

## 关于透明悬浮窗的一个事实

玻璃只能折射**同一帧里 ImGui 自己画在它身后的内容**。悬浮窗 Surface 每帧清成全透明, 游戏画面在另一个 Surface 里由 SurfaceFlinger 合成, GL 读不到。所以:

- 岛和面板身后的"极光"光斑是套件自己画的, 玻璃折射的是它 (这就是为什么看起来是活的)
- 面板里的卡片 / 拇指折射的是面板玻璃 (层叠玻璃)
- 游戏画面透过面板显示出来的部分是 `panelFallback.w` 留下的透明度 (默认 0.84), 是"透", 不是"磨砂"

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

## 灵动岛框架层修的两个 bug

旧版 `drawBegin()` 里切换"防止录屏"时: ① 解引用 `g_window` 而全屏布局下它一直是 `NULL`; ② `permeate_record_ini` 置 true 后从不清零, 会每帧重建 Surface。两处都在 `draw_Gui.cpp` 修了, 并补上 `li::Shutdown()` (GL 上下文销毁前释放玻璃) / 重建后 `li::Init()`。

## 未在真机验证的部分

本机没有连接手机, 以下只做了编译 + 着色器静态校验, 没有跑过:

- 形变 / 弹簧 / 极光的观感参数 (都在 `Theme` / `Config` 里, 按感觉调)
- Adreno 上 `glCopyTexSubImage2D` 的实际帧耗时 (用主页的"玻璃任务"计数 + 帧率卡片观察, 不够就降 `quality`)
- 触摸: 沿用原工程 `TouchHelperA` 直接写 `io.MousePos/MouseDown`, 组件用 ImGui 标准 `InvisibleButton` 命中 (先提交的先命中, 面板整体吸收点击在 `EndIsland` 最后提交)
