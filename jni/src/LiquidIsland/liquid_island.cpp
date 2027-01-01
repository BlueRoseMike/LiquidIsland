/**
 * 液态灵动岛 UI 开发套件  (LiquidIsland)  实现
 * 2026/9/22
 */
#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "LiquidIsland/liquid_island.h"

#include <map>
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace li {

using ytbl::Clamp01;
using ytbl::Clampf;
using ytbl::Lerpf;

// ---------------------------------------------------------------------------
// 内部状态
// ---------------------------------------------------------------------------
namespace {

// 分段选择器 (SegmentedRow) 的持久状态: 指示器位置弹簧 (单位 = 第几项), 拖动 / 按压
struct SegState {
    ytbl::SpringFloat pos{0.0f, 0.74f, 380.0f, 0.0005f};
    ytbl::InteractiveHighlight press;
    bool  held = false;
    bool  dragging = false;
    float pressX = 0.0f;
    float dragFx = 0.0f;   // 拖动时指针对应的连续位置 (松手按它吸附, 不按还在追的指示器)
};

struct State {
    bool   inited = false;
    float  sw = 0, sh = 0, pt = 1.0f;
    ImFont* textFont = nullptr;
    ImFont* iconFont = nullptr;
    ImFont* labelFont = nullptr;   // 行 / 卡片标签用的字体 (空 = 用 textFont)
    Theme  theme;
    Config cfg;

    // 几何 (像素)
    float iw = 0, ih = 0, icx = 0, icy = 0;   // 收起的岛
    float mw = 0, mh = 0, mx = 0, my = 0;     // 展开的面板

    // 动画
    ytbl::SpringFloat open{0.0f, 0.80f, 230.0f, 0.0005f};
    ytbl::SpringFloat tabPos{0.0f, 0.78f, 360.0f, 0.0005f};
    float pageT = 1.0f;       // 换页过渡进度 0..1 (1 = 没在过渡)
    float pageDir = 0.0f;     // 新一页从哪边进来: +1 从下 (切到更靠下的 Tab), -1 从上
    ytbl::InteractiveHighlight islandPress;
    bool  islandHeld = false;
    double time = 0.0;        // double: float 累加一天左右精度就不够一帧的 dt, 极光 / 呼吸点会卡
    float pulse = 0.0f;
    float dt = 1.0f / 60.0f;

    // 逻辑状态
    bool wantOpen = false;
    bool clearMode = false;   // Clear 预设生效中 (ApplyAccent 只换按钮色)
    Preset preset = Preset::Glacier;   // 最近一次 ApplyPreset 的预设 (GetPreset 用)
    int  tab = 0;
    int  tabCount = 0;        // 上一次 BeginIsland 的 Tab 数 (0 = 还没画过)
    ImTextureID bgTex = 0;    // 面板背景图
    int bgTexW = 0, bgTexH = 0;
    Lang lang = Lang::Chinese;             // 套件自带文字的语言 (SetLanguage)
    const char* collapsedLabel = nullptr;  // 这三项: nullptr = 用套件自带的, 跟着 lang 走 (BeginIsland 里画的时候决定)
    const char* openLabel = nullptr;
    const char* title = nullptr;
    ImU32 dotColor = IM_COL32(139, 92, 246, 255);
    int   allyCount = -1, enemyCount = 0;     // 岛上计数 (allyCount < 0 = 不显示)
    ImU32 allyColor = IM_COL32(52, 199, 89, 255), enemyColor = IM_COL32(255, 69, 58, 255);

    // 帧内
    bool  inIsland = false;
    bool  clipPushed = false;  // 开合动画途中把面板内容裁在玻璃体内
    ImDrawList* dl = nullptr;
    float ca = 0.0f;          // 内容透明度 (含换页过渡)
    float bodyCa = 0.0f;      // 面板本身的内容透明度 (不含换页过渡)
    IslandState st;

    // 组件持久状态 (按 ImGuiID)
    std::map<ImGuiID, ytbl::LiquidToggle> toggles;
    std::map<ImGuiID, ytbl::LiquidSlider> sliders;
    std::map<ImGuiID, ytbl::LiquidButton> buttons;
    std::map<ImGuiID, SegState> segs;
};

State& S() {
    static State s;
    // 默认主题: 冰川. 套件的任何接口第一次被调用时套上 (只做一次), 所以在 Init() 之前改的主题不会被它冲掉
    static bool themed = false;
    if (!themed) { themed = true; ApplyPreset(Preset::Glacier); }
    return s;
}

inline ImVec2 LerpV(const ImVec2& a, const ImVec2& b, float t) {
    return ImVec2(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t);
}
inline ImVec4 LerpC(const ImVec4& a, const ImVec4& b, float t) {
    return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t,
                  a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t);
}
inline ImFont* TF() { State& s = S(); return s.textFont ? s.textFont : ImGui::GetFont(); }
inline ImFont* IF() { State& s = S(); return s.iconFont ? s.iconFont : TF(); }
inline ImFont* LF() { State& s = S(); return s.labelFont ? s.labelFont : TF(); }

// 玻璃可用性: 分档
bool BigGlass()   { return ytbl::IsInitialized() && S().cfg.quality != Quality::Low; }
bool SmallGlass() { return ytbl::IsInitialized() && S().cfg.quality == Quality::High; }

void FlatRRect(ImDrawList* dl, const ImRect& r, ImU32 fill, ImU32 border, float rounding, float bw = 0.8f) {
    dl->AddRectFilled(r.Min, r.Max, fill, rounding);
    if ((border >> IM_COL32_A_SHIFT) > 2) dl->AddRect(r.Min, r.Max, border, rounding, 0, bw);
}

// 顶点着色的径向渐变 (中心 centerAlpha -> 边缘 0), GPU 线性插值, 没有同心圆台阶
void RadialGlow(ImDrawList* dl, const ImVec2& c, float R, ImU32 col, float centerAlpha, int segs = 48) {
    if (R < 1.0f || centerAlpha <= 0.002f) return;
    const ImU32 cCol = WithAlpha(col, centerAlpha);
    const ImU32 eCol = col & ~IM_COL32_A_MASK;
    const ImVec2 uv = dl->_Data->TexUvWhitePixel;
    dl->PrimReserve(segs * 3, segs + 1);
    const unsigned int base = dl->_VtxCurrentIdx;
    dl->PrimWriteVtx(c, uv, cCol);
    for (int i = 0; i < segs; ++i) {
        const float a = (float)i / (float)segs * 2.0f * IM_PI;
        dl->PrimWriteVtx(ImVec2(c.x + cosf(a) * R, c.y + sinf(a) * R), uv, eCol);
    }
    for (int i = 0; i < segs; ++i) {
        dl->PrimWriteIdx((ImDrawIdx)base);
        dl->PrimWriteIdx((ImDrawIdx)(base + 1 + i));
        dl->PrimWriteIdx((ImDrawIdx)(base + 1 + ((i + 1) % segs)));
    }
}

// 柔和外阴影: 圆角矩形向外渐隐到透明. 用顶点色做渐变 (GPU 线性插值), 没有分层的台阶;
// 而且只画 "内部一层 + 外面一圈", 不像旧版要叠 5 层整块面板大小的矩形 (少 4 层全面板的混合).
//   a0 = 矩形内部和贴边处的不透明度; 向外按 (1-d)^1.8 衰减, 到 radius 处为 0
void SoftShadow(ImDrawList* dl, const ImRect& r, float corner, float radius, float a0) {
    const float w = r.GetWidth(), h = r.GetHeight();
    if (a0 <= 0.003f || radius < 0.5f || w < 1.0f || h < 1.0f) return;
    float c = corner;
    const float maxC = (w < h ? w : h) * 0.5f;
    if (c > maxC) c = maxC;
    if (c < 0.0f) c = 0.0f;
    const int RINGS = 6;            // 衰减曲线分 6 段线性
    const int SEG = 8;              // 每个圆角 8 段
    const int N = 4 * (SEG + 1);    // 每一圈的顶点数
    const ImVec2 uv = dl->_Data->TexUvWhitePixel;
    // 四个圆角的圆心和起始角 (屏幕坐标 y 向下; 顺序: 左上 -> 右上 -> 右下 -> 左下)
    const ImVec2 cc[4] = { ImVec2(r.Min.x + c, r.Min.y + c), ImVec2(r.Max.x - c, r.Min.y + c),
                           ImVec2(r.Max.x - c, r.Max.y - c), ImVec2(r.Min.x + c, r.Max.y - c) };
    const float startAngle[4] = { IM_PI, IM_PI * 1.5f, 0.0f, IM_PI * 0.5f };
    dl->PrimReserve(N * 3 + RINGS * N * 6, 1 + (RINGS + 1) * N);
    const unsigned int base = dl->_VtxCurrentIdx;
    dl->PrimWriteVtx(r.GetCenter(), uv, IM_COL32(0, 0, 0, (int)(255.0f * Clamp01(a0) + 0.5f)));
    for (int ring = 0; ring <= RINGS; ++ring) {
        const float d = (float)ring / (float)RINGS;
        const float a = Clamp01(a0) * powf(1.0f - d, 1.8f);
        const ImU32 col = IM_COL32(0, 0, 0, (int)(255.0f * a + 0.5f));
        const float rad = c + radius * d;
        for (int k = 0; k < 4; ++k)
            for (int sgm = 0; sgm <= SEG; ++sgm) {
                const float ang = startAngle[k] + (IM_PI * 0.5f) * (float)sgm / (float)SEG;
                dl->PrimWriteVtx(ImVec2(cc[k].x + cosf(ang) * rad, cc[k].y + sinf(ang) * rad), uv, col);
            }
    }
    for (int i = 0; i < N; ++i) {                       // 内部: 以中心点为顶点的扇形
        dl->PrimWriteIdx((ImDrawIdx)base);
        dl->PrimWriteIdx((ImDrawIdx)(base + 1 + i));
        dl->PrimWriteIdx((ImDrawIdx)(base + 1 + (i + 1) % N));
    }
    for (int ring = 0; ring < RINGS; ++ring) {          // 相邻两圈之间的环带
        const unsigned int in0 = base + 1 + ring * N, out0 = in0 + N;
        for (int i = 0; i < N; ++i) {
            const int j = (i + 1) % N;
            dl->PrimWriteIdx((ImDrawIdx)(in0 + i)); dl->PrimWriteIdx((ImDrawIdx)(out0 + i)); dl->PrimWriteIdx((ImDrawIdx)(out0 + j));
            dl->PrimWriteIdx((ImDrawIdx)(in0 + i)); dl->PrimWriteIdx((ImDrawIdx)(out0 + j)); dl->PrimWriteIdx((ImDrawIdx)(in0 + j));
        }
    }
}

// 玻璃身后的极光光斑: 3 个软圆, 全部约束在圆角矩形内部 (圆心距边 >= max(R, corner))
void Aurora(ImDrawList* dl, const ImRect& r, float corner, float alpha) {
    State& s = S();
    const Theme& T = s.theme;
    const float w = r.GetWidth(), h = r.GetHeight();
    if (w < 4.0f || h < 4.0f || alpha <= 0.002f) return;
    const float R = (w < h ? w : h) * 0.50f;          // 半径 <= 短边一半, 胶囊里也不会漏出去
    const float inset = R > corner ? R : corner;
    const float x0 = r.Min.x + inset, x1 = r.Max.x - inset;
    const float y0 = r.Min.y + inset, y1 = r.Max.y - inset;
    const float cxMid = (r.Min.x + r.Max.x) * 0.5f, cyMid = (r.Min.y + r.Max.y) * 0.5f;
    const ImU32 cols[3] = { T.aurora0, T.aurora1, T.aurora2 };
    const float phase[3] = { 0.0f, 2.1f, 4.2f };
    const float speed[3] = { 1.0f, 0.73f, 0.58f };
    const double t = s.time * (double)T.auroraSpeed;
    for (int i = 0; i < 3; ++i) {
        const float u = 0.5f + 0.45f * (float)sin(t * speed[i] + phase[i]);
        const float v = 0.5f + 0.45f * (float)cos(t * speed[i] * 0.8 + phase[i] * 1.7);
        const float cx = x1 > x0 ? Lerpf(x0, x1, u) : cxMid;
        const float cy = y1 > y0 ? Lerpf(y0, y1, v) : cyMid;
        const float a = T.auroraAlpha * alpha;
        // 两层线性渐变叠加 ≈ 平滑的钟形衰减
        RadialGlow(dl, ImVec2(cx, cy), R, cols[i], a * 0.45f);
        RadialGlow(dl, ImVec2(cx, cy), R * 0.55f, cols[i], a * 0.55f);
    }
}

} // namespace

// ---------------------------------------------------------------------------
// 文字 / 图标工具
// ---------------------------------------------------------------------------
ImU32 WithAlpha(ImU32 col, float a) {
    a = Clamp01(a);
    const unsigned int base = (col >> IM_COL32_A_SHIFT) & 0xFF;
    const unsigned int na = (unsigned int)(base * a + 0.5f);
    return (col & ~IM_COL32_A_MASK) | (na << IM_COL32_A_SHIFT);
}

namespace {
// 带可选投影的文字 (投影强度跟随文字自身 alpha)
void TextShadowed(ImDrawList* dl, ImFont* f, float sizePx, const ImVec2& pos, ImU32 col, const char* text) {
    const float sa = S().theme.textShadowAlpha;
    if (sa > 0.002f) {
        const float a = ((col >> IM_COL32_A_SHIFT) & 0xFF) / 255.0f;
        const float off = 1.5f * S().pt + 0.5f;
        dl->AddText(f, sizePx, ImVec2(pos.x + off, pos.y + off), IM_COL32(0, 0, 0, (int)(255.0f * sa * a)), text);
    }
    dl->AddText(f, sizePx, pos, col, text);
}
}

namespace {
// 标签文字: 用标签字体, 以 leftCenter 为 左边 + 垂直中心 (按字体实际行高居中, 换字体不用改偏移)
void LabelLeft(ImDrawList* dl, float sizePx, const ImVec2& leftCenter, ImU32 col, const char* text) {
    if (!text || !text[0] || sizePx < 1.0f) return;
    ImFont* f = LF();
    const ImVec2 ts = f->CalcTextSizeA(sizePx, FLT_MAX, 0.0f, text);
    TextShadowed(dl, f, sizePx, ImVec2(leftCenter.x, leftCenter.y - ts.y * 0.5f), col, text);
}
}

void Text(ImDrawList* dl, float sizePx, const ImVec2& pos, ImU32 col, const char* text) {
    if (!text || !text[0] || sizePx < 1.0f) return;
    TextShadowed(dl, TF(), sizePx, pos, col, text);
}

void TextCentered(ImDrawList* dl, float sizePx, const ImVec2& c, ImU32 col, const char* text) {
    if (!text || !text[0] || sizePx < 1.0f) return;
    ImFont* f = TF();
    const ImVec2 ts = f->CalcTextSizeA(sizePx, FLT_MAX, 0.0f, text);
    TextShadowed(dl, f, sizePx, ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), col, text);
}

void TextRight(ImDrawList* dl, float sizePx, const ImVec2& rc, ImU32 col, const char* text) {
    if (!text || !text[0] || sizePx < 1.0f) return;
    ImFont* f = TF();
    const ImVec2 ts = f->CalcTextSizeA(sizePx, FLT_MAX, 0.0f, text);
    TextShadowed(dl, f, sizePx, ImVec2(rc.x - ts.x, rc.y - ts.y * 0.5f), col, text);
}

void Icon(ImDrawList* dl, const char* icon, const ImVec2& c, float sizePx, ImU32 col) {
    if (!icon || !icon[0] || sizePx < 1.0f) return;
    ImFont* f = IF();
    const ImVec2 ts = f->CalcTextSizeA(sizePx, FLT_MAX, 0.0f, icon);
    // 图标字体合并在文字字体里, 和文字共用一条基线, 但图标的视觉中心比 "一行文字的中线" 高:
    // 按行高居中画出来, 所有图标都偏上约一成 (Tab 图标在指示器里上窄下宽, 行图标比标签高一截).
    // 用实心圆 U+F111 (占满图标的字框) 量出这个偏差再补回去; 量的是字体本身, 换文字字体也不用改.
    float bias = 0.0f;   // 占字号的比例, 正 = 往下
#ifdef IMGUI_HAS_TEXTURES
    // ImGui 1.92 起的动态字体: 字形度量在按字号烘焙的 ImFontBaked 里, 偏差按该字号归一化
    if (ImFontBaked* fb = f->GetFontBaked(sizePx))
        if (fb->Size > 0.0f)
            if (const ImFontGlyph* g = fb->FindGlyphNoFallback((ImWchar)0xF111))
                bias = 0.5f - (g->Y0 + g->Y1) * 0.5f / fb->Size;
#else
    if (f->FontSize > 0.0f)
        if (const ImFontGlyph* g = f->FindGlyphNoFallback((ImWchar)0xF111))
            bias = 0.5f - (g->Y0 + g->Y1) * 0.5f / f->FontSize;
#endif
    dl->AddText(f, sizePx, ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f + bias * sizePx), col, icon);
}

// ---------------------------------------------------------------------------
// 主题预设
// ---------------------------------------------------------------------------
namespace {

inline ImU32 Rgb(int r, int g, int b) { return IM_COL32(r, g, b, 255); }
inline int ToArgb(ImU32 c) {
    const int r = (c >> IM_COL32_R_SHIFT) & 0xFF, g = (c >> IM_COL32_G_SHIFT) & 0xFF, b = (c >> IM_COL32_B_SHIFT) & 0xFF;
    return (0xFF << 24) | (r << 16) | (g << 8) | b;
}
// 亮度缩放 (k<1 变深, k>1 向白靠)
inline ImU32 Shade(ImU32 c, float k) {
    ImVec4 v = ImGui::ColorConvertU32ToFloat4(c);
    if (k <= 1.0f) { v.x *= k; v.y *= k; v.z *= k; }
    else { const float t = Clamp01(k - 1.0f); v.x += (1 - v.x) * t; v.y += (1 - v.y) * t; v.z += (1 - v.z) * t; }
    v.w = 1.0f;
    return ImGui::ColorConvertFloat4ToU32(v);
}
inline ImU32 HueShift(ImU32 c, float dh) {
    ImVec4 v = ImGui::ColorConvertU32ToFloat4(c);
    float h, s, val;
    ImGui::ColorConvertRGBtoHSV(v.x, v.y, v.z, h, s, val);
    h += dh; while (h < 0) h += 1.0f; while (h >= 1.0f) h -= 1.0f;
    float r, g, b;
    ImGui::ColorConvertHSVtoRGB(h, s, val, r, g, b);
    return ImGui::ColorConvertFloat4ToU32(ImVec4(r, g, b, 1.0f));
}

void SetAccentFamily(Theme& T, ImU32 accent, ImU32 deep, ImU32 soft, ImU32 a0, ImU32 a1, ImU32 a2) {
    T.accent = accent; T.accentDeep = deep; T.accentSoft = soft;
    T.aurora0 = a0; T.aurora1 = a1; T.aurora2 = a2;
    T.tabIconOn = Shade(soft, 1.35f);
    T.toggleAccentArgb = ToArgb(accent);
    T.sliderAccentArgb = ToArgb(accent);
    S().dotColor = accent;
}

} // namespace

void SetLanguage(Lang lang) { S().lang = lang; }
Lang GetLanguage() { return S().lang; }

const char* PresetName(Preset p) {
    if (S().lang == Lang::English) {
        switch (p) {
            case Preset::Purple:  return "Purple";
            case Preset::Blue:    return "Blue";
            case Preset::Green:   return "Green";
            case Preset::Red:     return "Red";
            case Preset::Orange:  return "Orange";
            case Preset::Mono:    return "Mono";
            case Preset::Clear:   return "Clear";
            case Preset::Glacier: return "Glacier";
            default:              return "";
        }
    }
    switch (p) {
        case Preset::Purple:  return "紫";
        case Preset::Blue:    return "蓝";
        case Preset::Green:   return "绿";
        case Preset::Red:     return "红";
        case Preset::Orange:  return "橙";
        case Preset::Mono:    return "黑白";
        case Preset::Clear:   return "白透明玻璃";
        case Preset::Glacier: return "冰川";
        default:              return "";
    }
}

Preset GetPreset() { return S().preset; }

void ApplyPreset(Preset p) {
    Theme& T = S().theme;
    S().preset = ((int)p >= 0 && (int)p < (int)Preset::Count_) ? p : Preset::Purple;
    // 玻璃底色 / 表面 先恢复默认 (深色磨砂), Clear 再覆盖
    {
        const Theme d;
        T.islandFallback = d.islandFallback; T.islandSurface = d.islandSurface;
        T.panelFallback  = d.panelFallback;  T.panelSurface  = d.panelSurface;
        T.cardFallback   = d.cardFallback;   T.cardSurface   = d.cardSurface;
        T.tabBarTint     = d.tabBarTint;
        T.textPrimary    = d.textPrimary;    T.textSecondary = d.textSecondary;  T.textMuted = d.textMuted;
        T.buttonText     = d.buttonText;     T.bgImageTint   = d.bgImageTint;    T.bgImageAlpha = d.bgImageAlpha;
        T.textShadowAlpha = d.textShadowAlpha;
        T.tabIconOff     = d.tabIconOff;
        T.trackArgb      = d.trackArgb;
        T.cardEdgeAlpha  = d.cardEdgeAlpha;
        T.flatIsland     = d.flatIsland;     T.flatPanel     = d.flatPanel;      T.flatCard = d.flatCard;
    }
    T.auroraAlpha = 0.60f;
    switch (p) {
        default:
        case Preset::Purple:
            SetAccentFamily(T, Rgb(139, 92, 246), Rgb(88, 50, 180), Rgb(180, 148, 255),
                            Rgb(139, 92, 246), Rgb(70, 130, 255), Rgb(236, 72, 153));
            break;
        case Preset::Blue:
            SetAccentFamily(T, Rgb(0, 145, 255), Rgb(20, 80, 200), Rgb(120, 190, 255),
                            Rgb(0, 145, 255), Rgb(90, 60, 255), Rgb(0, 220, 255));
            break;
        case Preset::Green:
            SetAccentFamily(T, Rgb(52, 199, 89), Rgb(20, 120, 60), Rgb(140, 235, 160),
                            Rgb(52, 199, 89), Rgb(0, 200, 200), Rgb(180, 230, 60));
            break;
        case Preset::Red:
            SetAccentFamily(T, Rgb(255, 69, 58), Rgb(160, 30, 60), Rgb(255, 150, 150),
                            Rgb(255, 69, 58), Rgb(255, 120, 40), Rgb(236, 72, 153));
            break;
        case Preset::Orange:
            SetAccentFamily(T, Rgb(255, 159, 10), Rgb(170, 90, 10), Rgb(255, 210, 120),
                            Rgb(255, 159, 10), Rgb(255, 80, 60), Rgb(255, 220, 80));
            break;
        case Preset::Mono:
            SetAccentFamily(T, Rgb(230, 230, 240), Rgb(80, 80, 95), Rgb(255, 255, 255),
                            Rgb(200, 200, 220), Rgb(140, 140, 170), Rgb(255, 255, 255));
            T.auroraAlpha = 0.35f;
            // 开关 / 滑块用中灰: 强调色接近纯白, 拿它当 "开" 的轨道色的话白拇指就看不见了
            T.toggleAccentArgb = 0xFF9C9CA8;
            T.sliderAccentArgb = 0xFF9C9CA8;
            break;
        case Preset::Clear:
            // 白透明清玻璃 (ytbl DrawPanel 的配方: 几乎无底色, 淡白表面, 靠折射 + 边缘高光出玻璃感)
            // 岛 / 面板 / Tab 指示器 / 极光 全白; 卡片 / 行 / 按钮 / 开关 / 滑块 / 呼吸点 / 激活图标 用强调色 (默认浅蓝)
            SetAccentFamily(T, Rgb(90, 174, 255), Rgb(255, 255, 255), Rgb(255, 255, 255),
                            Rgb(255, 255, 255), Rgb(220, 235, 255), Rgb(255, 255, 255));
            T.tabIconOn      = Rgb(90, 174, 255);
            T.tabIconOff     = IM_COL32(255, 255, 255, 200);   // 未选中的 Tab 图标: 白
            T.islandFallback = ImVec4(1.0f, 1.0f, 1.0f, 0.22f);
            T.islandSurface  = ImVec4(1.0f, 1.0f, 1.0f, 0.18f);
            T.panelFallback  = ImVec4(1.0f, 1.0f, 1.0f, 0.20f);
            T.panelSurface   = ImVec4(1.0f, 1.0f, 1.0f, 0.16f);
            // 选项行 / 卡片 / 按钮 这些 "组件玻璃" 用强调色的淡色玻璃 (岛和面板保持白)
            T.cardFallback   = ImVec4(90 / 255.0f, 174 / 255.0f, 1.0f, 0.22f);
            T.cardSurface    = ImVec4(90 / 255.0f, 174 / 255.0f, 1.0f, 0.20f);
            T.tabBarTint     = IM_COL32(255, 255, 255, 30);
            T.auroraAlpha    = 0.25f;
            T.trackArgb      = 0xFF687486;   // 浅色玻璃上半透明的轨道看不清: 用不透明的石板灰
            // 文字: 白 + 细投影 (浅色玻璃上保证可读)
            T.textPrimary    = IM_COL32(245, 248, 255, 255);
            T.textSecondary  = IM_COL32(215, 225, 245, 255);
            T.textMuted      = IM_COL32(170, 185, 210, 255);
            T.buttonText     = IM_COL32(255, 255, 255, 255);
            T.textShadowAlpha = 0.55f;
            S().clearMode    = true;
            break;
        case Preset::Glacier:
            // 冰川: 玻璃从 "偏紫的黑" 换成墨蓝, 强调色用薄荷青 (只在开关 / 滑块 / 指示器 / 图标上出现),
            // 极光压低饱和度和强度, 只做底下一层隐约的冷光; 文字用冷白, 次要文字用蓝灰
            SetAccentFamily(T, Rgb(48, 213, 192), Rgb(13, 104, 110), Rgb(160, 240, 228),
                            Rgb(32, 214, 190), Rgb(38, 104, 214), Rgb(104, 112, 232));
            T.auroraAlpha    = 0.42f;
            T.trackArgb      = 0x806E8096;   // 开关 / 滑块的轨道: 中性灰换成蓝灰
            T.tabIconOn      = Rgb(214, 255, 247);
            T.tabIconOff     = IM_COL32(104, 126, 150, 215);
            T.tabBarTint     = IM_COL32(3, 8, 14, 125);
            // 通透度: 底色和表面叠起来, 面板约 80% 不透明 (深色预设约 90%), 能隐约看到身后的画面;
            // 岛小、字也小, 留在约 90%
            T.islandFallback = ImVec4(0.016f, 0.031f, 0.055f, 0.86f);
            T.islandSurface  = ImVec4(0.035f, 0.075f, 0.120f, 0.30f);
            T.panelFallback  = ImVec4(0.016f, 0.031f, 0.055f, 0.68f);
            T.panelSurface   = ImVec4(0.035f, 0.075f, 0.120f, 0.38f);
            T.cardFallback   = ImVec4(0.040f, 0.085f, 0.130f, 0.46f);
            T.cardSurface    = ImVec4(0.080f, 0.150f, 0.225f, 0.26f);
            T.cardEdgeAlpha  = 0.55f;                          // 卡片描边别那么白那么硬
            T.textPrimary    = IM_COL32(232, 244, 250, 255);
            T.textSecondary  = IM_COL32(146, 170, 192, 255);
            T.textMuted      = IM_COL32(112, 134, 158, 255);
            T.buttonText     = IM_COL32(236, 253, 250, 255);   // 半透明薄荷玻璃叠在墨蓝上其实是深青, 用浅字
            // 平面回退 (Low / Vulkan) 也用墨蓝, 和玻璃档看起来是同一个主题 (默认值是偏紫的黑)
            T.flatIsland     = IM_COL32( 6, 12, 20, 246);
            T.flatPanel      = IM_COL32( 7, 14, 23, 244);
            T.flatCard       = IM_COL32(13, 26, 39, 215);
            break;
    }
    if (p != Preset::Clear) S().clearMode = false;
}

void ApplyAccent(ImU32 accent) {
    Theme& T = S().theme;
    if (S().clearMode) {
        // 白透明模式: 只换 "组件" 的颜色 (按钮 / 选项行 / 卡片玻璃 / 开关滑块 / 呼吸点 / 激活图标),
        // 岛 / 面板 / 极光 / 指示器保持白
        const ImVec4 c = ImGui::ColorConvertU32ToFloat4(accent);
        T.accent = accent;
        T.tabIconOn = accent;
        T.toggleAccentArgb = ToArgb(accent);
        T.sliderAccentArgb = ToArgb(accent);
        T.cardFallback = ImVec4(c.x, c.y, c.z, 0.22f);
        T.cardSurface  = ImVec4(c.x, c.y, c.z, 0.20f);
        S().dotColor = accent;
        return;
    }
    SetAccentFamily(T, accent, Shade(accent, 0.62f), Shade(accent, 1.45f),
                    accent, HueShift(accent, -0.10f), HueShift(accent, +0.10f));
}

// ---------------------------------------------------------------------------
// 生命周期
// ---------------------------------------------------------------------------
float Pt(float v) { return v * S().pt; }
float Dp(float v) { return ytbl::Dp(v); }
Theme&  GetTheme()  { return S().theme; }
Config& GetConfig() { return S().cfg; }
const IslandState& GetIsland() { return S().st; }
bool IsGlassAvailable() { return ytbl::IsInitialized(); }

void SetFonts(ImFont* textFont, ImFont* iconFont) {
    S().textFont = textFont;
    S().iconFont = iconFont;
}
void SetLabelFont(ImFont* labelFont) { S().labelFont = labelFont; }

void SetScreen(float screenW, float screenH) {
    State& s = S();
    const Config& c = s.cfg;
    if (screenW < 1.0f) screenW = 1.0f;
    if (screenH < 1.0f) screenH = 1.0f;
    s.sw = screenW; s.sh = screenH;
    const float ref = screenW < screenH ? screenW : screenH;
    s.pt = ref / (c.designShortSide > 1.0f ? c.designShortSide : 1264.0f);
    ytbl::SetDensity(s.pt * c.ytblDensityMul);

    s.iw  = c.collapsedWidthPt * s.pt;
    s.ih  = c.collapsedHeightPt * s.pt;
    s.icx = screenW * 0.5f;
    float islandTop = screenH * c.notchCenterYRatio - s.ih * 0.5f;
    const float minTop = 4.0f * s.pt;
    if (islandTop < minTop) islandTop = minTop;
    s.icy = islandTop + s.ih * 0.5f;

    const float margin = c.screenMarginPt * s.pt;
    s.mw = c.expandedWidthPt * s.pt;
    if (s.mw > screenW - margin * 2.0f) s.mw = screenW - margin * 2.0f;
    s.mh = c.expandedHeightPt * s.pt;
    // 面板在屏幕上居中. 岛固定在挖孔处 (notchCenterYRatio, 上面 s.icy 已按它算好):
    // 竖屏时面板离岛远一些, "从岛里展开" 的动画会把两者连起来
    if (s.mh > screenH - margin * 2.0f) s.mh = screenH - margin * 2.0f;
    if (s.mw < s.iw) s.mw = s.iw;
    if (s.mh < s.ih) s.mh = s.ih;
    const float islandBottom = s.icy + s.ih * 0.5f;
    float panelTop = c.panelBelowIsland ? islandBottom + margin : (screenH - s.mh) * 0.5f;
    // 面板太高、顶到岛的时候往下让, 不和岛重叠
    if (panelTop < islandBottom + margin) {
        panelTop = islandBottom + margin;
        if (panelTop + s.mh > screenH - margin) s.mh = screenH - margin - panelTop;
        if (s.mh < s.ih) s.mh = s.ih;
    }
    s.mx = screenW * 0.5f - s.mw * 0.5f;
    s.my = panelTop;
    s.st.pt = s.pt;
}

bool Init(float screenW, float screenH, ImFont* textFont, ImFont* iconFont, void* gfxDevice) {
    State& s = S();
    SetFonts(textFont, iconFont);
    SetScreen(screenW, screenH);
    ytbl::SetLightTheme(false);
    ytbl::SetBackdropEnabled(s.cfg.quality != Quality::Low);
    // 关了玻璃 (比如 Vulkan 后端没有 GL 上下文, 不能碰 GL): 直接走平面回退
    const bool ok = s.cfg.enableGlass ? ytbl::Init(gfxDevice) : false;
    // Surface 重建后组件里的 GL 无关, 但 ImGui 上下文换了, ID 也会变: 清掉持久组件
    s.toggles.clear();
    s.segs.clear();
    s.sliders.clear();
    s.buttons.clear();
    s.islandHeld = false;
    s.islandPress.Cancel();
    // 主题不在这里动: 默认的冰川在 S() 里只套一次, 运行时改过的主题在 Surface 重建后保持不变
    s.inited = true;
    return ok;
}

namespace {
// 字体和背景图都属于即将销毁的那个 ImGui / GL 上下文: 指针不能留着.
// 重建后 Init() 会重新给文字 / 图标字体, 标签字体和背景图要调用方自己再设一次 (见头文件)
void DropContextObjects(State& s) {
    s.toggles.clear();
    s.segs.clear();
    s.sliders.clear();
    s.buttons.clear();
    s.textFont = s.iconFont = s.labelFont = nullptr;
    s.bgTex = 0;
    s.inited = false;
}
}

void Shutdown() {
    if (ytbl::IsInitialized()) ytbl::Shutdown();
    DropContextObjects(S());
}

void ShutdownLostContext() {
    ytbl::ShutdownLostContext();
    DropContextObjects(S());
}

void NewFrame() {
    State& s = S();
    ytbl::ResetGlassJobs();
    ytbl::SetBackdropEnabled(s.cfg.quality != Quality::Low);
}

void SetOpen(bool open) { S().wantOpen = open; }
void Toggle() { S().wantOpen = !S().wantOpen; }
void SetTab(int index) {
    State& s = S();
    if (index < 0) index = 0;
    if (s.tabCount > 0 && index > s.tabCount - 1) index = s.tabCount - 1;   // 还没画过时由 BeginIsland 兜底
    // 面板开着时换页: 新一页淡入 + 从指示器滑过来的方向滑进来 (见 BeginIsland)
    if (index != s.tab && s.ca > 0.01f) { s.pageDir = index > s.tab ? 1.0f : -1.0f; s.pageT = 0.0f; }
    s.tab = index;
    if (s.ca <= 0.01f) s.tabPos.SnapTo((float)index);   // 面板没显示: 指示器直接到位, 不用滑
    else               s.tabPos.AnimateTo((float)index);
}
void SetCollapsedLabel(const char* label, const char* openLabel) {
    S().collapsedLabel = label ? label : "";
    S().openLabel = openLabel;   // nullptr = 套件自带的 "关闭" / "Close"
}
void SetBackgroundImage(ImTextureID tex, int widthPx, int heightPx) {
    State& s = S();
    s.bgTex = tex;
    s.bgTexW = widthPx > 0 ? widthPx : 1;
    s.bgTexH = heightPx > 0 ? heightPx : 1;
}
void SetTitle(const char* title) { S().title = title ? title : ""; }
void SetStatusDot(ImU32 color) { S().dotColor = color; }
void SetIslandCounters(int ally, int enemy, ImU32 allyColor, ImU32 enemyColor) {
    State& s = S();
    s.allyCount = ally;
    s.enemyCount = enemy < 0 ? 0 : enemy;
    s.allyColor = allyColor;
    s.enemyColor = enemyColor;
}

// ---------------------------------------------------------------------------
// 通用玻璃块
// ---------------------------------------------------------------------------
void GlassRect(ImDrawList* dl, const ImRect& r, float cornerPx,
               const ImVec4& fallback, const ImVec4& surface,
               float blurDp, float lensHeightDp, float lensAmountDp,
               float dispersion, float alpha, bool withAurora, bool capture) {
    if (r.GetWidth() < 1.0f || r.GetHeight() < 1.0f || alpha <= 0.002f) return;
    if (!ytbl::IsInitialized()) {
        const Theme& T = S().theme;
        FlatRRect(dl, r, WithAlpha(T.flatCard, alpha), WithAlpha(T.flatBorder, alpha), cornerPx, 0.6f);
        return;
    }
    if (withAurora && capture) Aurora(dl, r, cornerPx, alpha);
    ytbl::GlassParams p;
    p.useBackdrop = capture;
    p.shape = ytbl::GlassShape(cornerPx);
    p.effects.SetVibrancyEnabled(true);
    p.effects.SetBlurRadiusPx(Dp(blurDp));
    p.effects.SetLens(Dp(lensHeightDp), Dp(lensAmountDp), true, dispersion > 0.001f);
    p.effects.SetChromaticAberration(dispersion);
    p.backdropFallback = fallback;
    p.surfaceColor = surface;
    p.tintMode = 2.0f;
    p.alpha = alpha;
    p.hasHighlight = true;
    p.highlight = ytbl::Highlight(0.8f, 0.5f, S().theme.cardEdgeAlpha, ytbl::HighlightStyle::Default());
    p.hasInnerShadow = true;
    p.innerShadow = ytbl::InnerShadow(10.0f, 0.0f, 6.0f, 0x40000000, 0.6f);
    ytbl::DrawGlass(r, p, dl);
}

// ---------------------------------------------------------------------------
// 灵动岛主体
// ---------------------------------------------------------------------------
namespace {

// 岛 / 面板 的玻璃体. t: 0 = 岛参数 .. 1 = 面板参数 (开合动画途中取中间值)
void DrawBodyGlass(ImDrawList* dl, const ImRect& rect, float corner, float t, float alpha,
                   float pressP, const ImVec2& pressPos, float shadowP) {
    State& s = S();
    const Theme& T = s.theme;
    const float w = rect.GetWidth(), h = rect.GetHeight();
    if (w < 1.0f || h < 1.0f || alpha <= 0.002f) return;
    if (BigGlass()) {
        // 外阴影 (面板展开时压暗游戏画面)
        if (shadowP > 0.01f && T.panelShadowAlpha > 0.001f) {
            // 贴边处的不透明度取旧版 "5 层叠加" 合成后的值, 整体压暗程度不变; 只是把台阶换成平滑渐变
            static const float layerWeight[5] = { 25.0f / 36.0f, 16.0f / 36.0f, 9.0f / 36.0f, 4.0f / 36.0f, 1.0f / 36.0f };
            const float k = T.panelShadowAlpha * shadowP * alpha;
            float through = 1.0f;
            for (float lw : layerWeight) through *= 1.0f - Clamp01(k * lw);
            SoftShadow(dl, ImRect(ImVec2(rect.Min.x, rect.Min.y + Dp(4.0f)), ImVec2(rect.Max.x, rect.Max.y + Dp(4.0f))),
                       corner, Dp(24.0f), 1.0f - through);
        }
        // 岛只有 99pt 高, 光斑会整个飘到计数的数字底下 (红字压在蓝光上对比度掉一半): 岛上的极光压到六成, 面板不变
        Aurora(dl, rect, corner, alpha * Lerpf(0.6f, 1.0f, t));
        ytbl::GlassParams g;
        g.shape = ytbl::GlassShape(corner);
        g.effects.SetVibrancyEnabled(true);
        g.effects.SetBlurRadiusPx(Dp(Lerpf(T.islandBlurDp, T.panelBlurDp, t)));
        const float disp = Lerpf(T.islandDispersion, T.panelDispersion, t);
        g.effects.SetLens(Dp(Lerpf(T.islandLensHeightDp, T.panelLensHeightDp, t)),
                          Dp(Lerpf(T.islandLensAmountDp, T.panelLensAmountDp, t)),
                          true, disp > 0.001f);
        g.effects.SetChromaticAberration(disp);
        g.backdropFallback = LerpC(T.islandFallback, T.panelFallback, t);
        g.surfaceColor = LerpC(T.islandSurface, T.panelSurface, t);
        g.tintMode = 2.0f;
        g.alpha = alpha;
        g.hasHighlight = true;
        g.highlight = ytbl::Highlight(Lerpf(0.7f, 0.9f, t), 0.6f, 0.7f, ytbl::HighlightStyle::Default());
        g.hasInnerShadow = true;
        g.innerShadow = ytbl::InnerShadow(Lerpf(8.0f, 16.0f, t), 0.0f, Lerpf(4.0f, 10.0f, t), 0x59000000, 0.7f);
        if (pressP > 0.001f) {
            g.ihProgress = pressP * s.islandPress.intensityScale_;
            g.ihX = Clampf(pressPos.x, 0.0f, w);
            g.ihY = Clampf(pressPos.y, 0.0f, h);
        }
        ytbl::DrawGlass(rect, g, dl);
    } else {
        const ImU32 fill = t > 0.5f ? T.flatPanel : T.flatIsland;
        FlatRRect(dl, rect, WithAlpha(fill, alpha), WithAlpha(T.flatBorder, alpha), corner, 0.8f);
        dl->AddLine(ImVec2(rect.Min.x + corner, rect.Min.y + 1.2f),
                    ImVec2(rect.Max.x - corner, rect.Min.y + 1.2f), WithAlpha(IM_COL32(255, 255, 255, 14), alpha), 0.7f);
    }
}

void ScaleRect(ImVec2& a, ImVec2& b, float sc) {
    const ImVec2 c((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
    a = ImVec2(c.x + (a.x - c.x) * sc, c.y + (a.y - c.y) * sc);
    b = ImVec2(c.x + (b.x - c.x) * sc, c.y + (b.y - c.y) * sc);
}

} // namespace

bool BeginIsland(const char* id, const TabDesc* tabs, int tabCount) {
    State& s = S();
    const Theme& T = s.theme;
    const Config& C = s.cfg;
    const bool en = s.lang == Lang::English;   // 套件自带的文字用哪种语言
    IM_ASSERT(!s.inIsland && "BeginIsland/EndIsland 不匹配");
    s.inIsland = true;
    // 每帧按当前 Config 重算一次几何 (只是几十次浮点运算): 运行时改 GetConfig() 里的尺寸立刻生效
    if (!s.inited || s.sw < 1.0f || s.sh < 1.0f) {
        const ImVec2 ds = ImGui::GetIO().DisplaySize;
        SetScreen(ds.x, ds.y);
    } else {
        SetScreen(s.sw, s.sh);
    }
    if (tabCount < 1) tabCount = 1;
    if (tabCount > 12) tabCount = 12;
    s.tabCount = tabCount;
    if (s.tab > tabCount - 1) s.tab = tabCount - 1;
    // 指示器的目标始终跟着当前 Tab (SetTab 越界 / Tab 数变少时, 旧版指示器会滑到面板外面)
    if (s.tabPos.target != (float)s.tab) {
        if (s.ca <= 0.01f) s.tabPos.SnapTo((float)s.tab);
        else               s.tabPos.AnimateTo((float)s.tab);
    }

    ImGui::PushID(id);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    s.dl = dl;

    // ---- 时间 / 弹簧 ----
    float dt = ImGui::GetIO().DeltaTime;
    if (!(dt > 0.0f) || dt > 0.1f) dt = 1.0f / 60.0f;
    s.dt = dt;
    s.time += (double)dt;
    s.pulse = ((float)sin(s.time * 2.0) + 1.0f) * 0.5f;

    s.open.dampingRatio = C.openDamping;  s.open.stiffness = C.openStiffness;
    s.tabPos.dampingRatio = C.tabDamping; s.tabPos.stiffness = C.tabStiffness;
    s.open.AnimateTo(s.wantOpen ? 1.0f : 0.0f);
    s.open.Step(dt);
    s.tabPos.Step(dt);
    if (s.pageT < 1.0f) { s.pageT += dt / 0.18f; if (s.pageT > 1.0f) s.pageT = 1.0f; }
    if (s.islandPress.IsAnimating() || s.islandPress.IsHighlightVisible()) s.islandPress.Step(dt);

    const float p = Clampf(s.open.value, -0.04f, 1.08f);   // 允许轻微过冲
    const float p01 = Clamp01(p);
    // 默认 "从岛里展开": 岛留在原地, 面板玻璃体从岛的矩形形变到屏幕中央的面板矩形
    const bool fromIsland = C.floatingFromIsland;
    // 内容透明度: 从岛里展开时玻璃体长到一半内容才开始淡入, 长到九成时已经全显 (最后那一小段只是玻璃在落定;
    // 旧版要等弹簧走完才全显, 字一直是虚的). 收回时内容先淡出, 再缩回去. 原地缩放那档快速淡入
    const float ca = !fromIsland ? Clamp01(p * 1.6f) : Clamp01((p01 - 0.50f) / 0.40f);
    s.ca = ca;
    s.bodyCa = ca;

    // ---- 几何 ----
    const ImVec2 cMin(s.icx - s.iw * 0.5f, s.icy - s.ih * 0.5f);
    const ImVec2 cMax(s.icx + s.iw * 0.5f, s.icy + s.ih * 0.5f);
    const float pressP = s.islandPress.GetPressProgress();
    ImRect islandRect, panelRect;
    float islandCorner = s.ih * 0.5f;
    float panelCorner = C.expandedCornerPt * s.pt;
    float panelAlpha = 1.0f;
    {
        ImVec2 a = cMin, b = cMax;
        if (pressP > 0.001f) ScaleRect(a, b, 1.0f - 0.05f * pressP);
        islandRect = ImRect(a, b);
        if (fromIsland) {
            // 面板: 从岛的矩形形变到 SetScreen 算好的面板矩形 (位置 / 大小 / 圆角一起插值, 弹簧可过冲).
            // 贴近岛的最后一小段才淡掉 —— 那时它只比岛大一圈, 而且压在岛的下面 (见下面的绘制顺序), 看不出消失
            const ImVec2 eMin(s.mx, s.my), eMax(s.mx + s.mw, s.my + s.mh);
            panelRect = ImRect(LerpV(cMin, eMin, p), LerpV(cMax, eMax, p));
            panelCorner = Lerpf(s.ih * 0.5f, C.expandedCornerPt * s.pt, p01);
            panelAlpha = Clamp01(p01 / 0.05f);
        } else {
            // 旧版: 屏幕居中, 弹簧缩放 0.86 -> 1 (可过冲), 透明度快速淡入
            const float sc = Lerpf(0.86f, 1.0f, p);
            const float pw = s.mw * sc, ph = s.mh * sc;
            const ImVec2 pc(s.mx + s.mw * 0.5f, s.my + s.mh * 0.5f);   // SetScreen 算好的面板位置 (居中, 岛太高时下让)
            panelRect = ImRect(ImVec2(pc.x - pw * 0.5f, pc.y - ph * 0.5f), ImVec2(pc.x + pw * 0.5f, pc.y + ph * 0.5f));
            panelAlpha = Clamp01(p * 1.8f);
        }
    }
    const ImVec2 pressPos(s.islandPress.GetPointerX(), s.islandPress.GetPointerY());

    // ---- 玻璃体: 展开的面板 + 常驻的岛 ----
    // 先画面板、后画岛: 面板是从岛的底下涌出来 / 缩回去的, 岛的轮廓和数字全程清楚.
    // (旧版反过来, 开合的头尾几帧岛被半透明的面板盖住, 透过面板看到的是一个被折射糊掉的岛)
    if (fromIsland) {
        if (panelAlpha > 0.002f) DrawBodyGlass(dl, panelRect, panelCorner, p01, panelAlpha, 0.0f, pressPos, p01);
    } else if (p > 0.01f) {
        DrawBodyGlass(dl, panelRect, panelCorner, 1.0f, panelAlpha, 0.0f, pressPos, p01);
    }
    DrawBodyGlass(dl, islandRect, islandCorner, 0.0f, 1.0f, pressP, pressPos, 0.0f);

    const ImRect& rect = panelRect;
    const float w = rect.GetWidth(), h = rect.GetHeight();
    const float corner = panelCorner;

    // ---- 面板背景图 (水印): 玻璃之上, 内容之下, 随展开淡入 ----
    if (s.bgTex != 0 && ca > 0.01f && T.bgImageAlpha > 0.002f) {
        const float side = (w < h ? w : h) * T.bgImageScale;
        const float aspect = (float)s.bgTexW / (float)s.bgTexH;
        const float iw2 = aspect >= 1.0f ? side : side * aspect;
        const float ih2 = aspect >= 1.0f ? side / aspect : side;
        const ImVec2 c((rect.Min.x + rect.Max.x) * 0.5f, (rect.Min.y + rect.Max.y) * 0.5f);
        ImU32 tint = T.bgImageTint;
        if (tint == 0) {
            const float glassLuma = 0.299f * T.panelFallback.x + 0.587f * T.panelFallback.y + 0.114f * T.panelFallback.z;
            tint = glassLuma > 0.6f ? IM_COL32(20, 34, 58, 255) : IM_COL32(255, 255, 255, 255);
        }
        dl->PushClipRect(rect.Min, rect.Max, true);
        dl->AddImage(s.bgTex, ImVec2(c.x - iw2 * 0.5f, c.y - ih2 * 0.5f), ImVec2(c.x + iw2 * 0.5f, c.y + ih2 * 0.5f),
                     ImVec2(0, 0), ImVec2(1, 1), WithAlpha(tint, T.bgImageAlpha * ca * panelAlpha));
        dl->PopClipRect();
    }

    // ---- 岛上内容: 计数, 或 呼吸点 + 文字 + 菜单/关闭图标 (岛常驻, 一直可见) ----
    {
        const float cx = (islandRect.Min.x + islandRect.Max.x) * 0.5f;
        const float cy = (islandRect.Min.y + islandRect.Max.y) * 0.5f;
        const bool showClose = p01 > 0.5f;
        if (s.allyCount >= 0) {
            // 左: 己方剩余 (绿)   右: 敌方剩余 (红).  只有数字, 没有点, 没有 菜单/关闭 提示
            const float nsz = s.ih * 0.55f;
            char ab[16], eb[16];
            snprintf(ab, sizeof(ab), "%d", s.allyCount);
            snprintf(eb, sizeof(eb), "%d", s.enemyCount);
            const float inset = s.ih * 0.30f;
            const ImVec2 ts = TF()->CalcTextSizeA(nsz, FLT_MAX, 0.0f, ab);
            Text(dl, nsz, ImVec2(islandRect.Min.x + inset, cy - ts.y * 0.5f), s.allyColor, ab);
            TextRight(dl, nsz, ImVec2(islandRect.Max.x - inset, cy), s.enemyColor, eb);
        } else {
            const float dr = s.ih * 0.13f;
            const float pulseR = dr * (1.0f + 0.35f * s.pulse);
            const ImVec2 dotC(cx - s.iw * 0.30f, cy);
            dl->AddCircleFilled(dotC, dr, WithAlpha(s.dotColor, 0.8f));
            dl->AddCircle(dotC, pulseR, WithAlpha(s.dotColor, 0.22f * (1.0f - s.pulse)), 24, 1.0f);
            Icon(dl, showClose ? "\xef\x80\x8d" /* XMARK */ : "\xef\x83\x89" /* BARS */,
                 ImVec2(cx + s.iw * 0.30f, cy), s.ih * 0.48f,
                 WithAlpha(showClose ? IM_COL32(255, 110, 110, 255) : T.accentSoft, 0.85f));
            TextCentered(dl, s.ih * 0.28f, ImVec2(cx, cy),
                         WithAlpha(T.textPrimary, 0.63f + 0.24f * s.pulse),
                         showClose ? (s.openLabel ? s.openLabel : (en ? "Close" : "关闭"))
                                   : (s.collapsedLabel ? s.collapsedLabel : (en ? "Menu" : "菜单")));
        }
    }

    // 形变途中玻璃体比最终面板小, 内容按固定尺寸排版会伸到外面: 裁在玻璃体内 (EndIsland 里弹出).
    // 稳定展开后不裁, 和以前一样.
    s.clipPushed = ca > 0.01f && p01 < 0.999f;
    if (s.clipPushed) dl->PushClipRect(rect.Min, rect.Max, true);

    // ---- 面板顶栏 ----
    const float headerH = s.ih;
    // Tab 栏宽度按设计宽度算 (不是被屏幕夹窄之后的面板宽度): 竖屏时面板变窄, Tab 栏和图标的大小保持不变
    float tbw = C.expandedWidthPt * s.pt * C.tabBarWidthRatio;
    if (tbw > s.mw * 0.3f) tbw = s.mw * 0.3f;
    if (ca > 0.01f) {
        const float hy = rect.Min.y + headerH * 0.5f;
        const float dr = s.ih * 0.13f;
        const float pulseR = dr * (1.0f + 0.35f * s.pulse);
        const ImVec2 dotC(rect.Min.x + tbw * 0.5f, hy);   // 和下面 Tab 图标同一条竖轴
        dl->AddCircleFilled(dotC, dr, WithAlpha(s.dotColor, 0.85f * ca));
        dl->AddCircle(dotC, pulseR, WithAlpha(s.dotColor, 0.22f * (1.0f - s.pulse) * ca), 24, 1.0f);
        Text(dl, headerH * 0.34f, ImVec2(dotC.x + dr * 2.6f, hy - headerH * 0.34f * 0.55f),
             WithAlpha(T.textPrimary, ca), s.title ? s.title : (en ? "Liquid Island" : "液态灵动岛"));
        // 顶部装饰线
        dl->AddRectFilled(ImVec2(rect.Min.x + corner, rect.Min.y),
                          ImVec2(rect.Max.x - corner, rect.Min.y + 2.0f * s.pt),
                          WithAlpha(T.accent, 0.55f * ca));
        // 关闭按钮 (可选; 平时开关靠点岛, 默认不显示)
        if (C.showCloseButton) {
            const float xsz = headerH * 0.42f;
            const ImVec2 xC(rect.Max.x - corner * 0.5f - xsz * 0.9f, hy);
            const ImRect xRect(ImVec2(xC.x - headerH * 0.5f, rect.Min.y), ImVec2(xC.x + headerH * 0.5f, rect.Min.y + headerH));
            bool xHot = false;
            if (ca > 0.5f) {
                ImGui::SetCursorScreenPos(xRect.Min);
                if (ImGui::InvisibleButton("##li_close", ImVec2(headerH, headerH))) s.wantOpen = false;
                xHot = ImGui::IsItemActive();
            }
            Icon(dl, "\xef\x80\x8d" /* ICON_FA_XMARK */, xC, xsz,
                 WithAlpha(xHot ? IM_COL32(255, 140, 140, 255) : IM_COL32(255, 100, 100, 220), ca));
        }
        // 顶栏下分割线
        dl->AddLine(ImVec2(rect.Min.x + corner * 0.6f, rect.Min.y + headerH),
                    ImVec2(rect.Max.x - corner * 0.6f, rect.Min.y + headerH),
                    WithAlpha(T.divider, ca), 0.7f);
    }

    // ---- 左侧竖排 Tab ----
    ImRect content(ImVec2(rect.Min.x + tbw, rect.Min.y + headerH), rect.Max);
    if (ca > 0.01f) {
        const float tbsz = tbw * 0.78f;
        const float icsz = tbsz * 0.50f;
        const float tbr  = tbsz * 0.30f;
        const float y0 = rect.Min.y + headerH;
        const ImRect barRect(ImVec2(rect.Min.x, y0), ImVec2(rect.Min.x + tbw, rect.Max.y));
        dl->AddRectFilled(barRect.Min, barRect.Max, WithAlpha(T.tabBarTint, ca), corner,
                          ImDrawFlags_RoundCornersBottomLeft);
        dl->AddLine(ImVec2(barRect.Max.x, y0 + tbr), ImVec2(barRect.Max.x, rect.Max.y - corner),
                    WithAlpha(T.divider, ca), 0.7f);

        const float gap = tbsz * 1.42f;
        const float start = y0 + Pt(18.0f) + tbsz * 0.5f;   // 第一个指示器的上沿 = 内容区的上边距 (18pt), 和右边的页标题齐平
        const float tcx = rect.Min.x + tbw * 0.5f;

        // 玻璃指示器 (弹簧滑动). 滑得快的时候顺着方向拉长一点、收窄一点, 到位后弹回方形 —— 和 ytbl 的拇指一个脾气
        const float indY = start + s.tabPos.value * gap;
        const float stretch = Clampf(fabsf(s.tabPos.velocity) * 0.012f, 0.0f, 0.16f);   // velocity 的单位是 Tab/秒
        const float indHW = tbsz * 0.5f * (1.0f - stretch * 0.35f), indHH = tbsz * 0.5f * (1.0f + stretch);
        const ImRect indRect(ImVec2(tcx - indHW, indY - indHH), ImVec2(tcx + indHW, indY + indHH));
        if (BigGlass()) {
            const ImVec4 deep = ImGui::ColorConvertU32ToFloat4(T.accentDeep);
            ytbl::GlassParams g;
            g.shape = ytbl::GlassShape(tbr);
            g.effects.SetVibrancyEnabled(true);
            g.effects.SetBlurRadiusPx(Dp(4.0f));
            g.effects.SetLens(Dp(8.0f), Dp(10.0f), false, true);
            g.effects.SetChromaticAberration(0.5f);
            g.backdropFallback = ImVec4(deep.x, deep.y, deep.z, 0.55f);
            g.surfaceColor = ImVec4(deep.x, deep.y, deep.z, 0.70f);
            g.tintMode = 2.0f;
            g.alpha = ca;
            g.hasHighlight = true;
            g.highlight = ytbl::Highlight(0.8f, 0.5f, 0.8f, ytbl::HighlightStyle::Default());
            g.hasInnerShadow = true;
            g.innerShadow = ytbl::InnerShadow(6.0f, 0.0f, 3.0f, 0x40000000, 0.6f);
            ytbl::DrawGlass(indRect, g, dl);
        } else {
            // 平面回退也跟主题走 (旧版写死成紫色, 换成冰川之后是一块紫方块). Clear 的 accentDeep 是白的, 压淡一些
            FlatRRect(dl, indRect, WithAlpha(T.accentDeep, (s.clearMode ? 0.24f : 0.76f) * ca), 0, tbr);
        }
        // 左侧指示条
        const float bh = tbsz * 0.48f;
        dl->AddRectFilled(ImVec2(rect.Min.x + 3.0f * s.pt, indY - bh * 0.5f),
                          ImVec2(rect.Min.x + 7.0f * s.pt, indY + bh * 0.5f),
                          WithAlpha(T.accent, ca), 4.0f * s.pt);

        // 放不放得下按最终的面板算 (不是开合途中还在长的那块玻璃): 图标由上面的裁剪矩形随面板一起露出来,
        // 不会随着面板变高一个一个蹦出来
        const float tabLimit = (fromIsland ? rect.Min.y + s.mh : rect.Max.y) - C.expandedCornerPt * s.pt * 0.5f;
        int shownTabs = 0;
        for (int i = 0; i < tabCount; ++i) {
            const float tcy = start + i * gap;
            if (tcy + tbsz * 0.5f > tabLimit) break;
            shownTabs = i + 1;
            const bool act = (s.tab == i);
            bool hot = false;
            if (ca > 0.5f) {
                // 整格都能点 (Tab 栏整宽 x 一格的间距), 不只是图标那一小块
                ImGui::PushID(i);
                ImGui::SetCursorScreenPos(ImVec2(rect.Min.x, ImMax(y0, tcy - gap * 0.5f)));
                if (ImGui::InvisibleButton("##li_tab", ImVec2(tbw, gap))) SetTab(i);
                hot = ImGui::IsItemActive();
                ImGui::PopID();
            }
            ImU32 icol = act ? T.tabIconOn : T.tabIconOff;
            if (hot && !act) icol = T.accentSoft;
            Icon(dl, tabs ? tabs[i].icon : nullptr, ImVec2(tcx, tcy), icsz, WithAlpha(icol, ca));
        }
        // 放不下的 Tab 既不画也点不到, 当前页不能停在它们上面 (否则指示器会滑到面板外面)
        if (shownTabs > 0 && s.tab > shownTabs - 1) SetTab(shownTabs - 1);
    }

    // ---- 换页过渡: 新一页淡入, 同时从指示器滑过来的方向滑进来一小段 ----
    if (s.pageT < 1.0f) {
        const float pe = 1.0f - (1.0f - s.pageT) * (1.0f - s.pageT);   // 先快后慢
        const float slide = (1.0f - pe) * Pt(14.0f) * s.pageDir;
        content.Min.y += slide;
        content.Max.y += slide;
        s.ca = ca * (0.25f + 0.75f * pe);
    }

    // ---- 岛的点击: 开 / 关切换 ----
    ImGui::SetCursorScreenPos(cMin);
    ImGui::InvisibleButton("##li_island", ImVec2(s.iw > 1 ? s.iw : 1, s.ih > 1 ? s.ih : 1));
    {
        const bool held = ImGui::IsItemActive();
        if (ImGui::IsItemClicked()) s.wantOpen = !s.wantOpen;
        if (held) {
            const ImVec2 mp = ImGui::GetIO().MousePos;
            if (!s.islandHeld) s.islandPress.Press(mp.x - islandRect.Min.x, mp.y - islandRect.Min.y);
            else               s.islandPress.Move(mp.x - islandRect.Min.x, mp.y - islandRect.Min.y);
        } else if (s.islandHeld) {
            s.islandPress.Release();
        }
        s.islandHeld = held;
    }

    // ---- 状态快照 ----
    s.st.open = s.wantOpen;
    s.st.progress = p;
    s.st.contentAlpha = s.ca;
    s.st.tab = s.tab;
    s.st.rect = rect;
    s.st.panelTarget = ImRect(ImVec2(s.mx, s.my), ImVec2(s.mx + s.mw, s.my + s.mh));
    s.st.islandBase = ImRect(cMin, cMax);
    s.st.island = islandRect;
    s.st.content = content;
    s.st.pt = s.pt;
    return ca > 0.01f;
}

void EndIsland() {
    State& s = S();
    IM_ASSERT(s.inIsland && "EndIsland 没有配对的 BeginIsland");
    const Config& C = s.cfg;
    if (s.clipPushed) {
        if (s.dl) s.dl->PopClipRect();
        s.clipPushed = false;
    }
    if (s.bodyCa > 0.5f) {
        // 面板本体吸收点击 (在所有内容组件之后提交, 所以只接管没人要的区域)
        const ImRect& r = s.st.rect;
        const ImVec2 sz(r.GetWidth() > 1 ? r.GetWidth() : 1, r.GetHeight() > 1 ? r.GetHeight() : 1);
        ImGui::SetCursorScreenPos(r.Min);
        ImGui::InvisibleButton("##li_absorb", sz);
        if (C.closeOnTapOutside) {
            const ImVec2 wp = ImGui::GetWindowPos();
            const ImVec2 ws = ImGui::GetWindowSize();
            if (ws.x > 1.0f && ws.y > 1.0f) {
                ImGui::SetCursorScreenPos(wp);
                if (ImGui::InvisibleButton("##li_outside", ws)) s.wantOpen = false;
            }
        }
    }
    ImGui::PopID();
    s.inIsland = false;
    s.dl = nullptr;
}

// ---------------------------------------------------------------------------
// 布局
// ---------------------------------------------------------------------------
ImRect Layout::Row(float heightPt) {
    const float h = heightPt * S().pt;
    ImRect r(ImVec2(area.Min.x, y), ImVec2(area.Max.x, y + h));
    y += h + gapPt * S().pt;
    return r;
}

void Layout::Space(float heightPt) { y += heightPt * S().pt; }

void Layout::Grid(int cols, float heightPt, float colGapPt, ImRect* out, int n) {
    if (cols < 1) cols = 1;
    const float pt = S().pt;
    const float h = heightPt * pt;
    const float cg = colGapPt * pt;
    const float cw = (area.GetWidth() - cg * (cols - 1)) / (float)cols;
    int rows = 0;
    for (int i = 0; i < n; ++i) {
        const int row = i / cols, col = i % cols;
        const float x = area.Min.x + col * (cw + cg);
        const float yy = y + row * (h + gapPt * pt);
        out[i] = ImRect(ImVec2(x, yy), ImVec2(x + cw, yy + h));
        rows = row + 1;
    }
    y += rows * (h + gapPt * pt);
}

Layout ContentLayout(float padPt) {
    State& s = S();
    Layout L;
    const float pad = padPt * s.pt;
    L.area = ImRect(ImVec2(s.st.content.Min.x + pad, s.st.content.Min.y + pad),
                    ImVec2(s.st.content.Max.x - pad, s.st.content.Max.y - pad));
    L.y = L.area.Min.y;
    L.gapPt = 12.0f;
    return L;
}

// ---------------------------------------------------------------------------
// 内容区组件
// ---------------------------------------------------------------------------
namespace {

// 卡片 / 行 的玻璃: High 捕获, Medium/Low 不捕获 (GlassRect 内部处理无 GLES 的平面回退)
void CardGlass(ImDrawList* dl, const ImRect& r, float cornerPx, float alpha) {
    const Theme& T = S().theme;
    GlassRect(dl, r, cornerPx, T.cardFallback, T.cardSurface,
              T.cardBlurDp, T.cardLensHeightDp, T.cardLensAmountDp, T.cardDispersion,
              alpha, false, SmallGlass());
}

// 行 (ToggleRow / ValueRow / SliderRow) 共用的版式:
// 左右内边距 22pt (开关上下各留 18pt, 左右只留 14pt 的话像被挤到角上), 圆角和卡片一样 18pt
const float kRowPadPt = 22.0f, kRowCornerPt = 18.0f;
const float kRowLabelK = 0.40f;    // 行标签字号 / 行高
const float kButtonTextK = 0.44f;  // 按钮文字字号 / 按钮高 (和行标签差不多大; 旧版按钮字比它上面的行标签还小)

// 无 GLES 时的平面开关
void FlatToggle(ImDrawList* dl, const ImVec2& pos, float trackW, float trackH, float v, float alpha) {
    const Theme& T = S().theme;
    const ImU32 off = ytbl::ToImU32(T.trackArgb);
    const ImU32 on  = ytbl::ToImU32(T.toggleAccentArgb);
    const ImVec4 a = ImGui::ColorConvertU32ToFloat4(off), b = ImGui::ColorConvertU32ToFloat4(on);
    const ImVec4 m = LerpC(a, b, v);
    dl->AddRectFilled(pos, ImVec2(pos.x + trackW, pos.y + trackH),
                      WithAlpha(ImGui::ColorConvertFloat4ToU32(m), alpha), trackH * 0.5f);
    const float r = trackH * 0.42f;
    const float cx = Lerpf(pos.x + trackH * 0.5f, pos.x + trackW - trackH * 0.5f, v);
    dl->AddCircleFilled(ImVec2(cx, pos.y + trackH * 0.5f), r, WithAlpha(IM_COL32(255, 255, 255, 255), alpha));
}

} // namespace

void PageTitle(Layout& L, const char* title) {
    State& s = S();
    ImDrawList* dl = s.dl ? s.dl : ImGui::GetWindowDrawList();
    const float tsz = Pt(46.0f);
    const ImRect r = L.Row(52.0f);
    Text(dl, tsz, ImVec2(r.Min.x + Pt(6.0f), r.Min.y), WithAlpha(s.theme.textPrimary, s.ca), title);
    Divider(L);
}

void Divider(Layout& L) {
    State& s = S();
    ImDrawList* dl = s.dl ? s.dl : ImGui::GetWindowDrawList();
    const ImRect r = L.Row(2.0f);
    dl->AddLine(ImVec2(r.Min.x, r.Min.y), ImVec2(r.Max.x, r.Min.y), WithAlpha(s.theme.divider, s.ca), 0.7f);
    L.Space(6.0f);
}

void Card(const char* id, const ImRect& r, const char* icon, const char* label, const char* value, ImU32 valueColor) {
    State& s = S();
    const Theme& T = s.theme;
    ImDrawList* dl = s.dl ? s.dl : ImGui::GetWindowDrawList();
    const float ca = s.ca;
    if (ca <= 0.01f || r.GetWidth() < 2.0f || r.GetHeight() < 2.0f) return;
    (void)id;
    const float w = r.GetWidth(), h = r.GetHeight();
    CardGlass(dl, r, Pt(18.0f), ca);
    // 图标居中放在左边那个 h x h 的方块里, 文字紧跟在它右边, 整体对着卡片的水平中线.
    // (旧版按卡片宽度的百分比摆: 卡片一宽, 图标离文字比离卡片边还远, 而且比文字高出一截)
    const float icx = r.Min.x + ImMin(h * 0.50f, w * 0.22f);
    const float tx  = r.Min.x + ImMin(h * 0.87f, w * 0.40f);
    Icon(dl, icon, ImVec2(icx, r.Min.y + h * 0.50f), h * 0.35f, WithAlpha(valueColor, 0.75f * ca));
    LabelLeft(dl, h * 0.22f, ImVec2(tx, r.Min.y + h * 0.32f), WithAlpha(T.textSecondary, ca), label);
    Text(dl, h * 0.30f, ImVec2(tx, r.Min.y + h * 0.49f), WithAlpha(T.textPrimary, 0.94f * ca), value);
}

bool ToggleRow(const char* id, const ImRect& r, const char* icon, const char* label, bool* value) {
    State& s = S();
    const Theme& T = s.theme;
    ImDrawList* dl = s.dl ? s.dl : ImGui::GetWindowDrawList();
    const float ca = s.ca;
    if (ca <= 0.01f || r.GetWidth() < 2.0f || r.GetHeight() < 2.0f || !value) return false;
    const float h = r.GetHeight();
    const float pad = Pt(kRowPadPt);
    CardGlass(dl, r, Pt(kRowCornerPt), ca);

    const float isz = h * 0.44f;
    Icon(dl, icon, ImVec2(r.Min.x + pad + isz * 0.6f, r.Min.y + h * 0.5f), isz, WithAlpha(T.accentSoft, 0.85f * ca));
    LabelLeft(dl, h * kRowLabelK, ImVec2(r.Min.x + pad + isz * 1.7f, r.Min.y + h * 0.5f),
              WithAlpha(T.textPrimary, 0.92f * ca), label);

    bool changed = false;
    ImGui::PushID(id);
    const ImGuiID key = ImGui::GetID("toggle");
    const float trackW = ytbl::LiquidToggle::TrackWidthPx();
    const float trackH = ytbl::LiquidToggle::TrackHeightPx();
    const ImVec2 tpos(r.Max.x - pad - trackW, r.Min.y);
    const bool interactive = ca > 0.5f;   // 淡入淡出过半之前只画不收输入
    if (ytbl::IsInitialized()) {
        // 玻璃开关全程都画 (跟着内容透明度淡), 不再在 ca = 0.5 处从平面开关突变成玻璃开关
        auto ins = s.toggles.try_emplace(key);
        ytbl::LiquidToggle& t = ins.first->second;
        t.accentColor = T.toggleAccentArgb;
        t.trackColor = T.trackArgb;
        t.opaqueTrack = false;   // 关着的开关退到后面去: 轨道按主题给的透明度画, 和滑块没填满的那段是同一种底
        t.alpha = ca;
        t.enabled = interactive;
        if (ins.second) t.SetSelected(*value, false);   // 第一次出现: 直接到位, 不从 "关" 滑过来
        else if (t.selected != *value && !t.touchActive) t.SetSelected(*value, true);
        ImGui::SetCursorScreenPos(tpos);
        changed = t.Draw(ImVec2(trackW, h));
        *value = t.selected;
    } else {
        if (interactive) {
            ImGui::SetCursorScreenPos(tpos);
            if (ImGui::InvisibleButton("##ft", ImVec2(trackW, h))) { *value = !*value; changed = true; }
        }
        FlatToggle(dl, ImVec2(tpos.x, r.Min.y + (h - trackH) * 0.5f), trackW, trackH, *value ? 1.0f : 0.0f, ca);
    }
    // 整行都能点. 在开关之后提交, 所以开关自己的区域归开关, 其余 (文字 / 两侧边距) 归这里
    if (interactive) {
        ImGui::SetCursorScreenPos(r.Min);
        if (ImGui::InvisibleButton("##row", r.GetSize())) {
            *value = !*value;
            changed = true;
            auto it = s.toggles.find(key);
            if (it != s.toggles.end()) it->second.SetSelected(*value, true);
        }
        // 按在行上 (开关以外的地方) 时整行微微提亮: 松手才翻转, 按下的那一刻要有个回应
        if (ImGui::IsItemActive())
            dl->AddRectFilled(r.Min, r.Max, WithAlpha(IM_COL32(255, 255, 255, 24), ca), Pt(kRowCornerPt));
    }
    ImGui::PopID();
    return changed;
}

bool ValueRow(const char* id, const ImRect& r, const char* icon, const char* label, const char* value) {
    State& s = S();
    const Theme& T = s.theme;
    ImDrawList* dl = s.dl ? s.dl : ImGui::GetWindowDrawList();
    const float ca = s.ca;
    if (ca <= 0.01f || r.GetWidth() < 2.0f || r.GetHeight() < 2.0f) return false;
    const float h = r.GetHeight();
    const float pad = Pt(kRowPadPt);

    bool clicked = false, held = false;
    if (ca > 0.5f) {
        ImGui::PushID(id);
        ImGui::SetCursorScreenPos(r.Min);
        clicked = ImGui::InvisibleButton("##value", r.GetSize());   // 松手且仍在行上才算
        held = ImGui::IsItemActive();
        ImGui::PopID();
    }
    CardGlass(dl, r, Pt(kRowCornerPt), ca);
    if (held) dl->AddRectFilled(r.Min, r.Max, WithAlpha(IM_COL32(255, 255, 255, 24), ca), Pt(kRowCornerPt));   // 按住时整行微微提亮

    const float isz = h * 0.44f;
    Icon(dl, icon, ImVec2(r.Min.x + pad + isz * 0.6f, r.Min.y + h * 0.5f), isz, WithAlpha(T.accentSoft, 0.85f * ca));
    LabelLeft(dl, h * kRowLabelK, ImVec2(r.Min.x + pad + isz * 1.7f, r.Min.y + h * 0.5f),
              WithAlpha(T.textPrimary, 0.92f * ca), label);
    // 右侧: 当前值 + 小箭头 (提示 "点一下换下一个")
    const float csz = h * 0.24f;
    const float cx = r.Max.x - pad - csz * 0.6f;
    Icon(dl, "\xef\x81\x94" /* ICON_FA_CHEVRON_RIGHT */, ImVec2(cx, r.Min.y + h * 0.5f), csz, WithAlpha(T.textMuted, ca));
    TextRight(dl, h * 0.34f, ImVec2(cx - csz * 0.6f - Pt(10.0f), r.Min.y + h * 0.5f), WithAlpha(T.accentSoft, 0.95f * ca), value);
    return clicked;
}

bool SliderRow(const char* id, const ImRect& r, const char* icon, const char* label,
               float* value, float vmin, float vmax, const char* fmt) {
    State& s = S();
    const Theme& T = s.theme;
    ImDrawList* dl = s.dl ? s.dl : ImGui::GetWindowDrawList();
    const float ca = s.ca;
    if (ca <= 0.01f || r.GetWidth() < 2.0f || r.GetHeight() < 2.0f || !value) return false;
    if (vmax <= vmin) vmax = vmin + 1.0f;
    const float h = r.GetHeight(), w = r.GetWidth();
    const float pad = Pt(kRowPadPt);
    CardGlass(dl, r, Pt(kRowCornerPt), ca);

    const float isz = h * 0.44f;
    Icon(dl, icon, ImVec2(r.Min.x + pad + isz * 0.6f, r.Min.y + h * 0.5f), isz, WithAlpha(T.accentSoft, 0.85f * ca));
    LabelLeft(dl, h * kRowLabelK, ImVec2(r.Min.x + pad + isz * 1.7f, r.Min.y + h * 0.5f),
              WithAlpha(T.textPrimary, 0.92f * ca), label);

    char buf[64];
    snprintf(buf, sizeof(buf), fmt ? fmt : "%.0f", *value);
    const float vsz = h * 0.34f;
    const float valW = TF()->CalcTextSizeA(vsz, FLT_MAX, 0.0f, "00000").x;
    TextRight(dl, vsz, ImVec2(r.Max.x - pad, r.Min.y + h * 0.5f), WithAlpha(T.textPrimary, 0.9f * ca), buf);

    const float sliderW = w * 0.42f;
    const float sliderX = r.Max.x - pad - valW - Pt(12.0f) - sliderW;
    bool changed = false;
    ImGui::PushID(id);
    const ImGuiID key = ImGui::GetID("slider");
    const bool interactive = ca > 0.5f;   // 淡入淡出过半之前只画不收输入
    if (sliderW > Pt(40.0f)) {
        if (ytbl::IsInitialized()) {
            // 全程都画 (跟着内容透明度淡); 旧版 ca < 0.5 时整个滑块不画, 打开面板时会突然冒出来
            auto ins = s.sliders.try_emplace(key);
            ytbl::LiquidSlider& sl = ins.first->second;
            sl.accentColor = T.sliderAccentArgb;
            sl.trackColor = T.trackArgb;
            sl.alpha = ca;
            sl.enabled = interactive;
            if (ins.second || sl.rangeStart != vmin || sl.rangeEnd != vmax) {
                sl.SetValueRange(vmin, vmax);
                sl.value = Clampf(*value, vmin, vmax);
                sl.animation.SnapValue(sl.value);
            } else if (!sl.dragging && !sl.trackTapPending && sl.value != *value) {
                sl.value = Clampf(*value, vmin, vmax);
                sl.animation.AnimateToValue(sl.value);
            }
            ImGui::SetCursorScreenPos(ImVec2(sliderX, r.Min.y + Pt(4.0f)));
            changed = sl.Draw(ImVec2(sliderW, h - Pt(8.0f)));
            *value = sl.value;
        } else {
            // 平面滑块
            const float trackH = Pt(6.0f);
            const float ty = r.Min.y + h * 0.5f;
            if (interactive) {
                ImGui::SetCursorScreenPos(ImVec2(sliderX, r.Min.y));
                ImGui::InvisibleButton("##fs", ImVec2(sliderW, h));
                if (ImGui::IsItemActive()) {
                    const float mx = ImGui::GetIO().MousePos.x;
                    const float nv = vmin + (vmax - vmin) * Clamp01((mx - sliderX) / sliderW);
                    if (nv != *value) { *value = nv; changed = true; }
                }
            }
            const float prog = Clamp01((*value - vmin) / (vmax - vmin));
            dl->AddRectFilled(ImVec2(sliderX, ty - trackH * 0.5f), ImVec2(sliderX + sliderW, ty + trackH * 0.5f),
                              WithAlpha(ytbl::ToImU32(T.trackArgb), ca), trackH * 0.5f);
            dl->AddRectFilled(ImVec2(sliderX, ty - trackH * 0.5f), ImVec2(sliderX + sliderW * prog, ty + trackH * 0.5f),
                              WithAlpha(ytbl::ToImU32(T.sliderAccentArgb), ca), trackH * 0.5f);
            dl->AddCircleFilled(ImVec2(sliderX + sliderW * prog, ty), Pt(12.0f), WithAlpha(IM_COL32(255, 255, 255, 255), ca));
        }
    }
    ImGui::PopID();
    return changed;
}

bool SegmentedRow(const char* id, const ImRect& r, const char* icon, const char* label,
                  const char* const* options, int count, int* value) {
    State& s = S();
    const Theme& T = s.theme;
    ImDrawList* dl = s.dl ? s.dl : ImGui::GetWindowDrawList();
    const float ca = s.ca;
    if (ca <= 0.01f || !value || !options || count < 1 || r.GetWidth() < 2.0f || r.GetHeight() < 2.0f) return false;
    if (count > 8) count = 8;
    const float maxPos = (float)(count - 1);

    // 标签行 (图标 + 次要色文字), 下面是轨道
    const float labelH = Pt(38.0f);
    const float labelCy = r.Min.y + labelH * 0.5f;
    float lx = r.Min.x + Pt(6.0f);
    if (icon && icon[0]) {
        const float isz = labelH * 0.72f;
        Icon(dl, icon, ImVec2(lx + isz * 0.5f, labelCy), isz, WithAlpha(T.accentSoft, 0.85f * ca));
        lx += isz + Pt(10.0f);
    }
    LabelLeft(dl, labelH * 0.80f, ImVec2(lx, labelCy), WithAlpha(T.textSecondary, ca), label);
    const ImRect track(ImVec2(r.Min.x, r.Min.y + labelH + Pt(8.0f)), r.Max);
    const float th = track.GetHeight();
    if (th < 4.0f) return false;
    CardGlass(dl, track, th * 0.30f, ca);

    const float inset = ImMax(Pt(6.0f), th * 0.08f);
    const float segW = (track.GetWidth() - inset * 2.0f) / (float)count;
    if (segW < 2.0f) return false;
    auto segCenterX = [&](float p) { return track.Min.x + inset + (p + 0.5f) * segW; };

    ImGui::PushID(id);
    const ImGuiID key = ImGui::GetID("seg");
    auto ins = s.segs.try_emplace(key);
    SegState& g = ins.first->second;
    if (ins.second) g.pos.SnapTo((float)ImClamp(*value, 0, count - 1));   // 第一次出现直接到位

    bool changed = false, released = false, active = false, justPressed = false;
    const ImVec2 mp = ImGui::GetIO().MousePos;
    if (ca > 0.5f) {   // 淡入淡出过半之前只画不收输入
        ImGui::SetCursorScreenPos(track.Min);
        released = ImGui::InvisibleButton("##seg", track.GetSize());   // 松手且仍在轨道上
        active = ImGui::IsItemActive();
    }
    if (active) {
        if (!g.held) { g.held = true; g.dragging = false; g.pressX = mp.x; justPressed = true; }
        // 离按下点超过 8pt 才算拖 (和开关一样: 手抖几个像素仍算点), 拖动时指示器跟手
        if (!g.dragging && fabsf(mp.x - g.pressX) > Pt(8.0f)) g.dragging = true;
        if (g.dragging) {
            g.dragFx = Clampf((mp.x - track.Min.x - inset) / segW - 0.5f, 0.0f, maxPos);
            g.pos.AnimateTo(g.dragFx);
        }
    } else if (g.held) {
        g.held = false;
        int pick = -1;
        // 拖完按松手时指针的位置吸附到最近一项 (指示器弹簧跟手有一点滞后, 不能按它的位置算)
        if (g.dragging) pick = (int)floorf(g.dragFx + 0.5f);
        else if (released) pick = (int)floorf((mp.x - track.Min.x - inset) / segW);       // 点哪项选哪项
        if (pick >= 0) {
            pick = ImClamp(pick, 0, count - 1);
            if (pick != *value) { *value = pick; changed = true; }
        }
        g.dragging = false;
        g.press.Release();
    }
    // 没在拖: 指示器跟着当前值走 (外部改了值, 比如快捷键, 也会滑过去)
    if (!g.dragging) g.pos.AnimateTo((float)ImClamp(*value, 0, count - 1));
    // 拖动时弹簧调硬、阻尼调大, 指示器紧跟指针 (像滑块); 松手后恢复软弹簧, 吸附时带一点回弹
    g.pos.stiffness = g.dragging ? 1100.0f : 380.0f;
    g.pos.dampingRatio = g.dragging ? 0.90f : 0.74f;
    g.pos.Step(s.dt);

    // 指示器: 滑得快时顺着方向略微拉长 (和 Tab 指示器一个脾气); 位置夹在轨道里, 弹簧过冲也不出界
    const float stretch = Clampf(fabsf(g.pos.velocity) * 0.012f, 0.0f, 0.16f);
    const float iw = segW * (1.0f + stretch);
    const float ihh = (th - inset * 2.0f) * (1.0f - stretch * 0.25f);
    const float icx = Clampf(segCenterX(g.pos.value), track.Min.x + inset + iw * 0.5f, track.Max.x - inset - iw * 0.5f);
    const float icy = track.GetCenter().y;
    const ImRect ind(ImVec2(icx - iw * 0.5f, icy - ihh * 0.5f), ImVec2(icx + iw * 0.5f, icy + ihh * 0.5f));
    if (active) {
        if (justPressed) g.press.Press(mp.x - ind.Min.x, mp.y - ind.Min.y);
        else             g.press.Move(mp.x - ind.Min.x, mp.y - ind.Min.y);
    }
    if (g.press.IsAnimating() || g.press.IsHighlightVisible()) g.press.Step(s.dt);

    const float icorner = ind.GetHeight() * 0.32f;
    if (BigGlass()) {
        // 比轨道亮一点的中性磨砂玻璃, 边缘高光; 按住时有按压光斑.
        // 不开 vibrancy: 它把饱和度乘 1.5, 折射到的极光会把指示器染成一块蓝
        const ImVec4 cf = T.cardFallback;
        ytbl::GlassParams gp;
        gp.shape = ytbl::GlassShape(icorner);
        gp.effects.SetVibrancyEnabled(false);
        gp.effects.SetBlurRadiusPx(Dp(3.0f));
        gp.effects.SetLens(Dp(7.0f), Dp(9.0f), false, true);
        gp.effects.SetChromaticAberration(0.4f);
        gp.backdropFallback = ImVec4(cf.x + (1.0f - cf.x) * 0.14f, cf.y + (1.0f - cf.y) * 0.14f, cf.z + (1.0f - cf.z) * 0.14f, 0.78f);
        gp.surfaceColor = ImVec4(1.0f, 1.0f, 1.0f, 0.13f);
        gp.tintMode = 2.0f;
        gp.alpha = ca;
        gp.useBackdrop = SmallGlass();
        gp.hasHighlight = true;
        gp.highlight = ytbl::Highlight(0.8f, 0.5f, 0.9f, ytbl::HighlightStyle::Default());
        const float pp = g.press.GetPressProgress();
        if (pp > 0.001f) {
            gp.ihProgress = pp;
            gp.ihX = Clampf(g.press.GetPointerX(), 0.0f, ind.GetWidth());
            gp.ihY = Clampf(g.press.GetPointerY(), 0.0f, ind.GetHeight());
        }
        ytbl::DrawGlass(ind, gp, dl);
    } else {
        FlatRRect(dl, ind, WithAlpha(IM_COL32(255, 255, 255, 30), ca), WithAlpha(IM_COL32(255, 255, 255, 64), ca), icorner, 1.0f);
    }

    // 选项文字画在指示器上面: 指示器经过时由次要色渐变到强调色 (拖动途中两项各占一部分)
    const ImVec4 offC = ImGui::ColorConvertU32ToFloat4(T.textSecondary);
    const ImVec4 onC = ImGui::ColorConvertU32ToFloat4(T.accent);
    const float fsz = th * 0.36f;
    for (int i = 0; i < count; ++i) {
        const float sel = 1.0f - Clamp01(fabsf(g.pos.value - (float)i));
        const ImU32 col = ImGui::ColorConvertFloat4ToU32(LerpC(offC, onC, sel));
        TextCentered(dl, fsz, ImVec2(segCenterX((float)i), icy), WithAlpha(col, ca), options[i] ? options[i] : "");
    }
    ImGui::PopID();
    return changed;
}

bool Button(const char* id, const ImRect& r, const char* label, ImU32 tint) {
    State& s = S();
    const Theme& T = s.theme;
    ImDrawList* dl = s.dl ? s.dl : ImGui::GetWindowDrawList();
    const float ca = s.ca;
    if (ca <= 0.01f || r.GetWidth() < 2.0f || r.GetHeight() < 2.0f) return false;
    const float h = r.GetHeight();
    if (tint == 0) tint = T.accent;
    bool clicked = false;
    ImGui::PushID(id);
    if (SmallGlass()) {
        // 玻璃按钮全程都画 (跟着内容透明度淡), 不再在 ca = 0.5 处从平面按钮突变成玻璃按钮
        const ImGuiID key = ImGui::GetID("button");
        ytbl::LiquidButton& b = s.buttons.try_emplace(key).first->second;
        const ImVec4 tc = ImGui::ColorConvertU32ToFloat4(tint);
        b.label = label;
        b.font = TF();
        b.alpha = ca;
        b.enabled = ca > 0.5f;
        b.autoContentColor = false;
        // 字用深色还是白色, 看的是 "屏幕上这颗按钮" 的亮度, 不是 tint 本身:
        // 按钮是约六成的 tint 叠在深色面板上, 亮橙 / 浅灰的 tint 画出来其实是暗的, 配深字看不清 (橙、黑白两个预设)
        const float luma = 0.299f * tc.x + 0.587f * tc.y + 0.114f * tc.z;
        const ImVec4& pf = T.panelFallback;
        const float cover = 0.58f;   // 1 - (1 - 0.32) * (1 - 0.38): 下面底色和表面两层 tint 叠起来的遮盖率
        const float shown = luma * cover + (0.299f * pf.x + 0.587f * pf.y + 0.114f * pf.z) * (1.0f - cover);
        b.contentColor = T.buttonText != 0 ? ToArgb(T.buttonText) : (shown > 0.55f ? 0xFF14223A : 0xFFFFFFFF);
        b.contentShadowColor = T.textShadowAlpha > 0.002f ? ((int)(255.0f * T.textShadowAlpha) << 24) : 0;
        // 半透明彩色玻璃: 底色 + 表面都用 tint, 折射身后的面板, 边缘高光
        b.hasTint = false;
        b.hasSurface = true;
        b.surfaceColor = ImVec4(tc.x, tc.y, tc.z, 0.38f);
        b.customFallback = true;
        b.backdropFallback = ImVec4(tc.x, tc.y, tc.z, 0.32f);
        b.textSizeSp = (h * kButtonTextK) / ytbl::GetDensity();
        ImGui::SetCursorScreenPos(r.Min);
        clicked = b.Draw(r.GetSize());
    } else {
        ImGui::SetCursorScreenPos(r.Min);
        if (ca > 0.5f) clicked = ImGui::InvisibleButton("##fb", r.GetSize());
        const bool hot = ca > 0.5f && ImGui::IsItemActive();
        // 0.42: 和玻璃按钮叠在面板上之后的深浅差不多 (旧版 0.55 比玻璃档亮一截, 字的对比度反而低)
        FlatRRect(dl, r, WithAlpha(tint, (hot ? 0.60f : 0.42f) * ca), WithAlpha(IM_COL32(255, 255, 255, 40), ca), h * 0.5f, 0.8f);
        TextCentered(dl, h * kButtonTextK, r.GetCenter(), WithAlpha(T.buttonText != 0 ? T.buttonText : IM_COL32(255, 255, 255, 255), ca), label);
    }
    ImGui::PopID();
    return clicked;
}

void Placeholder(const ImRect& r, const char* text) {
    State& s = S();
    ImDrawList* dl = s.dl ? s.dl : ImGui::GetWindowDrawList();
    if (s.ca <= 0.01f) return;
    TextCentered(dl, Pt(34.0f), r.GetCenter(), WithAlpha(s.theme.textMuted, 0.8f * s.ca), text);
}

}
