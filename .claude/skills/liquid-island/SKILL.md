---
name: liquid-island
description: Integrate LiquidIsland (the liquid-glass Dynamic Island menu kit, namespace li / ytbl) into a Dear ImGui app on Android OpenGL ES 3 or Windows Direct3D 11, build menu pages with li:: widgets, or debug why the glass is missing or falls back to flat drawing. Use when the user says "integrate LiquidIsland", "add a Dynamic Island menu", "write a settings page with li::", "the glass doesn't show / the panel is flat". 把 LiquidIsland (液态玻璃 + 灵动岛菜单) 接进一个 Dear ImGui 工程, 或者用它写菜单页面。用户说 "接入液态灵动岛" "加一个灵动岛菜单" "用 li:: 写一页设置" "玻璃不显示 / 面板是平的" 时用。
---

# Integrating LiquidIsland

中文版: [SKILL.zh-CN.md](SKILL.zh-CN.md). Same content, kept for human readers; there is no need to read both. Answer the user in the language they write in.

LiquidIsland is a menu drawn on top of Dear ImGui: a glass "island" that stays at the top of the screen, and a panel that grows out of it when tapped.
The whole API is one header, `jni/include/LiquidIsland/liquid_island.h` (namespace `li`). Read it before you start;
its comments (in Chinese) are the most accurate source. This document only covers the order of things and the easy mistakes.

Two complete examples to copy from:

- Windows / Direct3D 11: `windows/main.cpp`, follow the `[1]` .. `[5]` marks in the comments
- Android / OpenGL ES 3: `jni/src/Android_draw/draw_Gui.cpp` (the UI) and `jni/src/main.cpp` (the main loop)

## Step 1: identify the backend and add the right files

| The user's project | Compile in | Do not add |
|---|---|---|
| OpenGL ES 3 (Android) | `jni/src/LiquidIsland/liquid_island.cpp` + `jni/src/ytbl/ytbl.cpp` | `windows/ytbl_dx11.cpp` |
| Direct3D 11 (Windows) | `jni/src/LiquidIsland/liquid_island.cpp` + `windows/ytbl_dx11.cpp` (it needs `windows/ytbl_shaders_hlsl.h`) | `jni/src/ytbl/ytbl.cpp` |
| Anything else (Vulkan / D3D12 / desktop OpenGL ...) | There is no glass backend. The only option is flat drawing with `li::GetConfig().enableGlass = false`, and one ytbl source still has to be compiled for it to link | — |

The two ytbl sources implement the same header, so **adding both gives duplicate definitions**. For any other backend, tell the user up front that they only get the flat look; do not write a new backend on your own.

- Include directories: `jni/include` (the kit includes `"LiquidIsland/liquid_island.h"`, `"ytbl/ytbl.h"` by relative path), plus the ImGui directory of the user's own project (`<imgui.h>` and `<imgui_internal.h>` must resolve; D3D11 also needs `<imgui_impl_dx11.h>`).
- C++17. Android links `-lGLESv3 -llog`; Windows links `d3d11.lib d3dcompiler.lib`.
- ImGui version: the D3D11 backend uses `ImGui_ImplDX11_RenderState`, which needs 1.91.4 or later; what has actually been run is 1.92.1. On Android what has been run is the bundled 1.92.0 WIP (a snapshot from before dynamic fonts). Other versions are untested; if it does not compile, look here first.
- Use the ImGui of the user's own project. Do not copy `windows/imgui` or `jni/include/ImGui` into it.

## Step 2: fonts

`li::Init` takes two `ImFont*`: a text font and an icon font. The icons on tabs and rows are FontAwesome's `ICON_FA_xxx`
(macros in `jni/include/ImGui/My_font/gui_icon.h`, font data in `fontawesome-solid.h` in the same directory).

The easiest way is to merge FontAwesome into the text font with `MergeMode` and pass the same pointer for both arguments:

```cpp
ImFont* textFont = io.Fonts->AddFontFromFileTTF(textFontPath, 32.0f /* before 1.92, also pass glyph ranges for any non-Latin text */);
static const ImWchar faRange[] = { 0xE000, 0xF8FF, 0 };
ImFontConfig ic; ic.MergeMode = true; ic.PixelSnapH = true;
io.Fonts->AddFontFromMemoryCompressedTTF(font_awesome_solid_compressed_data,
                                         (int)font_awesome_solid_compressed_size, 32.0f, &ic, faRange);
```

- If labels are in Chinese (or another non-Latin script), ImGui before 1.92 needs the glyph ranges when the font is loaded, otherwise everything is `?`. From 1.92 on glyphs are baked on demand and this does not matter.
- The kit draws text at pixel sizes. Older ImGui bakes a font at one fixed size; baked too small, it blurs when scaled up (the Android demo in this repo bakes at 40 px).
- Icons showing as boxes / question marks = FontAwesome was not merged, or the merge's glyph range did not cover `0xE000..0xF8FF`.

## Step 3: init and the per-frame order

```cpp
#include "LiquidIsland/liquid_island.h"

// Once, after the graphics context + the ImGui context + the fonts are ready
li::Init(screenW, screenH, textFont, iconFont);                  // GLES
li::Init(screenW, screenH, textFont, iconFont, d3d11Device);     // D3D11: also pass the ID3D11Device*
li::SetLanguage(li::Lang::English);                              // the kit's own text; Chinese by default (see "Island text and control from code")

// Every frame
li::NewFrame();                       // must come before ImGui::NewFrame()
ImGui::NewFrame();

ImGui::SetNextWindowPos(ImVec2(0, 0));
ImGui::SetNextWindowSize(ImVec2(screenW, screenH));
ImGui::SetNextWindowBgAlpha(0.0f);
ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
ImGui::Begin("##ui", nullptr,
             ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove |
             ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoBackground);

static const li::TabDesc tabs[] = { { ICON_FA_HOUSE, "Home" }, { ICON_FA_GEAR, "Settings" } };
if (li::BeginIsland("main", tabs, 2)) {          // true = the panel content is visible
    li::Layout L = li::ContentLayout();
    li::PageTitle(L, tabs[li::GetIsland().tab].title);
    switch (li::GetIsland().tab) {
        case 0: /* this page's rows */ break;
        case 1: /* ... */ break;
    }
}
li::EndIsland();                                  // always call it, whatever BeginIsland returned

ImGui::End();
ImGui::PopStyleVar(2);
ImGui::Render();
// then the backend's own RenderDrawData

// When the window / screen size changes
li::SetScreen(newW, newH);

// On exit, while the graphics context / device is still alive
li::Shutdown();
```

`li::Init` returning false is not an error: it means the glass is unavailable (shader compilation failed / no usable backend). The kit switches to flat drawing on its own and every later call works as usual.

## Writing pages

All sizes are in pt: `1pt = screen short side / Config::designShortSide (1264 by default) pixels`. The numbers come from a phone layout.

```cpp
li::Layout L = li::ContentLayout();
li::ToggleRow   ("box",  L.Row(92),  ICON_FA_EYE,     "Box",        &showBox);
li::SliderRow   ("lw",   L.Row(92),  ICON_FA_SLIDERS, "Line width", &lineWidth, 1.0f, 6.0f, "%.1f");
static const char* opts[] = { "Low", "Medium", "High" };
li::SegmentedRow("q",    L.Row(132), ICON_FA_IMAGE,   "Quality",    opts, 3, &quality);    // row height 132, 8 options at most
if (li::ValueRow("theme", L.Row(92), ICON_FA_PALETTE, "Theme", li::PresetName(li::GetPreset())))
    li::ApplyPreset((li::Preset)(((int)li::GetPreset() + 1) % (int)li::Preset::Count_));
ImRect c[2];
L.Grid(2, 80, 12, c, 2);
if (li::Button("ok", c[0], "OK")) { /* fires on release, only if still on the button */ }
```

- Usual row heights: toggle / slider / value row 92, segmented control 132, button 80, status card 150 (`L.Grid(2, 150, 12, cells, n)` + `li::Card`).
- Each widget's `id` must be unique within a page.
- **`Layout` neither clips nor scrolls**: rows that do not fit are drawn outside the panel and can still be clicked. Check `L.Remaining()` before adding rows, and move what does not fit to another tab.
- Tabs are stacked vertically; the default size shows 6 at most. For more, raise `expandedHeightPt` or lower `tabBarWidthRatio`.
- Themes: `li::ApplyPreset(li::Preset::Glacier)` (the default) / `li::ApplyAccent(anyAccentColour)` / change items in `li::GetTheme()` directly. `ApplyPreset` resets most colours, so put your own changes after it.
- Sizes and behaviour are in `li::GetConfig()`; change them while running and they apply on the next frame. Only `enableGlass` is read at `Init`.

## Island text and control from code

```cpp
li::SetLanguage(li::Lang::English);              // language of the kit's own text (below); Chinese by default, switchable at any time
li::SetTitle("My menu");                         // title of the expanded panel; built-in default "Liquid Island" / "液态灵动岛"
li::SetCollapsedLabel("Tools", "Hide");          // text in the middle of the island: collapsed / expanded; built-in "Menu" / "Close" ("菜单" / "关闭")
li::SetStatusDot(IM_COL32(52, 199, 89, 255));    // colour of the breathing dot on the left of the island
li::SetIslandCounters(4, 20);                    // two counters on the island; first argument < 0 = off, the island goes back to normal
li::SetOpen(true);  li::Toggle();  li::SetTab(1);       // open / close / switch pages from code (a hotkey, say)
const li::IslandState& st = li::GetIsland();     // read-only: open / progress / tab / rect (panel) / island / content (content area)
```

- `SetTitle` / `SetCollapsedLabel` store the pointer and do not copy the string: pass string literals, or keep that memory alive.
- **The kit's built-in text is Chinese unless you call `li::SetLanguage(li::Lang::English)`**. That covers "菜单" / "关闭" (Menu / Close) on the island, the default title "液态灵动岛" (Liquid Island) and the names `li::PresetName()` returns ("冰川" / "Glacier" ...). For any other language, set the title and the island text yourself with the two calls above and keep your own table of preset names indexed by `li::Preset`.
- The kit only translates its own text. Your tab titles and row labels are yours: both demos keep two strings per label and pick one with a small `TR(zh, en)` helper (`windows/main.cpp`, `jni/src/Android_draw/draw_Gui.cpp`), started with `--lang zh|en`.
- Latin text needs no extra font: it comes from whatever text font you pass to `li::Init`. The Windows example puts Segoe UI first and merges Microsoft YaHei behind it for Chinese characters when the UI is English.

## Per-backend notes

**Direct3D 11**

- The glass refracts what was drawn into the current render target **earlier** in the same frame: draw your own scene first, then `ImGui_ImplDX11_RenderDrawData`.
- The default sizes are large on a desktop (they come from a phone layout). Over a large picture, raise `designShortSide` (at 2528 the island is about 111×42 at 1080p) and set `panelBelowIsland = true` so the panel stays right under the island instead of in the middle; `notchCenterYRatio` sets how far the island is from the top edge (the example uses 0.06).
- Device lost / recreated: `li::Shutdown()` while the old device is still alive, then `li::Init(..., newDevice)` once the new one is ready.

**OpenGL ES 3 (Android)**

- Surface / GL context rebuilt: if the context is still alive call `li::Shutdown()` first; if it is already gone use `li::ShutdownLostContext()`; call `li::Init` once the new context is ready. If you used `SetLabelFont` / `SetBackgroundImage`, call them again (the font and the texture went away with the old context). Theme, Config, current tab and open / closed state are not affected.
- In a transparent overlay the glass can only refract what ImGui itself drew behind it in the same frame (the aurora blobs the kit draws); it cannot refract a picture on another Surface. What shows through the panel comes from the transparency left by `panelFallback.w` / `panelSurface.w`.
- With the repo's own touch layer (`TouchHelperA`), call `Touch::PumpImGui()` in the main loop before `ImGui::NewFrame()`. To keep taps on the menu from reaching what is underneath: after `li::EndIsland()`, give `li::GetIsland().island` and `.rect` to `Touch::SetUiRects`, then `Touch::SetPassThrough(false)`; see the end of `draw_Gui.cpp`. Neither step is needed when the user has their own input layer.

## Where to look first when something is wrong

| Symptom | Most likely |
|---|---|
| A pile of duplicate `ytbl::` definitions at link time | Both ytbl backends were added to the project |
| Unresolved `ytbl::` symbols at link time | Neither was added, or the wrong backend was |
| The panel is flat, no refraction | `quality` is set to `Low`; or `li::IsGlassAvailable()` is false: no device pointer passed on D3D11 / shader compilation failed / `enableGlass` is off |
| Icons are boxes | FontAwesome was not merged into the font (see "fonts") |
| Chinese text is `?` | Older ImGui, font loaded without the Chinese glyph ranges |
| Chinese text (or `?`) on the island / in the title / as the theme name in an English UI | The kit's built-in text defaults to Chinese: call `li::SetLanguage(li::Lang::English)` (see "Island text and control from code") |
| Island and panel absurdly large / too small to read | `designShortSide` was not adjusted for the target screen |
| All glass disappears after a few frames, the demo's home page shows `dropped` (`已丢弃`) | `li::NewFrame()` is not called every frame (it empties the glass job pool) |
| The last few rows end up outside the panel | Too much on one page; `Layout` does not scroll |
| `li::NewFrame()` is called every frame and some glass is still missing | More glass in one frame than the job pool holds (128; `ytbl::GetDroppedGlassJobs()` is non-zero): draw fewer pieces, or raise `kMaxGlassJobs` in the ytbl backend source |

## When you are done

Build it, and tell the user which parts were actually run and which only compile. How it feels (taps, drags, open / close) can only be judged hands-on; do not draw that conclusion for the user.
