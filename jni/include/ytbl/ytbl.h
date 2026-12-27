/**
 * ytbl 液态玻璃 (ImGui + OpenGL ES 3)
 * 2026/9/22 修订:
 *   - DrawGlass() 可指定目标 ImDrawList (前景/背景列表也能画玻璃)
 *   - 玻璃任务池 64 -> 128, 并提供 GetGlassJobCount()/GetDroppedGlassJobs() 诊断
 *   - LiquidDialog 按钮文字可配置; LiquidButton 文字颜色不再被主题静默覆盖
 *   - LiquidSlider 去掉无意义的 union
 *   - 各组件可指定 ImFont* (为空则用 ImGui::GetFont())
 * 2026/12/23 修订:
 *   - LiquidToggle 整个点击区都能点 (旧版只有落在拇指上才有反应, 轨道其余部分是死区)
 *   - "按住不动 2 秒视为松手" 的保险改成按累计位移判断 (旧版按单帧位移, 慢拖会被当成不动而打断)
 *   - GlassParams::alpha 现在连表面色一起淡 (旧版表面色不跟 alpha, 淡入第一帧就有四成不透明)
 *   - LiquidButton / LiquidToggle / LiquidSlider 增加 alpha (整体透明度) 和 enabled (false = 只画不收输入)
 *   - LiquidButton / LiquidDialog 的按钮改成松手触发 (按下后滑出可取消); 宽按钮按下时横向不再伸出去一大截
 *   - 开关 / 滑块的拇指平时不捕获帧缓冲 (不透明的白, 捕获了也用不上), 按下才捕获; 捕获关着时按下的拇指不再变黑
 *   - LiquidToggle 长按 2 秒不再翻两次; 增加 opaqueTrack (false = 关着的轨道按 trackColor 自带的透明度画)
 *   - LiquidSlider "按在拇指上" 只看横向: 手指偏上偏下一点也能跟手拖
 *   - LiquidBottomTabs 指示器范围跟着标签个数走 (旧版写死 4 个)
 *   - 完全在裁剪区外的玻璃不捕获也不画; 捕获纹理按 256 像素一档扩容 (面板第一次展开时不再每帧重新分配)
 */
#pragma once

#include "ytbl_config.h"
#include "ytbl_spring.h"
#include <imgui.h>
#include <imgui_internal.h>

namespace ytbl {

// ---------------------------------------------------------------------------
// 生命周期 / 全局设置
// ---------------------------------------------------------------------------
// 两个后端共用这一份头文件:
//   GLES3       (jni/src/ytbl/ytbl.cpp):   GL 上下文 current 后调用, 参数不用传
//   Direct3D 11 (windows/ytbl_dx11.cpp):   传 ID3D11Device*
// 可重复调用. false = 着色器编译 / 资源创建失败
bool Init(void* gfxDevice = nullptr);
void Shutdown();             // GL 上下文 / D3D 设备销毁前调用
void ShutdownLostContext();  // 上下文 / 设备已经没了 (Surface 重建) 时用这个: 只重置状态, 不碰图形对象
bool IsInitialized();

void ResetGlassJobs();       // 每帧 ImGui::NewFrame() 之前调用一次
int  GetGlassJobCount();     // 本帧已提交的玻璃任务数
int  GetGlassJobCapacity();  // 任务池容量
int  GetDroppedGlassJobs();  // 本帧因池满而丢弃的任务数 (>0 = 一帧里的玻璃块超过了池容量: 少画几块, 或调大 ytbl.cpp 里的 kMaxGlassJobs)

void SetDensity(float d);
float GetDensity();
float Dp(float v);

void SetLightTheme(bool light);
bool IsLightTheme();

void SetBackdropEnabled(bool enabled);   // false = 所有玻璃只用 backdropFallback, 不做帧缓冲捕获
bool IsBackdropEnabled();

ImVec4 FrostedBackdrop();

typedef void (*GlassDrawFn)(void* userdata, const ImRect& rect, const GlassShape& shape);

// ---------------------------------------------------------------------------
// 一块玻璃的全部参数
// ---------------------------------------------------------------------------
struct GlassParams {
    GlassShape shape;
    SimpleGlassEffects effects;
    Highlight highlight;
    bool hasHighlight = true;
    Shadow shadow;
    bool hasShadow = false;
    InnerShadow innerShadow;
    bool hasInnerShadow = false;
    ImVec4 surfaceColor = ImVec4(0, 0, 0, 0);
    float tintMode = 0.0f;          // 0 无 / 1 色相染色 / 2 表面色叠加
    float alpha = 1.0f;
    bool useBackdrop = true;        // false = 不捕获帧缓冲, 只用 backdropFallback
    bool opaqueBackdrop = false;
    float backdropScaleX = 1.0f;
    float backdropScaleY = 1.0f;
    float backdropMix = 0.0f;
    ImVec4 backdropFallback = ImVec4(0, 0, 0, 0);   // 捕获区透明处的底色 (透明悬浮窗必设)
    float ihProgress = 0.0f;        // 交互高光 (按压光斑) 0..1
    float ihX = 0.0f, ihY = 0.0f;   // 光斑位置 (矩形内局部像素坐标)
    GlassDrawFn onDrawBehind = nullptr;  void* behindUser = nullptr;
    GlassDrawFn onDrawSurface = nullptr; void* surfaceUser = nullptr;
    GlassDrawFn onDrawContentBackground = nullptr; void* contentBgUser = nullptr;
    GlassDrawFn onDrawFront = nullptr;   void* frontUser = nullptr;
    GlassDrawFn onDrawDynamicOverlay = nullptr; void* dynamicUser = nullptr;
};

// 在 dl (为空 = ImGui::GetWindowDrawList()) 的当前位置插入一块玻璃.
// 玻璃折射的是 *同一帧里在它之前已经渲染* 的内容.
void DrawGlass(const ImRect& rect, const GlassParams& params, ImDrawList* dl = nullptr);

// ---------------------------------------------------------------------------
// 按压交互高光 (位置弹簧 + 进度弹簧)
// ---------------------------------------------------------------------------
class InteractiveHighlight {
public:
    static constexpr float kPressDampingRatio = 0.5f;
    static constexpr float kPressStiffness = 300.0f;
    static constexpr float kPressVisibilityThreshold = 0.001f;
    static constexpr float kPositionDampingRatio = 0.5f;
    static constexpr float kPositionStiffness = 300.0f;
    static constexpr float kPositionVisibilityThreshold = 0.5f;
    static constexpr float kBaseAlpha = 0.08f;
    static constexpr float kSpotAlpha = 0.15f;
    static constexpr float kFallbackAlpha = 0.25f;
    static constexpr float kRadiusMultiplier = 1.5f;

    InteractiveHighlight() = default;

    void Press(float px, float py);
    void Move(float px, float py);
    void Release();
    void Cancel();

    void Step(float dt);

    float GetPressProgress() const { return pressProgress_.value; }
    float GetOffsetX() const { return posX_.value - startX_; }
    float GetOffsetY() const { return posY_.value - startY_; }
    float GetPointerX() const { return posX_.value; }
    float GetPointerY() const { return posY_.value; }
    bool IsHighlightVisible() const { return enabled_ && pressProgress_.value > 0.0f; }
    bool IsAnimating() const { return animating_; }

    void SetIntensityScale(float s) { intensityScale_ = s < 0 ? 0 : s; }
    float GetIntensityScale() const { return intensityScale_; }
    void SetBaseAlpha(float a) { baseAlpha_ = a < 0 ? 0 : a; }
    float GetBaseAlpha() const { return baseAlpha_; }
    void SetSpotAlpha(float a) { spotAlpha_ = a < 0 ? 0 : a; }
    float GetSpotAlpha() const { return spotAlpha_; }
    void SetEnabled(bool e) { enabled_ = e; if (!e) Cancel(); }
    bool IsEnabled() const { return enabled_; }

    float baseAlpha_ = kBaseAlpha;
    float spotAlpha_ = kSpotAlpha;
    float fallbackAlpha_ = kFallbackAlpha;
    float intensityScale_ = 1.0f;
    float radiusMultiplier_ = kRadiusMultiplier;
    bool enabled_ = true;

private:
    SpringFloat pressProgress_{0.0f, kPressDampingRatio, kPressStiffness, kPressVisibilityThreshold};
    SpringFloat posX_{0.0f, kPositionDampingRatio, kPositionStiffness, kPositionVisibilityThreshold};
    SpringFloat posY_{0.0f, kPositionDampingRatio, kPositionStiffness, kPositionVisibilityThreshold};
    float startX_ = 0.0f, startY_ = 0.0f;
    bool animating_ = false;
};

// ---------------------------------------------------------------------------
// 模态弹窗
// ---------------------------------------------------------------------------
struct LiquidDialog {
    bool visible = false;
    bool closing = false;
    const char* title = "Dialog Title";
    const char* message = "This is a liquid glass dialog.";
    const char* cancelText = "取消";
    const char* okayText = "确定";
    ImFont* font = nullptr;
    int result = 0;
    SpringFloat progress{0.0f, 0.82f, 260.0f, 0.001f};

    void Open(const char* dialogTitle, const char* dialogMessage) {
        title = dialogTitle;
        message = dialogMessage;
        result = 0;
        closing = false;
        visible = true;
        progress.SnapTo(0.0f);
        progress.AnimateTo(1.0f);
    }
    void Close(int dialogResult) {
        result = dialogResult;
        closing = true;
        progress.AnimateTo(0.0f);
    }
    void Step(float dt) {
        if (!visible) return;
        progress.Step(dt);
        if (closing && progress.value <= 0.001f && progress.target <= 0.001f) {
            progress.SnapTo(0.0f);
            visible = false;
            closing = false;
        }
    }
    int Draw(const ImVec2& areaSizePx);
    bool IsClosing() const { return closing; }
    int GetResult() const { return result; }
};

// ---------------------------------------------------------------------------
// 按钮
// ---------------------------------------------------------------------------
struct LiquidButton {
    float widthDp = 120.0f;
    float heightDp = 48.0f;
    const char* label = "Button";
    bool interactive = true;
    bool hasTint = false;
    ImVec4 tint = ImVec4(1, 1, 1, 1);
    bool hasSurface = false;
    ImVec4 surfaceColor = ImVec4(1, 1, 1, 0.3f);
    int contentColor = 0xFFFFFFFF;
    bool autoContentColor = true;   // true = 按明/暗主题自动选黑/白字, 忽略 contentColor
    ImFont* font = nullptr;
    bool customFallback = false;    // true = 用 backdropFallback 做底色 (可做半透明彩色玻璃), 否则 FrostedBackdrop()
    ImVec4 backdropFallback = ImVec4(0, 0, 0, 0);
    int contentShadowColor = 0;     // 文字投影 (0xAARRGGBB), 0 = 无
    int clickCount = 0;
    bool wasPressed = false;
    float textSizeSp = 16.0f;
    float alpha = 1.0f;             // 整体透明度 (淡入淡出用)
    bool enabled = true;            // false = 只画不收输入

    InteractiveHighlight highlight;

    bool Draw(const ImVec2& sizePx);
    void Step(float dt) {
        if (highlight.IsAnimating() || highlight.IsHighlightVisible()) highlight.Step(dt);
    }
};

// ---------------------------------------------------------------------------
// 开关
// ---------------------------------------------------------------------------
struct LiquidToggle {
    bool selected = false;
    int accentColor = 0xFF30D158;
    int trackColor = 0x5C787880;
    bool opaqueTrack = true;        // true = 关着的轨道画成不透明 (忽略 trackColor 的透明度, 旧行为); false = 按它自带的透明度画
    float pressHighlightIntensity = 1.0f;
    bool wasToggled = false;
    bool touchActive = false;
    bool didDrag = false;
    float lastRawX = 0.0f;
    float downRawX = 0.0f;          // 按下时的 x (判断是点还是拖)
    float holdAnchorX = 0.0f;       // "按住不动" 计时的参考点
    float heldSince = -1.0f;
    float alpha = 1.0f;             // 整体透明度 (淡入淡出用)
    bool enabled = true;            // false = 只画不收输入

    DampedDragAnimation animation{0.0f, 0.0f, 1.0f, 0.001f, 1.0f, 1.5f};

    bool Draw(const ImVec2& sizePx);
    void Step(float dt) { animation.Step(dt); }
    void SetSelected(bool value, bool animated = true) {
        selected = value;
        if (animated) animation.AnimateToValue(value ? 1.0f : 0.0f);
        else { animation.SnapValue(value ? 1.0f : 0.0f); }
    }
    // 轨道尺寸 (像素), 供外部排版
    static float TrackWidthPx()  { return Dp(64.0f); }
    static float TrackHeightPx() { return Dp(28.0f); }
};

// ---------------------------------------------------------------------------
// 滑块
// ---------------------------------------------------------------------------
struct LiquidSlider {
    float rangeStart = 0.0f;
    float rangeEnd = 1.0f;
    float value = 0.5f;
    int accentColor = 0xFF0091FF;
    int trackColor = 0x5C787880;
    float pressHighlightIntensity = 1.0f;
    bool dragging = false;
    bool didDrag = false;
    float lastRawX = 0.0f;
    float holdAnchorX = 0.0f;       // "按住不动" 计时的参考点
    bool trackTapPending = false;
    float heldSince = -1.0f;
    float alpha = 1.0f;             // 整体透明度 (淡入淡出用)
    bool enabled = true;            // false = 只画不收输入

    DampedDragAnimation animation{0.5f, 0.0f, 1.0f, 0.001f, 1.0f, 1.5f};

    bool Draw(const ImVec2& sizePx);
    void Step(float dt) { animation.Step(dt); }
    float GetAnimatedValue() const { return animation.GetValue(); }
    float GetDisplayValue() const {
        return rangeStart + (rangeEnd - rangeStart) * Clamp01(animation.GetProgress());
    }
    void SetValueRange(float start, float end) {
        const float oldSpan = rangeEnd - rangeStart;
        const float oldProgress = oldSpan != 0.0f
            ? Clamp01((animation.GetValue() - rangeStart) / oldSpan) : 0.0f;
        const bool changedRange = start != rangeStart || end != rangeEnd;
        rangeStart = start;
        rangeEnd = end;
        animation.SetRange(start, end);
        value = Clampf(value, start, end);
        if (changedRange) {
            const float mapped = start + (end - start) * oldProgress;
            value = mapped;
            animation.SnapValue(mapped);
        }
    }
};

// ---------------------------------------------------------------------------
// 底部标签栏
// ---------------------------------------------------------------------------
struct LiquidBottomTabs {
    int selected = 0;
    int count = 4;
    const char* labels[8] = {"首页", "发现", "消息", "我的", "Tab5", "Tab6", "Tab7", "Tab8"};
    int accentColor = 0xFF0091FF;
    int containerColor = 0x66121212;
    float pressHighlightIntensity = 1.0f;
    ImFont* font = nullptr;
    bool changed = false;

    bool AddTab(const char* text) {
        if (count >= 8) return false;
        labels[count++] = text;
        if (selected > count - 1) selected = count - 1;
        return true;
    }
    bool RemoveTabAt(int index) {
        if (index < 0 || index >= count) return false;
        for (int i = index; i < count - 1; i++) labels[i] = labels[i + 1];
        count--;
        if (selected > count - 1) selected = count - 1;
        return true;
    }
    void ClearTabs() { count = 0; selected = 0; }

    bool touchActive = false;
    bool gestureMoved = false;
    float lastRawX = 0.0f;
    float gestureDownX = 0.0f, gestureDownY = 0.0f;
    float holdAnchorX = 0.0f, holdAnchorY = 0.0f;   // "按住不动" 计时的参考点
    float rawDragOffsetPx = 0.0f;
    float heldSince = -1.0f;
    bool panelOffsetActive = false;
    bool didTapSelect = false;
    bool releaseHandled = false;

    DampedDragAnimation animation{0.0f, 0.0f, 3.0f, 0.001f, 1.0f, 78.0f / 56.0f};
    SpringFloat panelOffsetSpring{0.0f, 1.0f, 300.0f, 0.5f};
    InteractiveHighlight interactive;

    bool Draw(const ImVec2& sizePx);
    void Step(float dt) { animation.Step(dt); }
    float GetIndicatorValue() const { return animation.GetValue(); }
    void SetSelectedIndex(int index, bool animated = true) {
        if (index > count - 1) index = count - 1;
        if (index < 0) index = 0;
        selected = index;
        animation.SetRange(0.0f, (float)(count > 1 ? count - 1 : 0));
        if (animated) animation.AnimateToValue((float)index);
        else animation.SnapValue((float)index);
    }
};

}
