# 液态灵动岛 UI 开发套件

**液态玻璃 (ytbl) 为底座 + 灵动岛交互**, 跑在 Android native-surface ImGui 悬浮窗上。

- 顶部挖孔处一个常驻的胶囊玻璃"岛", 点一下 → 面板从岛里长出来、落到屏幕中央, 再点岛 → 面板缩回岛里 (`PanelMode::Floating`, 默认; `Config::floatingFromIsland = false` 换回旧的原地缩放 + 淡入)
  也可以切成 `PanelMode::Morph`: 岛本身弹簧形变成面板 (iOS 灵动岛式长大)
- 面板可挂一张背景水印图 (`SetBackgroundImage`, 演示里是 SCP 基金会 logo, 随主题染色; 演示默认不显示, 启动加 `--logo`)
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
    ├── src/Android_draw/draw_Gui.cpp          ★ 演示: 5 个 Tab, 照着改成你自己的功能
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
#   --preset  purple|blue|green|red|orange|mono|clear|glacier
#   --accent  RRGGBB 任意主色, 自动推导深/浅/极光/开关色
#   --quality 0 高 | 1 中 | 2 低
#   --tab N   初始 Tab;  --open 启动即展开
#   --logo    面板显示 SCP 水印 (默认不显示)
#   --fps N   帧率上限 0|30|60|90|120 (0 = 跟随屏幕, 默认); 设置页里也能切
#   --glyphs  full|std|common  字体烘焙的汉字范围: 全部 2 万多字 | 通用规范 7832 字 (默认) | 2500 常用字
#   --font    embedded|system|both  内嵌的 OPPO Sans 粗体 (默认) | 手机 /system/fonts 里的 Noto Sans CJK 常规体 | 两种都用
```

> 直接在中文路径下跑 `ndk-build` 会报 `unable to open output file ... obj/...`, 这是 make 在 Windows 上处理中文路径的问题, `build.bat` 通过 `mklink /J C:\ndk_out\liquid_island_kit` 绕过。

## 接入 (5 行)

```cpp
#include "LiquidIsland/liquid_island.h"

// 1. GL + ImGui + 字体就绪后 (Surface 重建后再调一次)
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
| `SetLabelFont(font)` | 可选: 行 / 卡片的标签文字单独用一个字体 (比如常规字重), 标题 / 数值 / 按钮仍用 `Init` 传的 `textFont`; 演示里启动加 `--font both` 时标签用系统字体常规体, 默认不设 |
| `SetIslandCounters(ally, enemy, allyColor, enemyColor)` | 岛上左右两个计数 (演示里的 4 / 20); `ally < 0` 关闭, 恢复 呼吸点 + 文字 + 菜单图标 |
| `SetBackgroundImage(tex, w, h)` | 面板背景水印图 (已上传的纹理); `tex = 0` 关闭 |
| `ContentLayout(padPt)` → `Layout` | `L.Row(hPt)` 取一行, `L.Grid(cols, hPt, gapPt, out, n)` 网格, `L.Space(hPt)` |
| `PageTitle(L, text)` `Divider(L)` | 标题 + 分割线 |
| `Card(id, rect, icon, label, value, color)` | 状态卡片 |
| `ToggleRow(id, rect, icon, label, bool*)` | 开关行 (整行任何位置点一下都翻转, 开关上横向拖动跟手); 返回 true = 本帧翻转 |
| `SliderRow(id, rect, icon, label, float*, min, max, fmt)` | 滑块行; 返回 true = 本帧变化 |
| `Button(id, rect, label, tint)` | 玻璃按钮; 返回 true = 点击 |
| `Placeholder(rect, text)` | 灰字占位 |
| `GlassRect(dl, rect, corner, fallback, surface, blur, lensH, lensA, dispersion, alpha, aurora, capture)` | 任意位置一块玻璃 |
| `Text / TextCentered / TextRight / Icon / WithAlpha` | 绘制小工具 |
| `Pt(v)` / `Dp(v)` | 设计单位 → 像素 (1pt = 屏幕短边/1264) / ytbl 的 dp |

## 主题

默认是紫色主题, 所有颜色在 `li::Theme` 里。ytbl 库本身只有 `SetLightTheme(bool)` 明暗开关, 主题预设是套件这一层加的:

```cpp
li::ApplyPreset(li::Preset::Blue);          // 紫 / 蓝 / 绿 / 红 / 橙 / 黑白 / 白透明玻璃 / 冰川, 运行时随时切
li::ApplyAccent(IM_COL32(255, 105, 180, 255)); // 给一个主色, 自动推导 深/浅/极光三色/开关滑块色
li::GetTheme().aurora1 = IM_COL32(...);     // 或者直接改任何一项
```

演示的"设置"页有一个按钮循环切换预设。预设只动强调色 / 极光 / 指示器, 玻璃物理参数 (模糊、折射、色散) 单独在 `Theme` 里调。`Clear` 预设额外把岛 / 面板 / 卡片换成 ytbl `DrawPanel` 的配方 (无底色 + 淡白表面), 就是"白透明玻璃"。`Glacier` (冰川, 2026-12-23 新增) 是一整套冷色: 墨蓝玻璃 + 薄荷青强调色 + 青 / 蓝 / 靛的低饱和极光, 文字换成冷白; 面板更通透 (约 80% 不透明, 其它深色预设约 90%), 卡片描边更柔和 (`Theme::cardEdgeAlpha`)。

演示里的图标统一成实心: FontAwesome 三套字体合并时 solid 放最前 (旧顺序下 regular 里有的图标是线框、没有的是实心, 一页里两种风格混着)。

演示的第 5 个 Tab "液态玻璃组件" 把 `ytbl_api::DrawAll()` 一行式演示放进面板 (彩色条纹 + 折射面板 + 按钮 / 开关 / 滑块 / 底部标签 / 弹窗), 方便单独看每个玻璃组件。

## 调参数

全在 `li::GetTheme()` 和 `li::GetConfig()` 里, 运行时可改 (尺寸 / 面板模式这类几何参数每帧重算, 改完下一帧生效, 不用再调 `SetScreen`):

- **颜色**: `accent` `accentDeep` `accentSoft` (紫), `aurora0/1/2` 三个光斑颜色, `auroraAlpha` `auroraSpeed`, 文字色, `toggleAccentArgb` `sliderAccentArgb`
- **玻璃**: 岛 / 面板 / 卡片 各自的 `*Fallback` (捕获区透明处的底色, 悬浮窗必须有) `*Surface` (表面着色) `*BlurDp` `*LensHeightDp` `*LensAmountDp` `*Dispersion`
- **尺寸** (`Config`, 单位 pt): `collapsedWidthPt/HeightPt` 岛 260×99, `notchCenterYRatio` 挖孔中心, `expandedWidthPt/HeightPt` 面板 1400×1000, `expandedCornerPt` 36, `tabBarWidthRatio`
- **弹簧**: `openDamping/openStiffness` (0.80 / 230, 阻尼 < 1 会轻微过冲), `tabDamping/tabStiffness`
- **行为**: `closeOnTapOutside`, `floatingFromIsland`, `quality`, `enableGlass`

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

## 2026-12-23 修订 (交互 / 动画)

下面每一条都先在未改动的代码上复现, 改完再跑同一个用例确认 (方法见文末 "验证情况"):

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
| 收起不像灵动岛: 面板在屏幕中央原地缩小淡出, 和岛没有关系 | Floating 模式的开合动画改成从岛的矩形形变到面板矩形 (位置 / 大小 / 圆角 / 玻璃参数一起插值), 内容先淡出再缩回去, 途中裁在玻璃体内。旧动画留作 `floatingFromIsland = false` |
| **屏幕上还按着别的手指时菜单没反应** (比如左手在摇杆上, 右手点岛): `TouchHelperA` 把 "本包最后一个 slot 的状态" 直接写进 `io`, 只要有手指按着 `MouseDown` 就一直是 true, ImGui 看不到新的按下; 指针位置还会在两根手指之间跳 | 新增 `TouchPointer.h`: 最后按下的手指充当指针, 接管时先发抬起再发按下。触摸线程只排队, 主线程每帧 `Touch::PumpImGui()` 走 ImGui 的事件队列 (**接入时主循环要加这一行**, 见 `main.cpp`)。顺带去掉了触摸线程直接读写 ImGui 上下文的竞争 |

## 帧率

悬浮窗每帧 `eglSwapBuffers` 都跟屏幕的垂直同步走, 所以帧率 = 屏幕**当前**的刷新率, 高不过屏幕。屏幕跑在哪一档由系统决定: 比如厂商的游戏模式把某个游戏锁在 60Hz, 那么悬浮窗盖在上面时也是 60。

设置页的 "帧率上限" 按钮 (或启动参数 `--fps`) 在 跟随屏幕 / 30 / 60 / 90 / 120 之间切, 按钮上同时显示实测帧率:

- 上限低于屏幕刷新率时, 靠每帧之间睡眠来限 (`frame_pace()`, 主循环里 `EndFrame()` 之后调)。省电用。
- 选 90 / 120 时, 额外向系统申请这个刷新率 (`ANativeWindow_setFrameRate`, Android 11+)。**只是申请**: 系统策略把屏幕锁死在某一档时不会生效。

实测 (Adreno 750, 屏幕被系统锁在 60Hz 时): 跟随屏幕 60.4 fps, 上限 30 → 31.0 fps, 上限 60 → 60.3 fps; 选 90 / 120 时申请确实送达了 (SurfaceFlinger 的图层表里能看到 120Hz 的申请), 但屏幕仍是 60Hz, 实测 60.3 fps。屏幕处在 90 / 120Hz 时这两档的实际表现没有测到。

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

不在范围里的字会显示成 `?`: 7832 字覆盖规范简体字, 繁体字、生僻人名用字不在内; 需要时用 `--glyphs full`, 或在 `My_GetGlyphRanges` 的补字表里加。

## 灵动岛框架层修的两个 bug

旧版 `drawBegin()` 里切换"防止录屏"时: ① 解引用 `g_window` 而全屏布局下它一直是 `NULL`; ② `permeate_record_ini` 置 true 后从不清零, 会每帧重建 Surface。两处都在 `draw_Gui.cpp` 修了, 并补上 `li::Shutdown()` (GL 上下文销毁前释放玻璃) / 重建后 `li::Init()`。

## 验证情况

2026-12-23 的修订主要是在桌面上验证的: 用 ANGLE (OpenGL ES 3.0) 离屏跑同一份 `ytbl` / `liquid_island` / 演示代码, 模拟触摸 (旧触摸层按直接写 `io.MousePos` / `io.MouseDown` 模拟, 新触摸层按 `PointerTracker` + 事件队列模拟), 逐帧截图对比修改前后。

真机 (Adreno 750, Android 14, 1116×2480) 上: 截图确认了岛和展开的面板渲染正常 (玻璃着色器在这块 GPU 上能用); 点按、拖动、多指、开合动画、配色由作者上手试过; 内存和帧率的数字是在这台机器上量的。

## 未在真机验证的部分 (2026-09 初版时写的)

当时本机没有连接手机, 以下只做了编译 + 着色器静态校验, 没有跑过 (2026-12-23 之后的情况见上一节):

- 形变 / 弹簧 / 极光的观感参数 (都在 `Theme` / `Config` 里, 按感觉调)
- Adreno 上 `glCopyTexSubImage2D` 的实际帧耗时 (用主页的"玻璃任务"计数 + 帧率卡片观察, 不够就降 `quality`)
- 触摸: 沿用原工程 `TouchHelperA` 直接写 `io.MousePos/MouseDown`, 组件用 ImGui 标准 `InvisibleButton` 命中 (先提交的先命中, 面板整体吸收点击在 `EndIsland` 最后提交)
