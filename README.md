**English** | [简体中文](README.zh-CN.md)

# LiquidIsland

**A liquid glass (ytbl) + Dynamic Island menu kit for Dear ImGui.** One codebase, two backends:

- **Android**: OpenGL ES 3, native-surface overlay (`jni/`)
- **Windows**: Direct3D 11 (`windows/`, with an example you can build and run as is)

![Preview](docs/preview.en.webp)

*The clip above is the Windows example's scripted tour (`--tour --lang en`), recorded as is. Both demos come in English and Chinese.*

- A capsule-shaped glass "island" sits at the camera cutout at the top. Tap it → the panel grows out of the island and settles in the middle of the screen; tap the island again → the panel shrinks back into it (`Config::floatingFromIsland = false` switches back to the old scale-in-place + fade)
- The panel can carry a background watermark image (`SetBackgroundImage`; the demo uses the SCP Foundation logo, tinted by the theme; hidden by default, start with `--logo` to show it)
- A vertical icon tab bar on the left of the panel, with a glass indicator that slides on a spring; the content area on the right
- Content widgets: glass card / toggle row / value row / slider row / button / placeholder
- Behind the glass there is a layer of slowly drifting "aurora" blobs; the glass refracts, blurs and disperses it, and that is where the liquid look comes from
- Three quality tiers; on the Vulkan backend it falls back to flat drawing automatically (never blank)

```
LiquidIsland/
├── build.bat                     one-step build (ndk-build needs a junction under a non-ASCII path; the script handles it)
├── LICENSE                       MIT
├── README.md / README.zh-CN.md   this document (English / Chinese)
├── libs/arm64-v8a/LiquidIsland   build output (made by build.bat, not in the repo)
├── docs/preview.en.webp          the preview above (preview.webp is the Chinese one)
├── .claude/skills/liquid-island/ integration skill for Claude Code (see "Let an AI do the integration")
├── windows/                      Windows: Win32 + Direct3D 11 (see the "Windows" section)
│   ├── main.cpp                  ★ minimal integration example, follow the [1]..[5] marks in the comments
│   ├── ytbl_dx11.cpp             D3D11 backend of the liquid glass (shaders in ytbl_shaders_hlsl.h)
│   ├── build.bat                 builds with MSVC
│   └── imgui/                    Dear ImGui 1.92.1, used by this example only
└── jni/                          Android (the kit's API and liquid_island.cpp are shared by both platforms and live here too)
    ├── Android.mk / Application.mk
    ├── include/ytbl/             the liquid glass library
    ├── src/ytbl/ytbl.cpp
    ├── include/LiquidIsland/liquid_island.h   ★ the kit's API (namespace li)
    ├── src/LiquidIsland/liquid_island.cpp
    ├── include/Android_touch/TouchPointer.h   multi-touch -> single ImGui pointer
    ├── src/Android_draw/draw_Gui.cpp          ★ demo: 5 tabs, adapt it into your own features
    ├── src/main.cpp                           pinned to OpenGL ES 3 (the glass has to capture the framebuffer)
    └── ... (native_surface / touch / fonts / ImGui 1.92.0 WIP from the original Dynamic Island project)
```

The bundled ImGui is a 1.92.0 WIP snapshot from **before** the dynamic font atlas: glyphs have to be baked once at startup (which is why the `--glyphs` option below exists).

## Build / run (Android)

```bat
build.bat
```

The output is `libs\arm64-v8a\LiquidIsland`. As with the original Dynamic Island project, push it to the phone and run it as root:

```bash
adb push libs/arm64-v8a/LiquidIsland /data/local/tmp/ && adb shell "chmod 755 /data/local/tmp/LiquidIsland && su -c /data/local/tmp/LiquidIsland"
```

Launch options (tune the theme without touching code):

```bash
su -c "/data/local/tmp/LiquidIsland --preset clear --accent 8AC8FF --quality 0 --tab 0 --open"
#   --preset  purple|blue|green|red|orange|mono|clear|glacier
#   --accent  RRGGBB  any accent colour; deep / soft / aurora / toggle colours are derived from it
#   --quality 0 high | 1 medium | 2 low
#   --tab N   initial tab;  --open  start expanded
#   --logo    show the SCP watermark on the panel (hidden by default)
#   --lang    zh|en  UI language; omitted = follow the phone's system language (Chinese, or unreadable -> Chinese; anything else -> English)
#   --fps N   frame rate cap 0|30|60|90|120 (0 = follow the display; omitted = use the saved config, or follow the display if nothing was saved); can also be switched on the settings page
#   --glyphs  full|std|common  which Chinese characters get baked: all 20,000+ | the 7,832 of the standard list (default) | 2,500 common ones
#   --font    embedded|system|both  the embedded OPPO Sans bold (default) | Noto Sans CJK regular from the phone's /system/fonts | both
```

> Running `ndk-build` directly under a path with Chinese characters fails with `unable to open output file ... obj/...`. That is how make on Windows handles such paths; `build.bat` gets around it with `mklink /J C:\ndk_out\liquid_island_kit`.

## Windows (Direct3D 11)

`windows/` is an example that runs as is: a Win32 window + D3D11 + Dear ImGui, with the island and the panel drawn over a moving background.

```bat
windows\build.bat
windows\build\LiquidIslandDemo.exe
```

It needs Visual Studio with the "Desktop development with C++" workload. Click the island to open and close it; start with `--tour` for a scripted demo (open / close, switch pages, switch themes, 12 seconds per loop). The UI follows the Windows display language (Chinese → Chinese, anything else → English); force it with `--lang en` / `--lang zh`, or switch on the settings page. In English the example uses Segoe UI for Latin text, with Microsoft YaHei merged in behind it for Chinese characters.

To put it into your own D3D11 + ImGui project:

1. Add `jni/src/LiquidIsland/liquid_island.cpp`, `windows/ytbl_dx11.cpp` and `windows/ytbl_shaders_hlsl.h` to the project, and add `jni/include` to the include directories. The Android file `jni/src/ytbl/ytbl.cpp` is the GLES backend; do **not** add it as well.
2. The include directories must reach your own project's `imgui.h`, `imgui_internal.h` and `imgui_impl_dx11.h`. Inside its draw callback the glass gets the device context from `ImGui_ImplDX11_RenderState`, a struct added in ImGui 1.91.4; the only version actually tested is the 1.92.1 that ships with the example.
3. Compile as C++17 and link `d3d11` and `d3dcompiler`.
4. Pass one more argument, the device pointer, at init. Everything else is the same as in "Integration" below:

```cpp
li::Init(width, height, textFont, iconFont, g_pd3dDevice);   // ID3D11Device*
```

What differs from the Android version:

- The glass refracts **what was drawn into the render target earlier in the same frame**: draw your own scene first, then call `ImGui_ImplDX11_RenderDrawData`.
- Sizes follow a "phone layout" (1pt = window short side / `designShortSide`). If it looks too big on a large screen, raise `designShortSide`; at 2528, for example, the island is about 111×42 at 1080p.
- `Config::panelBelowIsland = true` keeps the panel right under the island instead of in the middle of the picture.
- From ImGui 1.92 on, glyphs are baked on demand, so just load system fonts (Segoe UI, Microsoft YaHei); there is no baking range to pick as with `--glyphs` on Android.
- Shaders are compiled with `D3DCompile` inside `li::Init`. If that fails, `Init` returns false and the kit falls back to flat drawing.

## Integration (5 lines)

```cpp
#include "LiquidIsland/liquid_island.h"

// 1. Once GL + ImGui + fonts are ready (call again after the Surface is rebuilt). Windows / D3D11: pass an ID3D11Device* as the last argument
li::Init(screenW, screenH, zh_font, icon_font);
li::SetLanguage(li::Lang::English);   // the kit's own text ("Menu" / "Close" on the island, the default title, preset names); Chinese by default

// 2. Every frame
li::NewFrame();                       // before ImGui::NewFrame()
Touch::PumpImGui();                   // with this project's TouchHelperA: touches -> ImGui pointer events, also before NewFrame
ImGui::NewFrame();
ImGui::Begin("##ui", ...full-screen transparent window...);
static const li::TabDesc tabs[] = { {ICON_FA_HOUSE,"Home"}, {ICON_FA_PEN,"Draw"}, {ICON_FA_CROSSHAIRS,"Aim"}, {ICON_FA_GEAR,"Settings"} };
if (li::BeginIsland("main", tabs, 4)) {          // true = the panel content is visible
    li::Layout L = li::ContentLayout();
    li::PageTitle(L, tabs[li::GetIsland().tab].title);
    switch (li::GetIsland().tab) {
        case 1:
            li::ToggleRow("box", L.Row(92), ICON_FA_EYE,     "Box",        &espBox);
            li::SliderRow("lw",  L.Row(92), ICON_FA_SLIDERS, "Line width", &lineWidth, 1, 6, "%.1f");
            break;
    }
}
li::EndIsland();
// Optional: to keep taps on the menu from reaching the game, tell the touch layer the rects of
// the island (GetIsland().island) and the panel (GetIsland().rect). The full version is at the end of draw_Gui.cpp.
// Without this call every finger is forwarded to the game (the old behaviour)
//   Touch::SetUiRects(rects, n);  Touch::SetPassThrough(false);
ImGui::End();

// 3. On exit / before the Surface is rebuilt (while the GL context is still alive)
li::Shutdown();
```

Tabs are stacked vertically on the left of the panel; the ones that do not fit are neither drawn nor clickable. The default size holds 6 at most (for more, raise `expandedHeightPt` or lower `tabBarWidthRatio`). The content area's `Layout` neither clips nor scrolls; if a page does not fit, split it into pages yourself (`L.Remaining()`). After the Surface is rebuilt, besides `Init`, call `SetLabelFont` / `SetBackgroundImage` again if you used them.

Full examples: `jni/src/Android_draw/draw_Gui.cpp` and `jni/src/main.cpp`.

## Let an AI do the integration

The repo ships a [Claude Code](https://claude.com/claude-code) skill: `.claude/skills/liquid-island/SKILL.md`. It covers what an integration involves: which files to add for each backend, how to merge the icon font, the order of calls at init and per frame, how to lay out a page, and where to look first when something goes wrong.

- Using Claude Code inside this repo: it works right away. Say something like "add a settings page like the Windows example".
- In your own project: copy the whole `.claude/skills/liquid-island` folder into your project's `.claude/skills/` (or into `~/.claude/skills/` to have it in every project), put this repo somewhere it can read, then say "integrate LiquidIsland".

Other AI coding tools do not pick up that directory, but `SKILL.md` is a plain Markdown file, so you can simply have them read it. A Chinese version sits next to it as `SKILL.zh-CN.md`.

## API quick reference (`li::`)

| Function | Notes |
|---|---|
| `Init(w, h, textFont, iconFont, gfxDevice = nullptr)` | Initialise. The D3D11 backend needs an `ID3D11Device*`, the GLES backend needs nothing; returns false = no usable backend / shader failure, and the kit falls back to flat drawing |
| `Shutdown()` / `ShutdownLostContext()` | The first must run before the GL context / D3D device is destroyed; the second is for when the context is already gone |
| `SetScreen(w, h)` | Rotation / resolution change |
| `NewFrame()` | Every frame, before `ImGui::NewFrame()` |
| `BeginIsland(id, tabs, n)` / `EndIsland()` | Island + panel + tab bar; draw content only when it returns true |
| `GetIsland()` | Read-only state: `open` `progress` `contentAlpha` `tab` `rect` (panel) `island` (island) `content` (content area) `pt` |
| `SetOpen(bool)` `Toggle()` `SetTab(i)` | Control from code |
| `SetTitle` `SetCollapsedLabel` `SetStatusDot` | Title when expanded / text when collapsed / colour of the breathing dot |
| `SetLanguage(Lang::English)` `GetLanguage()` | Language of the kit's own text: "菜单" / "关闭" (Menu / Close) on the island, the default title "液态灵动岛" (Liquid Island), and the names `PresetName()` returns. Chinese by default, can be switched at any time; text you set with `SetTitle` / `SetCollapsedLabel` is left alone |
| `SetLabelFont(font)` | Optional: a separate font (a regular weight, say) for row / card labels; titles / values / buttons keep the `textFont` passed to `Init`. The demo uses the system font's regular weight for labels when started with `--font both`; unset by default |
| `SetIslandCounters(ally, enemy, allyColor, enemyColor)` | Two counters on the left and right of the island (the 4 / 20 in the demo); `ally < 0` turns them off and brings back the breathing dot + text + menu icon |
| `SetBackgroundImage(tex, w, h)` | Background watermark image for the panel (an already uploaded texture); `tex = 0` turns it off |
| `ContentLayout(padPt)` → `Layout` | `L.Row(hPt)` takes a row, `L.Grid(cols, hPt, gapPt, out, n)` a grid, `L.Space(hPt)` |
| `PageTitle(L, text)` `Divider(L)` | Title + divider |
| `Card(id, rect, icon, label, value, color)` | Status card |
| `ToggleRow(id, rect, icon, label, bool*)` | Toggle row (a tap anywhere on the row flips it; a horizontal drag on the switch follows the finger); returns true = flipped this frame |
| `ValueRow(id, rect, icon, label, value)` | Value row: icon + label on the left, current value + small chevron on the right, the whole row is clickable (the "tap to go to the next option" kind on the settings page); returns true = clicked this frame (on release) |
| `SliderRow(id, rect, icon, label, float*, min, max, fmt)` | Slider row; returns true = changed this frame |
| `SegmentedRow(id, rect, icon, label, options, count, int*)` | Segmented control: a label line on top, below it a glass track with `count` equal-width options (8 at most) and a glass indicator that slides to the current one on a spring. Tapping an option selects it; while you hold and drag sideways the indicator follows the finger and snaps to the nearest option on release. Suggested row height 132pt; returns true = value changed this frame |
| `Button(id, rect, label, tint)` | Button (glass at `High`, flat at `Medium` / `Low`); returns true = clicked (released while still on the button) |
| `Placeholder(rect, text)` | Grey placeholder text |
| `GlassRect(dl, rect, corner, fallback, surface, blur, lensH, lensA, dispersion, alpha, aurora, capture)` | A piece of glass anywhere |
| `Text / TextCentered / TextRight / Icon / WithAlpha` | Small drawing helpers |
| `Pt(v)` / `Dp(v)` | Design units → pixels (1pt = screen short side / 1264) / ytbl's dp |

## Themes

The default theme is Glacier, and every colour lives in `li::Theme` (Glacier is applied the first time the kit is used, so the calls below work before or after `li::Init()`). The ytbl library itself only has the light / dark switch `SetLightTheme(bool)`; theme presets are added by the kit:

```cpp
li::ApplyPreset(li::Preset::Blue);          // Purple / Blue / Green / Red / Orange / Mono / Clear / Glacier, switch at any time while running
li::ApplyAccent(IM_COL32(255, 105, 180, 255)); // give one accent colour; deep / soft / three aurora colours / toggle and slider colours are derived
li::GetTheme().aurora1 = IM_COL32(...);     // or change any single item directly
```

The demo's settings page has a "Theme" row; tap it for the next preset. Each `ApplyPreset` call first restores the glass fallback / surface colours, text colours, tab bar background, track colour, card edge, and the strength of the watermark and the aurora to their dark frosted initial values, then applies that preset's accent / aurora / indicator. If you changed any of those yourself, change them again after `ApplyPreset`. Presets leave the physical glass parameters (blur, refraction, dispersion) alone; tune those separately in `Theme`. The `Clear` preset also switches the island / panel to a recipe close to ytbl's `DrawPanel` (a very faint white fallback + a faint white surface), with cards and rows in a light glass of the accent colour: "clear white glass". `Glacier` (the current default) is a full cold palette: ink-blue glass + a mint-cyan accent + a low-saturation aurora in cyan / blue / indigo, with text in cool white; the panel is more see-through (about 80% opaque, against about 90% for the other dark presets) and the card edge is softer (`Theme::cardEdgeAlpha`). For the original purple: `li::ApplyPreset(li::Preset::Purple)`.

Icons in the demo are all solid: when the three FontAwesome fonts are merged, solid goes first (in the old order, icons that exist in regular came out as outlines and the rest as solid, two styles mixed on one page).

The demo's 5th tab, "Liquid glass widgets", puts the one-line `ytbl_api::DrawAll()` showcase into the panel (colour stripes + a refracting panel + button / toggle / slider / bottom tabs / dialog), so each glass widget can be looked at on its own.

## Tuning

Everything is in `li::GetTheme()` and `li::GetConfig()` and can be changed while running (geometry such as sizes is recomputed every frame, so a change takes effect on the next frame with no need to call `SetScreen` again):

- **Colours**: `accent` `accentDeep` `accentSoft` (Glacier's mint cyan by default), the three blob colours `aurora0/1/2`, `auroraAlpha` `auroraSpeed`, text colours, `toggleAccentArgb` `sliderAccentArgb` `trackArgb`
- **Glass**: for the island / panel / cards each, `*Fallback` (the colour under transparent parts of the captured area; an overlay must have one) `*Surface` (surface tint) `*BlurDp` `*LensHeightDp` `*LensAmountDp` `*Dispersion`
- **Sizes** (`Config`, in pt): `collapsedWidthPt/HeightPt` island 260×99, `notchCenterYRatio` centre of the cutout, `expandedWidthPt/HeightPt` panel 1400×1000, `expandedCornerPt` 36, `tabBarWidthRatio`
- **Springs**: `openDamping/openStiffness` (0.80 / 230; damping < 1 overshoots slightly), `tabDamping/tabStiffness` (0.78 / 360)
- **Behaviour**: `closeOnTapOutside`, `showCloseButton`, `floatingFromIsland`, `panelBelowIsland` (panel right under the island instead of centred), `quality`, `enableGlass` (read only in `Init()`; changing it later has no effect)

### Quality tiers (performance)

Each "capturing glass" = one `glCopyTexSubImage2D`, which triggers a tile resolve on Adreno. That is the main cost; the shader itself takes 63 samples per pixel on the dispersion path and 9 without dispersion.

| `Config::quality` | Behaviour |
|---|---|
| `High` | All glass captures the framebuffer (the demo's draw page, expanded and idle, is 8 per frame: island + panel + tab indicator + 5 rows; toggle / slider thumbs capture only while pressed) |
| `Medium` | Island / panel / tab indicator capture (3 per frame on the same page), thumbs capture only while pressed; cards and rows do not capture and use only fallback colour + highlight + inner shadow; `Button` becomes a flat button |
| `Low` | Nothing captures (0 per frame). Island / panel fall back to flat drawing (`Theme::flatIsland` / `flatPanel`, nearly opaque, no aurora), the tab indicator and `Button` are flat too; cards / rows / thumbs are still drawn by the glass shader, just without capturing |

Below the cards on the demo's home page there is a line `Glass jobs n / 128` (how many pieces of glass have been submitted so far this frame, capturing or not). If `dropped` shows up, one frame had more glass than the job pool holds: draw fewer pieces, or raise `kMaxGlassJobs` in `ytbl.cpp`. Lowering the quality tier mostly cuts the number of captures; cards / rows / thumbs take one job each at every tier. The big panel has dispersion off by default (`panelDispersion = 0`).

## One fact about transparent overlays

The glass can only refract **what ImGui itself drew behind it in the same frame**. The overlay Surface is cleared to fully transparent every frame; the game's picture is in another Surface, composited by SurfaceFlinger, and GL cannot read it. So:

- The "aurora" blobs behind the island and the panel are drawn by the kit itself, and that is what the glass refracts (which is why it looks alive)
- Cards / thumbs inside the panel refract the panel glass (layered glass)
- How much of the game shows through the panel is the transparency left after `panelFallback.w` and `panelSurface.w` are stacked (0.68 and 0.38 for the default Glacier, about 80% opaque together; 0.84 and 0.40 for the other dark presets, about 90%; there is also a darkening shadow under the panel). It is "see-through", not "frosted"
