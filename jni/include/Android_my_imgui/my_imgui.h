#pragma once

#include "imgui.h"

namespace ImGui {    
    extern ImFont* SystemFont;
    

    ImFont* My_AddFontFromFileTTF(const char* filename, float size_pixels, const ImFontConfig* font_cfg_template, const ImWchar* glyph_ranges);

    const ImWchar *GetGlyphRangesChineseTraditionalOfficial();

    const ImWchar *GetGlyphRangesChineseSimplifiedOfficial();

    // 0 = 全部汉字, 1 = 基础区 + 通用规范汉字 7832 字 (默认), 2 = 基础区 + 2500 常用字
    IMGUI_API const ImWchar*    My_GetGlyphRanges(int mode);
    IMGUI_API bool              My_Android_LoadSystemFont(float SizePixels, const ImWchar* glyph_ranges = NULL);
    IMGUI_API ImFont*           My_AddFontFromFileTTF(const char* filename, float size_pixels, const ImFontConfig* font_cfg = NULL, const ImWchar* glyph_ranges = NULL);
} 