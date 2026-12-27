/**
 * ytbl 液态玻璃 - 实现 (Direct3D 11 后端)
 * 渲染部分从 GLES3 版移植: glCopyTexSubImage2D -> CopySubresourceRegion (从当前绑定的渲染目标),
 * GLSL -> HLSL (ytbl_shaders_hlsl.h), glUniform* -> 一个动态常量缓冲. 组件 / 动画 / 任务池逻辑和原版相同.
 * 绘制回调里用 ImGui DX11 后端暴露的 ImGui_ImplDX11_RenderState 拿设备上下文;
 * 每块玻璃后面紧跟 ImDrawCallback_ResetRenderState, 由后端恢复它自己的管线状态.
 * 坐标: 玻璃矩形减去主视口原点 (DisplayPos) 才是渲染目标里的像素坐标 (开多视口时 ImGui 坐标是屏幕绝对坐标).
 */
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "ytbl/ytbl.h"
#include "ytbl_shaders_hlsl.h"

#include <imgui_internal.h>
#include <imgui_impl_dx11.h>   // ImGui 的 DX11 后端 (要 1.91.4 以上: 用到 ImGui_ImplDX11_RenderState)
#include <d3d11.h>
#include <d3dcompiler.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

#pragma comment(lib, "d3dcompiler")

namespace ytbl {

template <class T> static void SafeRelease(T*& p) { if (p) { p->Release(); p = nullptr; } }

static ID3D11Device*             s_Device = nullptr;
static ID3D11VertexShader*       s_VS = nullptr;
static ID3D11PixelShader*        s_PS = nullptr;
static ID3D11Buffer*             s_CB = nullptr;
static ID3D11SamplerState*       s_Sampler = nullptr;
static ID3D11Texture2D*          s_CaptureTex = nullptr;
static ID3D11ShaderResourceView* s_CaptureSRV = nullptr;
static int         s_CaptureW = 0;
static int         s_CaptureH = 0;
static DXGI_FORMAT s_CaptureFmt = DXGI_FORMAT_UNKNOWN;
static bool s_Initialized = false;
static float s_Density = 2.0f;
static bool s_LightTheme = false;
static bool s_BackdropEnabled = true;

// 和 HLSL 的 cbuffer GlassCB 逐行对应 (每行 16 字节)
struct GlassCB {
    float ndcRect[4];
    float size[2], captureOriginOffset[2];
    float captureSize[2], captureTextureSize[2];
    float cornerRadii[4];
    float refractionHeight, refractionAmount, depthEffect, dispersion;
    float blurRadius, opacity, vibrancy, tintMode;
    float colorCtrl[3], useTexture;
    float surfaceColor[4];
    float highlightMode, highlightColorAlpha, highlightAngle, highlightFalloff;
    float highlightAlpha, highlightWidth, highlightBlur, opaque;
    float highlightColor[4];
    float fallback[4];
    float backdropScaleX, backdropScaleY, backdropMix, innerShadowRadius;
    float innerShadowColor[4];
    float innerShadowOffset[2], innerShadowAlpha, ihMode;
    float ihPosition[2], ihRadius, ihAlpha;
};
static_assert(sizeof(GlassCB) == 16 * 16, "GlassCB 必须和 HLSL cbuffer 的 16 行一致");

static ID3DBlob* CompileHlsl(const char* entry, const char* target) {
    ID3DBlob* code = nullptr;
    ID3DBlob* err = nullptr;
    HRESULT hr = D3DCompile(kGlassShaderHlsl, strlen(kGlassShaderHlsl), nullptr, nullptr, nullptr,
                            entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &err);
    if (FAILED(hr)) {
        if (err) OutputDebugStringA((const char*)err->GetBufferPointer());
        SafeRelease(err);
        SafeRelease(code);
        return nullptr;
    }
    SafeRelease(err);
    return code;
}

static void ReleaseCapture() {
    SafeRelease(s_CaptureSRV);
    SafeRelease(s_CaptureTex);
    s_CaptureW = 0;
    s_CaptureH = 0;
    s_CaptureFmt = DXGI_FORMAT_UNKNOWN;
}

bool Init(void* d3d11Device) {
    if (s_Initialized) return true;
    if (!d3d11Device) return false;
    s_Device = (ID3D11Device*)d3d11Device;
    s_Device->AddRef();

    ID3DBlob* vsb = CompileHlsl("VSMain", "vs_4_0");
    ID3DBlob* psb = CompileHlsl("PSMain", "ps_4_0");
    bool ok = vsb && psb
        && SUCCEEDED(s_Device->CreateVertexShader(vsb->GetBufferPointer(), vsb->GetBufferSize(), nullptr, &s_VS))
        && SUCCEEDED(s_Device->CreatePixelShader(psb->GetBufferPointer(), psb->GetBufferSize(), nullptr, &s_PS));
    SafeRelease(vsb);
    SafeRelease(psb);
    if (ok) {
        D3D11_BUFFER_DESC bd = {};
        bd.ByteWidth = sizeof(GlassCB);
        bd.Usage = D3D11_USAGE_DYNAMIC;
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        ok = SUCCEEDED(s_Device->CreateBuffer(&bd, nullptr, &s_CB));
    }
    if (ok) {
        D3D11_SAMPLER_DESC sd = {};
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.ComparisonFunc = D3D11_COMPARISON_ALWAYS;
        sd.MaxLOD = D3D11_FLOAT32_MAX;
        ok = SUCCEEDED(s_Device->CreateSamplerState(&sd, &s_Sampler));
    }
    if (!ok) {
        Shutdown();
        return false;
    }
    s_Initialized = true;
    return true;
}

void Shutdown() {
    ReleaseCapture();
    SafeRelease(s_Sampler);
    SafeRelease(s_CB);
    SafeRelease(s_PS);
    SafeRelease(s_VS);
    SafeRelease(s_Device);
    s_Initialized = false;
}

void ShutdownLostContext() {
    // 设备已经没了: 只丢弃指针, 不调用 Release
    s_CaptureSRV = nullptr; s_CaptureTex = nullptr;
    s_CaptureW = s_CaptureH = 0; s_CaptureFmt = DXGI_FORMAT_UNKNOWN;
    s_Sampler = nullptr; s_CB = nullptr; s_PS = nullptr; s_VS = nullptr; s_Device = nullptr;
    s_Initialized = false;
}

bool IsInitialized() { return s_Initialized; }
void SetDensity(float d) { s_Density = d > 0.01f ? d : 0.01f; }
float GetDensity() { return s_Density; }
float Dp(float v) { return v * s_Density; }

void SetLightTheme(bool light) { s_LightTheme = light; }
bool IsLightTheme() { return s_LightTheme; }
void SetBackdropEnabled(bool enabled) { s_BackdropEnabled = enabled; }
bool IsBackdropEnabled() { return s_BackdropEnabled; }

ImVec4 FrostedBackdrop() {
    return IsLightTheme() ? ImVec4(0.98f, 0.98f, 0.99f, 1.0f)
                          : ImVec4(0.12f, 0.13f, 0.15f, 1.0f);
}

// ---------------------------------------------------------------------------
// 玻璃任务池
// ---------------------------------------------------------------------------
struct GlassJob {
    float rect[4];
    float fbSize[2];
    float displayPos[2];   // 记录时的主视口原点 (ImGui 坐标 -> 渲染目标像素)
    float captureOrigin[2];
    float captureSize[2];
    float captureTextureSize[2];
    float cornerRadii[4];
    float refractionHeight, refractionAmount, depthEffect, dispersion;
    float blurRadius, opacity;
    float colorCtrl[3];
    float vibrancy;
    float surfaceColor[4], tintMode;
    float highlightMode, highlightColor[4], highlightColorAlpha;
    float highlightAngle, highlightFalloff, highlightAlpha;
    float highlightWidth;
    float highlightBlur;
    float innerShadowColor[4], innerShadowOffset[2], innerShadowRadius, innerShadowAlpha;
    float ihMode, ihPosition[2], ihRadius, ihAlpha;
    float useTexture;
    float opaque;
    float backdropScaleX, backdropScaleY, backdropMix;
    float fallback[4];
};
static const int kMaxGlassJobs = 128;
static GlassJob s_Jobs[kMaxGlassJobs];
static int s_JobCount = 0;
static int s_DroppedJobs = 0;

void ResetGlassJobs() { s_JobCount = 0; s_DroppedJobs = 0; }
int GetGlassJobCount() { return s_JobCount; }
int GetGlassJobCapacity() { return kMaxGlassJobs; }
int GetDroppedGlassJobs() { return s_DroppedJobs; }

// 捕获纹理只增不减, 按 256 像素一档扩容 (面板第一次展开时捕获区每帧都大一点, 不取整的话每帧都要重新分配);
// 格式跟着渲染目标走 (CopySubresourceRegion 要求格式兼容)
static bool EnsureCaptureTexture(int w, int h, DXGI_FORMAT fmt) {
    if (w <= 0 || h <= 0 || !s_Device) return false;
    if (s_CaptureTex && fmt == s_CaptureFmt && w <= s_CaptureW && h <= s_CaptureH) return true;
    const bool keep = s_CaptureTex && fmt == s_CaptureFmt;
    int newW = (w + 255) & ~255, newH = (h + 255) & ~255;
    if (keep) { if (newW < s_CaptureW) newW = s_CaptureW; if (newH < s_CaptureH) newH = s_CaptureH; }
    ReleaseCapture();
    D3D11_TEXTURE2D_DESC td = {};
    td.Width = (UINT)newW;
    td.Height = (UINT)newH;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = fmt;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(s_Device->CreateTexture2D(&td, nullptr, &s_CaptureTex))) { ReleaseCapture(); return false; }
    if (FAILED(s_Device->CreateShaderResourceView(s_CaptureTex, nullptr, &s_CaptureSRV))) { ReleaseCapture(); return false; }
    s_CaptureW = newW;
    s_CaptureH = newH;
    s_CaptureFmt = fmt;
    return true;
}

// 把当前渲染目标里 (x,y,w,h) 这块 (左上角原点像素) 复制到捕获纹理左上角
static bool CaptureRegion(ID3D11DeviceContext* ctx, int& x, int& y, int& w, int& h) {
    ID3D11RenderTargetView* rtv = nullptr;
    ctx->OMGetRenderTargets(1, &rtv, nullptr);
    if (!rtv) return false;
    ID3D11Resource* res = nullptr;
    rtv->GetResource(&res);
    rtv->Release();
    if (!res) return false;
    ID3D11Texture2D* rt = nullptr;
    res->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&rt);
    res->Release();
    if (!rt) return false;
    D3D11_TEXTURE2D_DESC rd;
    rt->GetDesc(&rd);
    bool ok = false;
    const int rtW = (int)rd.Width, rtH = (int)rd.Height;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > rtW) w = rtW - x;
    if (y + h > rtH) h = rtH - y;
    if (w > 0 && h > 0 && rd.SampleDesc.Count == 1 && EnsureCaptureTexture(w, h, rd.Format)) {
        // 捕获纹理可能还绑在 t0 上 (上一块玻璃): 先解绑再写
        ID3D11ShaderResourceView* nullSrv = nullptr;
        ctx->PSSetShaderResources(0, 1, &nullSrv);
        D3D11_BOX box = { (UINT)x, (UINT)y, 0, (UINT)(x + w), (UINT)(y + h), 1 };
        ctx->CopySubresourceRegion(s_CaptureTex, 0, 0, 0, 0, rt, 0, &box);
        ok = true;
    }
    rt->Release();
    return ok;
}

// ImDrawList 回调: 在 ImGui 渲染到这条命令时执行 (之后的 ResetRenderState 回调恢复后端状态)
static void GlassDrawCallback(const ImDrawList*, const ImDrawCmd* cmd) {
    int index = (int)(intptr_t)cmd->UserCallbackData;
    if (!s_Initialized || index < 0 || index >= s_JobCount) return;
    GlassJob& j = s_Jobs[index];
    ImGui_ImplDX11_RenderState* rs = (ImGui_ImplDX11_RenderState*)ImGui::GetPlatformIO().Renderer_RenderState;
    if (!rs || !rs->DeviceContext) return;
    ID3D11DeviceContext* ctx = rs->DeviceContext;

    const int screenW = (int)j.fbSize[0], screenH = (int)j.fbSize[1];

    // 先算裁剪矩形: 玻璃完全在裁剪区外就什么都不做, 省掉一次捕获和一次绘制
    const ImVec2 displayScale = ImGui::GetIO().DisplayFramebufferScale;
    const float scaleX = displayScale.x > 0.0f ? displayScale.x : 1.0f;
    const float scaleY = displayScale.y > 0.0f ? displayScale.y : 1.0f;
    const ImVec4 clip = cmd->ClipRect;
    int scx = (int)floorf((clip.x - j.displayPos[0]) * scaleX);
    int scy = (int)floorf((clip.y - j.displayPos[1]) * scaleY);
    int scw = (int)ceilf((clip.z - clip.x) * scaleX);
    int sch = (int)ceilf((clip.w - clip.y) * scaleY);
    if (scx < 0) { scw += scx; scx = 0; }
    if (scy < 0) { sch += scy; scy = 0; }
    if (scx + scw > screenW) scw = screenW - scx;
    if (scy + sch > screenH) sch = screenH - scy;
    if (scw <= 0 || sch <= 0) return;
    if (j.rect[2] <= (float)scx || j.rect[0] >= (float)(scx + scw) ||
        j.rect[3] <= (float)scy || j.rect[1] >= (float)(scy + sch)) return;

    if (j.useTexture > 0.5f) {
        int cx = (int)floorf(j.captureOrigin[0]);
        int cy = (int)floorf(j.captureOrigin[1]);
        int cw = (int)ceilf(j.captureSize[0]);
        int ch = (int)ceilf(j.captureSize[1]);
        if (CaptureRegion(ctx, cx, cy, cw, ch)) {
            j.captureOrigin[0] = (float)cx;
            j.captureOrigin[1] = (float)cy;
            j.captureSize[0] = (float)cw;
            j.captureSize[1] = (float)ch;
            j.captureTextureSize[0] = (float)s_CaptureW;
            j.captureTextureSize[1] = (float)s_CaptureH;
        } else {
            j.useTexture = 0.0f;
        }
    }

    D3D11_MAPPED_SUBRESOURCE ms;
    if (FAILED(ctx->Map(s_CB, 0, D3D11_MAP_WRITE_DISCARD, 0, &ms))) return;
    GlassCB* c = (GlassCB*)ms.pData;
    memset(c, 0, sizeof(GlassCB));
    const float fbW = j.fbSize[0], fbH = j.fbSize[1];
    c->ndcRect[0] = 2.0f * j.rect[0] / fbW - 1.0f;
    c->ndcRect[1] = 1.0f - 2.0f * j.rect[1] / fbH;
    c->ndcRect[2] = 2.0f * j.rect[2] / fbW - 1.0f;
    c->ndcRect[3] = 1.0f - 2.0f * j.rect[3] / fbH;
    c->size[0] = j.rect[2] - j.rect[0];
    c->size[1] = j.rect[3] - j.rect[1];
    c->captureOriginOffset[0] = j.rect[0] - j.captureOrigin[0];
    c->captureOriginOffset[1] = j.rect[1] - j.captureOrigin[1];
    c->captureSize[0] = j.captureSize[0];
    c->captureSize[1] = j.captureSize[1];
    c->captureTextureSize[0] = j.captureTextureSize[0];
    c->captureTextureSize[1] = j.captureTextureSize[1];
    memcpy(c->cornerRadii, j.cornerRadii, sizeof(c->cornerRadii));
    c->refractionHeight = j.refractionHeight;
    c->refractionAmount = j.refractionAmount;
    c->depthEffect = j.depthEffect;
    c->dispersion = j.dispersion;
    c->blurRadius = j.blurRadius;
    c->opacity = j.opacity;
    c->vibrancy = j.vibrancy;
    c->tintMode = j.tintMode;
    memcpy(c->colorCtrl, j.colorCtrl, sizeof(c->colorCtrl));
    c->useTexture = j.useTexture;
    memcpy(c->surfaceColor, j.surfaceColor, sizeof(c->surfaceColor));
    c->highlightMode = j.highlightMode;
    c->highlightColorAlpha = j.highlightColorAlpha;
    c->highlightAngle = j.highlightAngle;
    c->highlightFalloff = j.highlightFalloff;
    c->highlightAlpha = j.highlightAlpha;
    c->highlightWidth = j.highlightWidth;
    c->highlightBlur = j.highlightBlur;
    c->opaque = j.opaque;
    memcpy(c->highlightColor, j.highlightColor, sizeof(c->highlightColor));
    memcpy(c->fallback, j.fallback, sizeof(c->fallback));
    c->backdropScaleX = j.backdropScaleX;
    c->backdropScaleY = j.backdropScaleY;
    c->backdropMix = j.backdropMix;
    c->innerShadowRadius = j.innerShadowRadius;
    memcpy(c->innerShadowColor, j.innerShadowColor, sizeof(c->innerShadowColor));
    c->innerShadowOffset[0] = j.innerShadowOffset[0];
    c->innerShadowOffset[1] = j.innerShadowOffset[1];
    c->innerShadowAlpha = j.innerShadowAlpha;
    c->ihMode = j.ihMode;
    c->ihPosition[0] = j.ihPosition[0];
    c->ihPosition[1] = j.ihPosition[1];
    c->ihRadius = j.ihRadius;
    c->ihAlpha = j.ihAlpha;
    ctx->Unmap(s_CB, 0);

    // 混合 / 光栅 / 深度 / 视口沿用 ImGui 后端刚设好的 (直通 alpha 混合, 与 GL 版 glBlendFuncSeparate 相同)
    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(s_VS, nullptr, 0);
    ctx->VSSetConstantBuffers(0, 1, &s_CB);
    ctx->PSSetShader(s_PS, nullptr, 0);
    ctx->PSSetConstantBuffers(0, 1, &s_CB);
    ctx->PSSetShaderResources(0, 1, &s_CaptureSRV);
    ctx->PSSetSamplers(0, 1, &s_Sampler);
    const D3D11_RECT sr = { (LONG)scx, (LONG)scy, (LONG)(scx + scw), (LONG)(scy + sch) };
    ctx->RSSetScissorRects(1, &sr);
    ctx->Draw(6, 0);
}

void DrawGlass(const ImRect& rect, const GlassParams& params, ImDrawList* dl) {
    if (!s_Initialized) return;
    if (s_JobCount >= kMaxGlassJobs) { s_DroppedJobs++; return; }
    if (dl == nullptr) dl = ImGui::GetWindowDrawList();
    if (dl == nullptr) return;

    ImGuiIO& io = ImGui::GetIO();
    const float framebufferScaleX = io.DisplayFramebufferScale.x > 0.0f
        ? io.DisplayFramebufferScale.x : 1.0f;
    const float framebufferScaleY = io.DisplayFramebufferScale.y > 0.0f
        ? io.DisplayFramebufferScale.y : 1.0f;
    const float fbW = io.DisplaySize.x * framebufferScaleX;
    const float fbH = io.DisplaySize.y * framebufferScaleY;
    if (fbW <= 0.0f || fbH <= 0.0f) return;

    // ImGui 坐标 -> 渲染目标像素: 减去主视口原点 (不开多视口时为 0)
    const ImVec2 dpos = ImGui::GetMainViewport()->Pos;
    float l = (rect.Min.x - dpos.x) * framebufferScaleX;
    float t = (rect.Min.y - dpos.y) * framebufferScaleY;
    float r = (rect.Max.x - dpos.x) * framebufferScaleX;
    float b = (rect.Max.y - dpos.y) * framebufferScaleY;
    float w = r - l, h = b - t;
    if (w <= 0 || h <= 0) return;

    const SimpleGlassEffects& fx = params.effects;
    const float uniformScale = 0.5f * (framebufferScaleX + framebufferScaleY);
    float refH = fx.refractionHeightPx * uniformScale;
    float refA = fx.refractionAmountPx * uniformScale;
    float blur = fx.blurRadiusPx * uniformScale;

    // 捕获区比矩形多留出 折射位移 + 模糊半径, 避免边缘采样到捕获区外被 clamp 出现拉丝
    float pad = 2.0f + refA;
    if (blur > 0) pad += blur;

    GlassJob& j = s_Jobs[s_JobCount];
    memset(&j, 0, sizeof(GlassJob));
    j.rect[0] = l; j.rect[1] = t; j.rect[2] = r; j.rect[3] = b;
    j.fbSize[0] = fbW; j.fbSize[1] = fbH;
    j.displayPos[0] = dpos.x; j.displayPos[1] = dpos.y;
    j.captureOrigin[0] = l - pad; j.captureOrigin[1] = t - pad;
    j.captureSize[0] = w + pad * 2; j.captureSize[1] = h + pad * 2;
    j.captureTextureSize[0] = j.captureSize[0];
    j.captureTextureSize[1] = j.captureSize[1];
    float displayCornerRadii[4];
    params.shape.GetCornerRadii(rect.GetWidth(), rect.GetHeight(), displayCornerRadii);
    for (int i = 0; i < 4; ++i) {
        j.cornerRadii[i] = displayCornerRadii[i] * uniformScale;
    }
    j.refractionHeight = refH;
    j.refractionAmount = refA;
    j.depthEffect = fx.depthEffect ? 1.0f : 0.0f;
    j.dispersion = fx.chromaticAberration
        ? Clampf(fx.chromaticAberrationAmount, 0.0f, 4.0f)
        : 0.0f;
    j.blurRadius = blur;
    j.opacity = fx.opacityEnabled ? fx.opacity : 1.0f;
    j.opacity *= params.alpha;
    j.colorCtrl[0] = fx.brightness;
    j.colorCtrl[1] = fx.contrast;
    j.colorCtrl[2] = fx.saturation;
    j.vibrancy = fx.vibrancyEnabled ? 1.0f : 0.0f;
    j.surfaceColor[0] = params.surfaceColor.x;
    j.surfaceColor[1] = params.surfaceColor.y;
    j.surfaceColor[2] = params.surfaceColor.z;
    // 表面色也乘上整体透明度: 否则 alpha -> 0 时玻璃还剩 surfaceColor.a 那么不透明, 淡入淡出会 "跳" 一下
    j.surfaceColor[3] = params.surfaceColor.w * Clamp01(params.alpha);
    j.tintMode = params.tintMode;
    j.useTexture = (params.useBackdrop && s_BackdropEnabled) ? 1.0f : 0.0f;
    j.opaque = params.opaqueBackdrop ? 1.0f : 0.0f;
    j.backdropScaleX = params.backdropScaleX;
    j.backdropScaleY = params.backdropScaleY;
    j.backdropMix = params.backdropMix;
    const ImVec4 fallback = params.backdropFallback;
    j.fallback[0] = fallback.x;
    j.fallback[1] = fallback.y;
    j.fallback[2] = fallback.z;
    j.fallback[3] = fallback.w;

    if (params.hasHighlight && params.highlight.widthDp > 0.0f) {
        const Highlight& hl = params.highlight;
        const HighlightStyle& st = hl.style;
        j.highlightMode = st.kind == HighlightStyleKind::Ambient ? 2.0f
                        : (st.kind == HighlightStyleKind::Plain ? 3.0f : 1.0f);
        j.highlightColor[0] = ((st.color >> 16) & 0xFF) / 255.0f;
        j.highlightColor[1] = ((st.color >> 8) & 0xFF) / 255.0f;
        j.highlightColor[2] = (st.color & 0xFF) / 255.0f;
        j.highlightColor[3] = 1.0f;
        j.highlightColorAlpha = (float)(((st.color >> 24) & 0xFF) / 255.0f);
        j.highlightAngle = (st.kind == HighlightStyleKind::Default ? st.angle : 45.0f)
                           * (float)(3.14159265358979323846 / 180.0);
        j.highlightFalloff = st.kind == HighlightStyleKind::Default ? st.falloff : 1.0f;
        j.highlightAlpha = hl.alpha * params.alpha;
        if (st.kind == HighlightStyleKind::Ambient) j.highlightAlpha *= st.intensity;
        float widthPx = hl.widthDp * s_Density * uniformScale;
        float maxW = (w < h ? w : h) * 0.5f;
        if (widthPx > maxW) widthPx = maxW;
        j.highlightWidth = ceilf(widthPx);
        j.highlightBlur = hl.blurRadiusDp * s_Density * uniformScale;
    } else {
        j.highlightMode = 0.0f;
        j.highlightWidth = 0.0f;
        j.highlightBlur = 0.0f;
    }

    if (params.hasInnerShadow) {
        const InnerShadow& is = params.innerShadow;
        j.innerShadowColor[0] = ((is.color >> 16) & 0xFF) / 255.0f;
        j.innerShadowColor[1] = ((is.color >> 8) & 0xFF) / 255.0f;
        j.innerShadowColor[2] = (is.color & 0xFF) / 255.0f;
        j.innerShadowColor[3] = 1.0f;
        j.innerShadowOffset[0] = is.offsetXDp * s_Density * framebufferScaleX;
        j.innerShadowOffset[1] = is.offsetYDp * s_Density * framebufferScaleY;
        j.innerShadowRadius = is.radiusDp * s_Density * uniformScale;
        j.innerShadowAlpha = is.alpha * params.alpha
            * (((is.color >> 24) & 0xFF) / 255.0f);
    } else {
        j.innerShadowAlpha = 0.0f;
    }

    if (params.ihProgress > 0.001f) {
        j.ihMode = 1.0f;
        j.ihPosition[0] = params.ihX * framebufferScaleX;
        j.ihPosition[1] = params.ihY * framebufferScaleY;
        j.ihRadius = (w < h ? w : h) * InteractiveHighlight::kRadiusMultiplier;
        j.ihAlpha = params.ihProgress;
    } else {
        j.ihMode = 0.0f;
    }

    // 外阴影: 5 层逐渐扩大的圆角矩形近似高斯
    if (params.hasShadow && params.shadow.alpha > 0.0f) {
        const Shadow& s = params.shadow;
        float radius = s.radiusDp * s_Density;
        float ox = s.offsetXDp * s_Density;
        float oy = s.offsetYDp * s_Density;
        const float drawL = rect.Min.x;
        const float drawT = rect.Min.y;
        const float drawR = rect.Max.x;
        const float drawB = rect.Max.y;
        const float drawW = drawR - drawL;
        const float drawH = drawB - drawT;
        float drawCornerRadii[4];
        params.shape.GetCornerRadii(drawW, drawH, drawCornerRadii);
        int layers = 5;
        for (int layer = layers; layer >= 1; layer--) {
            float expand = radius * (float)layer / (float)layers;
            float weight = (float)(layers - layer + 1) / (float)(layers + 1);
            weight = weight * weight;
            int a = (int)(255.0f * (((s.color >> 24) & 0xFF) / 255.0f) * s.alpha * weight);
            if (a <= 0) continue;
            ImU32 col = ToImU32((a << 24) | (s.color & 0x00FFFFFF));
            float maxR = (drawW < drawH ? drawW : drawH) * 0.5f;
            float rr = drawCornerRadii[0] + expand;
            if (rr > maxR + expand) rr = maxR + expand;
            dl->AddRectFilled(ImVec2(drawL - expand + ox, drawT - expand + oy),
                              ImVec2(drawR + expand + ox, drawB + expand + oy),
                              col, rr, 0);
        }
    }

    if (params.onDrawBehind) {
        params.onDrawBehind(params.behindUser, rect, params.shape);
    }

    int jobIndex = s_JobCount;
    s_JobCount++;
    dl->AddCallback(&GlassDrawCallback, (void*)(intptr_t)jobIndex);
    dl->AddCallback(ImDrawCallback_ResetRenderState, nullptr);

    if (params.onDrawSurface) {
        params.onDrawSurface(params.surfaceUser, rect, params.shape);
    }
    if (params.onDrawContentBackground) {
        params.onDrawContentBackground(params.contentBgUser, rect, params.shape);
    }
    if (params.onDrawDynamicOverlay) {
        params.onDrawDynamicOverlay(params.dynamicUser, rect, params.shape);
    }
    if (params.onDrawFront) {
        params.onDrawFront(params.frontUser, rect, params.shape);
    }
}

// ---------------------------------------------------------------------------
// InteractiveHighlight
// ---------------------------------------------------------------------------
void InteractiveHighlight::Press(float px, float py) {
    if (!enabled_) return;
    startX_ = px;
    startY_ = py;
    pressProgress_.AnimateTo(1.0f);
    posX_.SnapTo(startX_);
    posY_.SnapTo(startY_);
    animating_ = true;
}

void InteractiveHighlight::Move(float px, float py) {
    if (!enabled_) return;
    posX_.SnapTo(px);
    posY_.SnapTo(py);
    if (pressProgress_.value != pressProgress_.target) animating_ = true;
}

void InteractiveHighlight::Release() {
    if (!enabled_) return;
    pressProgress_.AnimateTo(0.0f);
    posX_.AnimateTo(startX_);
    posY_.AnimateTo(startY_);
    animating_ = true;
}

void InteractiveHighlight::Cancel() {
    pressProgress_.SnapTo(0.0f);
    posX_.SnapTo(startX_);
    posY_.SnapTo(startY_);
    animating_ = false;
}

void InteractiveHighlight::Step(float dt) {
    bool active = false;
    active |= pressProgress_.Step(dt);
    active |= posX_.Step(dt);
    active |= posY_.Step(dt);
    animating_ = active;
}

static inline float FrameDt() {
    const float dt = ImGui::GetIO().DeltaTime;
    return dt > 0.0f ? dt : 1.0f / 60.0f;
}

// 颜色的 alpha 通道乘以 a
static inline ImU32 MulAlpha(ImU32 col, float a) {
    a = Clamp01(a);
    if (a >= 1.0f) return col;
    const ImU32 base = (col >> IM_COL32_A_SHIFT) & 0xFF;
    return (col & ~IM_COL32_A_MASK) | ((ImU32)(base * a + 0.5f) << IM_COL32_A_SHIFT);
}

// "手指还在动" 的判断: 相对参考点的累计位移超过 2px 就算动了, 并把参考点挪过来.
// (旧版看单帧位移: 120Hz 下每秒 180px 以内的慢拖每帧都不到 1.5px, 会被当成 "按住不动")
static inline bool MovedFromAnchor(float now, float& anchor) {
    if (fabsf(now - anchor) <= 2.0f) return false;
    anchor = now;
    return true;
}

// ---------------------------------------------------------------------------
// LiquidDialog
// ---------------------------------------------------------------------------
int LiquidDialog::Draw(const ImVec2& areaSizePx) {
    if (!visible) return 0;

    Step(FrameDt());
    if (!visible) return result;

    const float p = Clamp01(progress.value);
    const ImVec2 windowPos = ImGui::GetWindowPos();
    const ImVec2 windowSize = ImGui::GetWindowSize();
    const float fullW = areaSizePx.x > 1.0f ? areaSizePx.x : windowSize.x;
    const float fullH = areaSizePx.y > 1.0f ? areaSizePx.y : windowSize.y;
    const ImVec2 fullMin(windowPos.x, windowPos.y);
    const ImVec2 fullMax(windowPos.x + fullW, windowPos.y + fullH);

    // 弹窗画在自己的一层顶层窗口里, 盖住整个区域. 这样才是真的 "模态":
    // 旧版直接画在调用者的窗口里, 而 ImGui 里先提交的控件先命中, 身后的滑块 / 开关 / 标签栏
    // 会把点击抢走 —— 压在滑块上面的 "取消" 点不动, 反而把滑块拖走了.
    char layerName[48];
    snprintf(layerName, sizeof(layerName), "##ytbl_dialog_%p", (void*)this);
    ImGui::SetNextWindowPos(fullMin);
    ImGui::SetNextWindowSize(ImVec2(fullW, fullH));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1.0f, 1.0f));
    ImGui::Begin(layerName, nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                 ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar(3);
    ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // 只有点在这一层里 (遮罩上) 才算 "点遮罩关闭"; 旧版屏幕上任何地方的点击都会关掉弹窗
    const bool modalClicked = ImGui::IsMouseClicked(ImGuiMouseButton_Left) && ImGui::IsWindowHovered();

    const float baseW = fminf(fullW - Dp(80.0f), Dp(420.0f));
    const float dialogW = fmaxf(Dp(260.0f), baseW);
    const float dialogH = Dp(252.0f);
    const float scale = Lerpf(0.94f, 1.0f, p);
    const ImVec2 center(fullMin.x + fullW * 0.5f, fullMin.y + fullH * 0.5f);
    const ImVec2 half(dialogW * scale * 0.5f, dialogH * scale * 0.5f);
    const ImRect dialogRect(ImVec2(center.x - half.x, center.y - half.y),
                            ImVec2(center.x + half.x, center.y + half.y));

    const int dimRgb = IsLightTheme() ? 0x29293A : 0x121212;
    const float dimAlpha = (IsLightTheme() ? 0.23f : 0.56f) * p;
    dl->AddRectFilled(fullMin, fullMax, ToImU32(Argb(dimAlpha, dimRgb)));

    if (modalClicked && !closing) {
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        if (!dialogRect.Contains(mouse)) Close(1);
    }

    GlassParams params;
    params.shape = GlassShape(Dp(48.0f));
    params.effects.SetVibrancyEnabled(true);
    params.effects.SetColorControls(IsLightTheme() ? 0.2f : 0.0f, 1.0f, 1.5f);
    params.effects.SetBlurRadiusPx(Dp(IsLightTheme() ? 16.0f : 8.0f));
    params.effects.SetLens(Dp(24.0f), Dp(48.0f), true, false);
    params.hasHighlight = true;
    params.highlight = Highlight::Plain();
    const int surfaceRgb = IsLightTheme() ? 0xFAFAFA : 0x121212;
    params.surfaceColor = ImVec4(((surfaceRgb >> 16) & 0xFF) / 255.0f,
                                 ((surfaceRgb >> 8) & 0xFF) / 255.0f,
                                 (surfaceRgb & 0xFF) / 255.0f,
                                 IsLightTheme() ? 0.60f : 0.40f);
    params.tintMode = 2.0f;
    params.alpha = p;   // 表面色由 DrawGlass 统一乘 alpha
    DrawGlass(dialogRect, params, dl);

    const float titleSize = Dp(24.0f);
    const float bodySize = Dp(15.0f);
    const float buttonSize = Dp(16.0f);
    ImFont* f = font ? font : ImGui::GetFont();
    const int textRgb = IsLightTheme() ? 0x000000 : 0xFFFFFF;
    const ImU32 fg = ToImU32(Argb(p, textRgb));
    const ImU32 body = ToImU32(Argb(0.68f * p, textRgb));

    const float left = dialogRect.Min.x;
    const float top = dialogRect.Min.y;
    const float contentW = dialogRect.GetWidth();
    const float padX = Dp(28.0f) * scale;
    const float titleY = top + Dp(24.0f) * scale;
    const float bodyY = top + Dp(68.0f) * scale;
    dl->AddText(f, titleSize * scale, ImVec2(left + padX, titleY), fg,
                title ? title : "Dialog Title");
    const char* bodyText = message ? message : "This is a liquid glass dialog.";
    dl->AddText(f, bodySize * scale,
                ImVec2(left + Dp(24.0f) * scale, bodyY), body,
                bodyText, nullptr, contentW - Dp(48.0f) * scale);

    const float buttonGap = Dp(16.0f) * scale;
    const float buttonH = Dp(48.0f) * scale;
    const float buttonPad = Dp(24.0f) * scale;
    const float buttonW = (contentW - buttonPad * 2.0f - buttonGap) * 0.5f;
    const float buttonY = dialogRect.Max.y - buttonPad - buttonH;
    const ImRect cancelRect(ImVec2(left + buttonPad, buttonY),
                            ImVec2(left + buttonPad + buttonW, buttonY + buttonH));
    const ImRect okayRect(ImVec2(cancelRect.Max.x + buttonGap, buttonY),
                          ImVec2(cancelRect.Max.x + buttonGap + buttonW, buttonY + buttonH));

    ImGui::PushID(this);
    // 松手且仍在按钮上才算 (和 LiquidButton 一致, 按下后滑出可以取消); 旧版按下那一刻就触发
    ImGui::SetCursorScreenPos(cancelRect.Min);
    const bool cancelClicked = ImGui::InvisibleButton("##dialog_cancel", cancelRect.GetSize(),
                                                      ImGuiButtonFlags_MouseButtonLeft);
    ImGui::SetCursorScreenPos(okayRect.Min);
    const bool okayClicked = ImGui::InvisibleButton("##dialog_okay", okayRect.GetSize(),
                                                    ImGuiButtonFlags_MouseButtonLeft);
    ImGui::PopID();
    if (!closing) {
        if (cancelClicked) Close(1);
        if (okayClicked) Close(2);
    }

    dl->AddRectFilled(cancelRect.Min, cancelRect.Max,
                      ToImU32(Argb(0.12f * p, surfaceRgb)), buttonH * 0.5f);
    dl->AddRectFilled(okayRect.Min, okayRect.Max,
                      ToImU32(Argb(p, IsLightTheme() ? 0x0088FF : 0x0091FF)), buttonH * 0.5f);
    const char* cText = cancelText ? cancelText : "Cancel";
    const char* oText = okayText ? okayText : "Okay";
    ImVec2 cancelTextSize = f->CalcTextSizeA(buttonSize * scale, 1e6f, 0.0f, cText);
    ImVec2 okayTextSize = f->CalcTextSizeA(buttonSize * scale, 1e6f, 0.0f, oText);
    dl->AddText(f, buttonSize * scale,
                ImVec2(cancelRect.GetCenter().x - cancelTextSize.x * 0.5f,
                       cancelRect.GetCenter().y - cancelTextSize.y * 0.5f), fg, cText);
    dl->AddText(f, buttonSize * scale,
                ImVec2(okayRect.GetCenter().x - okayTextSize.x * 0.5f,
                       okayRect.GetCenter().y - okayTextSize.y * 0.5f),
                IM_COL32(255, 255, 255, (int)(255.0f * p)), oText);

    ImGui::End();
    return 0;
}

// ---------------------------------------------------------------------------
// LiquidButton
// ---------------------------------------------------------------------------
bool LiquidButton::Draw(const ImVec2& sizePx) {
    bool clicked = false;
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImRect rect(p, ImVec2(p.x + sizePx.x, p.y + sizePx.y));
    bool held = false;
    if (enabled) {
        ImGui::PushID(this);
        // InvisibleButton 的返回值 = 松手且仍在按钮上才触发 (和平面按钮一致, 按下后滑出可取消);
        // 旧版用 IsItemClicked() 是按下那一刻就触发, 和平面按钮不一致、也没法滑出取消
        const bool pressed = ImGui::InvisibleButton("##ytbl_btn", sizePx, ImGuiButtonFlags_MouseButtonLeft);
        ImGui::PopID();
        held = ImGui::IsItemActive();
        if (pressed) { clicked = true; clickCount++; }
    } else {
        ImGui::Dummy(sizePx);   // 只占位, 不收输入
    }

    if (interactive && held) {
        ImVec2 mp = ImGui::GetIO().MousePos;
        if (!wasPressed) highlight.Press(mp.x - p.x, mp.y - p.y);
        else             highlight.Move(mp.x - p.x, mp.y - p.y);
    } else if (wasPressed && !held) {
        highlight.Release();
    }
    wasPressed = held;
    Step(FrameDt());

    if (autoContentColor) contentColor = IsLightTheme() ? 0xFF000000 : 0xFFFFFFFF;

    GlassParams params;
    params.shape = GlassShape();
    params.effects.SetVibrancyEnabled(true);
    params.effects.SetBlurRadiusPx(Dp(2.0f));
    params.effects.SetLens(Dp(12.0f), Dp(24.0f), false, true);
    params.effects.SetChromaticAberration(0.28f);
    params.hasHighlight = true;
    params.highlight = Highlight();
    params.alpha = alpha;
    params.backdropFallback = customFallback ? backdropFallback : FrostedBackdrop();

    if (hasTint) {
        params.surfaceColor = tint;
        params.tintMode = 1.0f;
    } else if (hasSurface) {
        params.surfaceColor = surfaceColor;
        params.tintMode = 2.0f;
    }

    float pw = sizePx.x, ph = sizePx.y;
    float prog = highlight.GetPressProgress();
    float scale = Lerpf(1.0f, 1.0f + Dp(4.0f) / (ph > 1 ? ph : 1), prog);
    float maxOffset = pw < ph ? pw : ph;
    float ox = highlight.GetOffsetX(), oy = highlight.GetOffsetY();
    float tx = maxOffset * tanhf(0.05f * ox / (maxOffset > 0 ? maxOffset : 1));
    float ty = maxOffset * tanhf(0.05f * oy / (maxOffset > 0 ? maxOffset : 1));
    float maxDragScale = Dp(4.0f) / (ph > 1 ? ph : 1);
    float angle = atan2f(oy, ox);
    float sx = scale + maxDragScale * fabsf(cosf(angle) * ox / (pw > ph ? pw : ph)) * fminf(pw / ph, 1.0f);
    float sy = scale + maxDragScale * fabsf(sinf(angle) * oy / (pw > ph ? pw : ph)) * fminf(ph / pw, 1.0f);
    // 放大是按比例的 (高度 +4dp), 宽按钮横向会跟着多出一大截: 占满一行的按钮按下去两头各伸出几十像素,
    // 盖到面板外面和旁边的控件上. 横向最多一共放大 12dp, 普通宽度的按钮不受影响
    {
        const float growX = pw * maxDragScale;   // 按到底时横向一共多出来的像素
        if (growX > Dp(12.0f)) sx = 1.0f + (sx - 1.0f) * (Dp(12.0f) / growX);
    }

    ImVec2 center((rect.Min.x + rect.Max.x) * 0.5f, (rect.Min.y + rect.Max.y) * 0.5f);
    float halfW = pw * 0.5f * sx, halfH = ph * 0.5f * sy;
    ImRect drawRect(ImVec2(center.x - halfW + tx, center.y - halfH + ty),
                    ImVec2(center.x + halfW + tx, center.y + halfH + ty));

    params.ihProgress = interactive && highlight.IsHighlightVisible()
                        ? Clamp01(highlight.GetPressProgress()) * highlight.intensityScale_ : 0.0f;
    params.ihX = Clampf(highlight.GetPointerX(), 0, pw);
    params.ihY = Clampf(highlight.GetPointerY(), 0, ph);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    DrawGlass(drawRect, params, dl);

    ImFont* f = font ? font : ImGui::GetFont();
    float fontSize = textSizeSp * s_Density;
    if (fontSize < 8.0f) fontSize = 8.0f;
    ImVec2 ts = f->CalcTextSizeA(fontSize, 1e6f, 0.0f, label ? label : "");
    float cx0 = (drawRect.Min.x + drawRect.Max.x) * 0.5f - ts.x * 0.5f;
    float cy = (drawRect.Min.y + drawRect.Max.y) * 0.5f;
    ImU32 textCol = IM_COL32((contentColor >> 16) & 0xFF, (contentColor >> 8) & 0xFF,
                             contentColor & 0xFF, (contentColor >> 24) & 0xFF);
    if (label && label[0]) {
        if (contentShadowColor != 0) {
            const float off = 0.8f * s_Density + 0.5f;
            dl->AddText(f, fontSize, ImVec2(cx0 + off, cy - ts.y * 0.5f + off),
                        MulAlpha(ToImU32(contentShadowColor), alpha), label);
        }
        dl->AddText(f, fontSize, ImVec2(cx0, cy - ts.y * 0.5f), MulAlpha(textCol, alpha), label);
    }

    return clicked;
}

// ---------------------------------------------------------------------------
// LiquidToggle
// ---------------------------------------------------------------------------
bool LiquidToggle::Draw(const ImVec2& sizePx) {
    bool toggled = false;
    ImVec2 p = ImGui::GetCursorScreenPos();
    float trackW = Dp(64.0f), trackH = Dp(28.0f);
    float thumbW = Dp(40.0f), thumbH = Dp(24.0f);
    float trackX = p.x, trackY = p.y + (sizePx.y - trackH) * 0.5f;
    float thumbY = p.y + (sizePx.y - thumbH) * 0.5f;

    bool held = false, activated = false, deactivated = false;
    if (enabled) {
        ImGui::PushID(this);
        ImGui::InvisibleButton("##ytbl_toggle", sizePx, ImGuiButtonFlags_MouseButtonLeft);
        ImGui::PopID();
        held = ImGui::IsItemActive();
        activated = ImGui::IsItemActivated();
        deactivated = ImGui::IsItemDeactivated();
        if (touchActive && !held && !deactivated) {
            // 手势做到一半这个开关有几帧没画 (比如被切到别的页), 松手那一帧错过了: 收掉, 不翻转
            touchActive = false;
            didDrag = false;
            animation.UpdateValue(selected ? 1.0f : 0.0f);
            animation.Release();
        }
    } else {
        ImGui::Dummy(sizePx);   // 只占位, 不收输入
        if (touchActive) {      // 手势做到一半被禁用: 取消, 不翻转
            touchActive = false;
            didDrag = false;
            animation.UpdateValue(selected ? 1.0f : 0.0f);
            animation.Release();
        }
    }

    // 整个点击区都算数: 点一下翻转, 横向拖动跟手.
    // (旧版只认落在拇指矩形里的按下, 轨道其余部分和拇指上下方按了没反应, 却又把点击吃掉)
    if (activated) {
        const float mx = ImGui::GetIO().MousePos.x;
        lastRawX = downRawX = holdAnchorX = mx;
        touchActive = true;
        didDrag = false;
        heldSince = (float)ImGui::GetTime();
        animation.Press();
    }
    if (held && touchActive) {
        float now = ImGui::GetIO().MousePos.x;
        float dx = now - lastRawX;
        lastRawX = now;
        // 离按下点超过 8dp 才算拖 (手指点一下本来就会抖几个像素; 旧版单帧 > 2px 就算拖,
        // 结果是抖了一下的点击被当成 "拖了一点又没拖过半", 不翻转)
        if (fabsf(now - downRawX) > Dp(8.0f)) didDrag = true;
        if (MovedFromAnchor(now, holdAnchorX)) heldSince = (float)ImGui::GetTime();
        // 触屏丢 UP 事件的保险: 按住不动超过 2s 视为松手.
        // 只清激活项, 不去改 io.MouseDown: 手指其实还按着, 触摸层下一次上报会把它重新置回按下,
        // ImGui 就会当成又点了一次 —— 长按一个开关会翻过去、松手时又翻回来
        if ((double)heldSince > 0.0 && ImGui::GetTime() - (double)heldSince > 2.0) {
            ImGui::ClearActiveID();
            bool newSelected = didDrag ? animation.GetTargetValue() >= 0.5f : !selected;
            if (newSelected != selected) { selected = newSelected; toggled = true; }
            animation.UpdateValue(newSelected ? 1.0f : 0.0f);
            didDrag = false;
            animation.Release();
            touchActive = false;
        }
        if (touchActive) {
            float delta = dx / Dp(20.0f);
            animation.UpdateValue(Clampf(animation.GetTargetValue() + delta, 0.0f, 1.0f));
        }
    }
    if (deactivated && touchActive) {
        touchActive = false;
        bool newSelected;
        if (didDrag) newSelected = animation.GetTargetValue() >= 0.5f;
        else newSelected = !selected;
        if (newSelected != selected) { selected = newSelected; toggled = true; }
        animation.UpdateValue(newSelected ? 1.0f : 0.0f);
        didDrag = false;
        animation.Release();
    }
    Step(FrameDt());

    float value = animation.GetValue();
    float pressP = animation.GetPressProgress();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const int effectiveAccent =
        IsLightTheme() && accentColor == 0xFF30D158 ? 0xFF34C759 : accentColor;
    int track = IsLightTheme() ? Argb(1.0f, 0x787878)
                               : (opaqueTrack ? Argb(1.0f, trackColor & 0x00FFFFFF) : trackColor);
    ImU32 trackCol = MulAlpha(ToImU32(ColorLerp(track, effectiveAccent, Clamp01(value))), alpha);
    dl->AddRectFilled(ImVec2(trackX, trackY), ImVec2(trackX + trackW, trackY + trackH),
                      trackCol, trackH * 0.5f, 0);

    float padding = Dp(2.0f);
    float tx = Lerpf(padding, padding + Dp(20.0f), value);
    float velocity = animation.GetVelocity() / 50.0f;
    float sx = animation.GetScaleX() / (1.0f - Clampf(velocity * 0.75f, -0.2f, 0.2f));
    float sy = animation.GetScaleY() * (1.0f - Clampf(velocity * 0.25f, -0.2f, 0.2f));
    float tw = thumbW * sx, th = thumbH * sy;
    ImVec2 thumbPos(trackX + tx - (tw - thumbW) * 0.5f,
                    thumbY + (thumbH - th) * 0.5f);

    GlassParams params;
    params.shape = GlassShape();
    params.effects.SetVibrancyEnabled(true);
    params.effects.SetBlurRadiusPx(Dp(8.0f) * (1.0f - pressP));
    params.effects.SetLens(Dp(5.0f) * pressP, Dp(10.0f) * pressP, false, true);
    params.effects.SetChromaticAberration(1.0f);
    params.backdropScaleX = Lerpf(2.0f / 3.0f, 0.75f, pressP);
    params.backdropScaleY = Lerpf(0.0f, 0.75f, pressP);
    params.backdropMix = 1.0f;
    // 拇指: 平时是不透明的白, 按下去变成透镜玻璃 (白色表面淡出, 露出身后被放大的内容).
    // 捕获关着 (低质量档) 时没有 "身后的内容" 可露, 淡掉白色只会露出一块黑底色: 那就一直保持白色
    const float sa = IsBackdropEnabled() ? Clampf(1.0f - pressP, 0.0f, 1.0f) : 1.0f;
    params.surfaceColor = ImVec4(1, 1, 1, sa);
    params.tintMode = 2.0f;
    // 白色表面完全不透明时身后的内容一点都透不出来 (着色器算出来就是纯白): 不用捕获帧缓冲,
    // 省一次 glCopyTexSubImage2D 和 9 次采样的模糊. 按下、或者正在淡入淡出时才捕获
    params.useBackdrop = sa * Clamp01(alpha) < 0.999f;
    const ImVec4& pageBg = ImGui::GetStyleColorVec4(ImGuiCol_WindowBg);
    params.backdropFallback = ImVec4(pageBg.x, pageBg.y, pageBg.z, 1.0f);
    params.opaqueBackdrop = false;
    float hp = Clampf(pressP * pressHighlightIntensity, 0.0f, 1.0f);
    params.hasHighlight = hp > 0.001f;
    Highlight ambient = Highlight::Ambient();
    params.highlight = Highlight(ambient.widthDp / 1.5f, ambient.blurRadiusDp / 1.5f, hp, ambient.style);
    params.hasShadow = true;
    params.shadow = Shadow(4.0f, ((int)(255.0f * 0.05f + 0.5f) << 24));
    params.shadow.alpha = alpha;
    params.hasInnerShadow = pressP > 0.001f;
    params.innerShadow = InnerShadow(4.0f * pressP, pressP);
    params.alpha = alpha;

    DrawGlass(ImRect(thumbPos, ImVec2(thumbPos.x + tw, thumbPos.y + th)), params, dl);
    return toggled;
}

// ---------------------------------------------------------------------------
// LiquidSlider
// ---------------------------------------------------------------------------
bool LiquidSlider::Draw(const ImVec2& sizePx) {
    bool changed = false;
    ImVec2 p = ImGui::GetCursorScreenPos();
    float trackH = Dp(6.0f);
    float thumbW = Dp(40.0f), thumbH = Dp(24.0f);
    float trackY = p.y + (sizePx.y - trackH) * 0.5f;
    float thumbY = p.y + (sizePx.y - thumbH) * 0.5f;
    const float spanX = sizePx.x > 1 ? sizePx.x : 1;

    bool held = false, activated = false, deactivated = false;
    if (enabled) {
        ImGui::PushID(this);
        ImGui::InvisibleButton("##ytbl_slider", sizePx, ImGuiButtonFlags_MouseButtonLeft);
        ImGui::PopID();
        held = ImGui::IsItemActive();
        activated = ImGui::IsItemActivated();
        deactivated = ImGui::IsItemDeactivated();
        if ((dragging || trackTapPending) && !held && !deactivated) {
            // 手势做到一半这个滑块有几帧没画, 松手那一帧错过了: 收掉, 值停在当前位置
            dragging = false;
            trackTapPending = false;
            animation.Release();
        }
    } else {
        ImGui::Dummy(sizePx);   // 只占位, 不收输入
        if (dragging || trackTapPending) {   // 手势做到一半被禁用: 取消, 值停在当前位置
            dragging = false;
            trackTapPending = false;
            animation.Release();
        }
    }

    if (activated) {
        float mx = ImGui::GetIO().MousePos.x;
        holdAnchorX = mx;
        float prog0 = Clamp01(animation.GetProgress());
        float raw0 = -thumbW * 0.5f + sizePx.x * prog0;
        float tx0 = Clampf(raw0, -thumbW * 0.25f, sizePx.x - thumbW * 0.75f);
        float tl = p.x + tx0, tr = p.x + tx0 + thumbW;
        // 按在拇指上 = 跟手拖; 按在轨道别处 = 松手时跳过去.
        // "在不在拇指上" 只看横向 (两边再各放宽 6dp), 不看纵向: 拇指只有 24dp 高, 手指稍微偏上偏下
        // 就会被当成点轨道 —— 拖的时候不跟手, 松手才猛地跳一下
        const float slop = Dp(6.0f);
        if (mx < tl - slop || mx > tr + slop) {
            trackTapPending = true;
            animation.Press();
        } else {
            dragging = true;
            didDrag = false;
            lastRawX = mx;
            animation.Press();
        }
        heldSince = (float)ImGui::GetTime();
    }
    if (held && (dragging || trackTapPending)) {
        if ((double)heldSince > 0.0 && ImGui::GetTime() - (double)heldSince > 2.0) {
            ImGui::GetIO().MouseDown[0] = false;
            ImGui::ClearActiveID();
            if (dragging) {
                dragging = false;
                animation.Release();
            }
            if (trackTapPending) {
                trackTapPending = false;
                float mx = ImGui::GetIO().MousePos.x;
                float prog = Clampf((mx - p.x) / spanX, 0.0f, 1.0f);
                value = Clampf(rangeStart + (rangeEnd - rangeStart) * prog, rangeStart, rangeEnd);
                animation.AnimateToValue(value);
                changed = true;
            }
        }
    }
    if (held && dragging) {
        float mx = ImGui::GetIO().MousePos.x;
        float dx = mx - lastRawX;
        lastRawX = mx;
        if (dx != 0.0f) {
            didDrag = true;
            changed = true;
        }
        if (MovedFromAnchor(mx, holdAnchorX)) heldSince = (float)ImGui::GetTime();
        float target = animation.GetTargetValue() + (rangeEnd - rangeStart) * (dx / spanX);
        value = Clampf(target, rangeStart, rangeEnd);
        animation.UpdateValue(value);
    }
    if (deactivated) {
        if (dragging) {
            dragging = false;
            animation.Release();
        }
        if (trackTapPending) {
            trackTapPending = false;
            float mx = ImGui::GetIO().MousePos.x;
            float prog = Clampf((mx - p.x) / spanX, 0.0f, 1.0f);
            value = Clampf(rangeStart + (rangeEnd - rangeStart) * prog, rangeStart, rangeEnd);
            animation.AnimateToValue(value);
            changed = true;
        }
    }
    Step(FrameDt());

    float progress = Clamp01(animation.GetProgress());
    float pressP = animation.GetPressProgress();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const int effectiveAccent =
        IsLightTheme() && accentColor == 0xFF0091FF ? 0xFF0088FF : accentColor;
    int track = IsLightTheme() ? Argb(0.20f, 0x787878) : trackColor;

    float raw = -thumbW * 0.5f + sizePx.x * progress;
    float tx = Clampf(raw, -thumbW * 0.25f, sizePx.x - thumbW * 0.75f);
    float velocity = animation.GetVelocity() / 10.0f;
    float sx = animation.GetScaleX() / (1.0f - Clampf(velocity * 0.75f, -0.2f, 0.2f));
    float sy = animation.GetScaleY() * (1.0f - Clampf(velocity * 0.25f, -0.2f, 0.2f));
    float tw = thumbW * sx, th = thumbH * sy;
    ImVec2 thumbPos(p.x + tx - (tw - thumbW) * 0.5f,
                    thumbY + (thumbH - th) * 0.5f);

    dl->AddRectFilled(ImVec2(p.x, trackY), ImVec2(p.x + sizePx.x, trackY + trackH),
                      MulAlpha(ToImU32(track), alpha), trackH * 0.5f, 0);
    float fillW = sizePx.x * progress;
    if (fillW > 0.5f) {
        float fillRadius = (fillW < trackH ? fillW : trackH) * 0.5f;
        dl->AddRectFilled(ImVec2(p.x, trackY), ImVec2(p.x + fillW, trackY + trackH),
                          MulAlpha(ToImU32(effectiveAccent), alpha), fillRadius, 0);
    }

    GlassParams params;
    params.shape = GlassShape();
    params.effects.SetVibrancyEnabled(true);
    params.effects.SetBlurRadiusPx(Dp(8.0f) * (1.0f - pressP));
    params.effects.SetLens(Dp(10.0f) * pressP, Dp(14.0f) * pressP, false, true);
    params.effects.SetChromaticAberration(1.0f);
    // 和开关的拇指一样: 捕获关着时一直保持白色; 白色表面不透明时不捕获 (见 LiquidToggle::Draw)
    float sa = IsBackdropEnabled() ? Clampf(1.0f - pressP, 0.0f, 1.0f) : 1.0f;
    params.surfaceColor = ImVec4(1, 1, 1, sa);
    params.tintMode = 2.0f;
    params.useBackdrop = sa * Clamp01(alpha) < 0.999f;
    params.backdropFallback = FrostedBackdrop();
    params.opaqueBackdrop = false;
    float hp = Clampf(pressP * pressHighlightIntensity, 0.0f, 1.0f);
    params.hasHighlight = hp > 0.001f;
    Highlight ambient = Highlight::Ambient();
    params.highlight = Highlight(ambient.widthDp / 1.5f, ambient.blurRadiusDp / 1.5f, hp, ambient.style);
    params.hasShadow = true;
    params.shadow = Shadow(4.0f, ((int)(255.0f * 0.05f + 0.5f) << 24));
    params.hasInnerShadow = pressP > 0.001f;
    params.innerShadow = InnerShadow(4.0f * pressP, pressP);

    params.backdropScaleX = Lerpf(2.0f / 3.0f, 1.0f, pressP);
    params.backdropScaleY = Lerpf(0.0f, 1.0f, pressP);
    params.backdropMix = 1.0f;
    params.shadow.alpha = alpha;
    params.alpha = alpha;
    DrawGlass(ImRect(thumbPos, ImVec2(thumbPos.x + tw, thumbPos.y + th)), params, dl);
    return changed;
}

// ---------------------------------------------------------------------------
// LiquidBottomTabs
// ---------------------------------------------------------------------------
bool LiquidBottomTabs::Draw(const ImVec2& sizePx) {
    changed = false;
    ImVec2 p = ImGui::GetCursorScreenPos();
    int n = count > 0 ? count : 1;
    if (n > 8) n = 8;

    float panelH = Dp(64.0f);
    float innerH = Dp(56.0f);
    float inset = Dp(4.0f);
    float panelY = p.y + (sizePx.y - panelH) * 0.5f;
    float tabWidth = (sizePx.x - Dp(8.0f)) / (float)n;
    if (tabWidth < 1.0f) tabWidth = 1.0f;
    // 指示器的取值范围跟着标签个数走 (旧版写死成 0..3: 5 个以上的标签指示器到不了最后几个)
    animation.SetRange(0.0f, (float)(n - 1));

    ImGui::PushID(this);
    ImGui::InvisibleButton("##ytbl_tabs", sizePx, ImGuiButtonFlags_MouseButtonLeft);
    ImGui::PopID();
    bool held = ImGui::IsItemActive();
    if (touchActive && !held && !ImGui::IsItemDeactivated()) {
        // 手势做到一半这个标签栏有几帧没画, 松手那一帧错过了: 收掉, 回到当前选中的标签
        touchActive = false;
        gestureMoved = false;
        releaseHandled = false;
        interactive.Release();
        animation.AnimateToValue((float)selected);
        panelOffsetSpring.AnimateTo(0.0f);
        panelOffsetActive = true;
    }
    if (!held && !touchActive) gestureMoved = false;
    if (ImGui::IsItemActivated()) {
        lastRawX = ImGui::GetIO().MousePos.x;
        gestureDownX = holdAnchorX = ImGui::GetIO().MousePos.x;
        gestureDownY = holdAnchorY = ImGui::GetIO().MousePos.y;
        gestureMoved = false;
        releaseHandled = false;
        touchActive = true;
        heldSince = (float)ImGui::GetTime();
        interactive.Press(ImGui::GetIO().MousePos.x - p.x, ImGui::GetIO().MousePos.y - p.y);
        animation.Press();
        panelOffsetSpring.SnapTo(rawDragOffsetPx);
    }
    if (held && touchActive) {
        if ((double)heldSince > 0.0 && ImGui::GetTime() - (double)heldSince > 2.0) {
            ImGui::GetIO().MouseDown[0] = false;
            ImGui::ClearActiveID();
            touchActive = false;
            releaseHandled = true;
            interactive.Release();
            int healTarget = (int)lroundf(animation.GetTargetValue());
            if (!gestureMoved) {
                const float localX = ImGui::GetIO().MousePos.x - (p.x + inset);
                healTarget = (int)floorf(localX / tabWidth);
            }
            if (healTarget < 0) healTarget = 0;
            if (healTarget > n - 1) healTarget = n - 1;
            if (healTarget != selected) { selected = healTarget; changed = true; }
            animation.AnimateToValue((float)healTarget);
            panelOffsetSpring.AnimateTo(0.0f);
            panelOffsetActive = true;
            didTapSelect = true;
        }
        float mx = ImGui::GetIO().MousePos.x, my = ImGui::GetIO().MousePos.y;
        float dx = mx - lastRawX;
        lastRawX = mx;
        float ddx = mx - gestureDownX, ddy = my - gestureDownY;
        if (ddx * ddx + ddy * ddy > Dp(8.0f) * Dp(8.0f)) gestureMoved = true;
        const bool movedX = MovedFromAnchor(mx, holdAnchorX), movedY = MovedFromAnchor(my, holdAnchorY);
        if (movedX || movedY) heldSince = (float)ImGui::GetTime();
        float target = animation.GetTargetValue() + dx / tabWidth;
        animation.UpdateValue(Clampf(target, 0.0f, (float)(n - 1)));
        rawDragOffsetPx += dx;
        panelOffsetSpring.SnapTo(rawDragOffsetPx);
        interactive.Move(mx - p.x, my - p.y);
    }
    if (ImGui::IsItemDeactivated() && touchActive && !releaseHandled) {
        const ImVec2 releasePos = ImGui::GetIO().MousePos;
        const bool wasTap = !gestureMoved;
        touchActive = false;
        releaseHandled = true;
        interactive.Release();

        int target = (int)lroundf(animation.GetTargetValue());
        if (wasTap) {
            const float localX = releasePos.x - (p.x + inset);
            target = (int)floorf(localX / tabWidth);
        }
        if (target < 0) target = 0;
        if (target > n - 1) target = n - 1;
        if (target != selected) { selected = target; changed = true; }
        animation.AnimateToValue((float)target);
        panelOffsetSpring.AnimateTo(0.0f);
        panelOffsetActive = true;
        didTapSelect = true;
    }
    if (!held && !ImGui::IsMouseDown(0)) {
        didTapSelect = false;
        releaseHandled = false;
    }

    const float dt = FrameDt();
    Step(dt);
    if (panelOffsetActive) {
        bool active = panelOffsetSpring.Step(dt);
        rawDragOffsetPx = panelOffsetSpring.value;
        if (!active) panelOffsetActive = false;
    }

    float pressP = animation.GetPressProgress();
    float value = animation.GetValue();
    float panelOffset = 0.0f;
    if (sizePx.x > 0) {
        float fraction = Clampf(rawDragOffsetPx / sizePx.x, -1.0f, 1.0f);
        float sign = fraction < 0.0f ? -1.0f : (fraction > 0.0f ? 1.0f : 0.0f);
        panelOffset = Dp(4.0f) * sign * EaseOut(fabsf(fraction));
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();

    float ihP = 0.0f;
    if (interactive.IsHighlightVisible()) {
        ihP = Clamp01(interactive.GetPressProgress()) * interactive.intensityScale_;
    }

    float panelScale = Lerpf(1.0f, 1.0f + Dp(16.0f) / (sizePx.x > 1 ? sizePx.x : 1), pressP);
    float pw2 = sizePx.x * panelScale, ph2 = panelH * panelScale;
    ImVec2 panelMin(p.x + (sizePx.x - pw2) * 0.5f + panelOffset,
                    panelY + (panelH - ph2) * 0.5f);
    ImRect panelRect(panelMin, ImVec2(panelMin.x + pw2, panelMin.y + ph2));

    {
        GlassParams params;
        params.shape = GlassShape();
        params.effects.SetVibrancyEnabled(true);
        params.effects.SetBlurRadiusPx(Dp(8.0f));
        params.effects.SetLens(Dp(24.0f), Dp(24.0f));
        const int container = IsLightTheme() && containerColor == 0x66121212
            ? 0x66FAFAFA : containerColor;
        params.surfaceColor = ArgbToVec4(container);
        params.tintMode = 2.0f;
        params.backdropFallback = FrostedBackdrop();
        params.opaqueBackdrop = false;
        params.hasHighlight = true;
        params.highlight = Highlight();
        params.hasShadow = true;
        params.shadow = Shadow();
        params.hasInnerShadow = false;
        if (ihP > 0.001f) {
            float xg = (value + 0.5f) * tabWidth + panelOffset;
            float indCx = pw2 * 0.5f + (xg - sizePx.x * 0.5f) * panelScale;
            params.ihProgress = ihP;
            params.ihX = Clampf(indCx, 0.0f, pw2);
            params.ihY = Clampf(ph2 * 0.5f, 0.0f, ph2);
        }
        DrawGlass(panelRect, params, dl);
    }

    const int accent =
        IsLightTheme() && accentColor == 0xFF0091FF ? 0xFF0088FF : accentColor;

    float indW = tabWidth;
    float indH = innerH;
    float indX = p.x + inset + value * tabWidth + panelOffset;
    float indY = panelY + inset;
    ImRect indRect(ImVec2(indX, indY), ImVec2(indX + indW, indY + indH));

    float velocity = animation.GetVelocity() / 10.0f;
    float isx = animation.GetScaleX() / (1.0f - Clampf(velocity * 0.75f, -0.2f, 0.2f));
    float isy = animation.GetScaleY() * (1.0f - Clampf(velocity * 0.25f, -0.2f, 0.2f));
    float iw = indW * isx, ih = indH * isy;
    ImVec2 indMin(indRect.Min.x - (iw - indW) * 0.5f, indRect.Min.y - (ih - indH) * 0.5f);
    ImRect indVisual(indMin, ImVec2(indMin.x + iw, indMin.y + ih));

    const float tabTextSize = Dp(12.0f);
    ImFont* tabFont = font ? font : ImGui::GetFont();
    const ImU32 labelCol = IsLightTheme()
        ? ToImU32(Argb(1.0f, 0x000000))
        : ToImU32(Argb(1.0f, 0xFFFFFF));

    for (int i = 0; i < n; i++) {
        float cx = p.x + inset + tabWidth * ((float)i + 0.5f) + panelOffset;
        float cy = (panelY + inset) + innerH * 0.5f;
        ImVec2 ts = tabFont->CalcTextSizeA(tabTextSize, 1e6f, 0.0f, labels[i] ? labels[i] : "");
        ImU32 col = (i == selected) ? ToImU32(accent) : labelCol;
        dl->AddText(tabFont, tabTextSize, ImVec2(cx - ts.x * 0.5f, cy - ts.y * 0.5f), col,
                    labels[i] ? labels[i] : "");
    }

    {
        GlassParams params;
        params.shape = GlassShape();
        params.effects.SetVibrancyEnabled(false);
        params.effects.SetBlurRadiusPx(0.0f);
        params.effects.SetLens(Dp(10.0f) * pressP, Dp(14.0f) * pressP, false, true);
        params.effects.SetChromaticAberration(0.35f + 0.75f * pressP);
        params.backdropScaleX = 1.0f;
        params.backdropScaleY = 1.0f;
        params.backdropMix = 0.0f;
        float ea = Clampf(0.1f * (1.0f - pressP), 0.0f, 1.0f);
        float ba = Clampf(0.03f * pressP, 0.0f, 1.0f);
        float outA = ba + ea * (1.0f - ba);
        const float edgeColor = IsLightTheme() ? 0.0f : 1.0f;
        const float edgeOut = outA > 0.0001f
            ? (edgeColor * ea * (1.0f - ba)) / outA : 0.0f;
        params.surfaceColor = ImVec4(edgeOut, edgeOut, edgeOut, outA);
        params.tintMode = 2.0f;
        params.backdropFallback = FrostedBackdrop();
        params.opaqueBackdrop = false;
        float hp = Clampf(pressP * pressHighlightIntensity, 0.0f, 1.0f);
        params.hasHighlight = hp > 0.001f;
        params.highlight = Highlight(0.5f, 0.25f, hp, HighlightStyle::Default());
        params.hasShadow = pressP > 0.001f;
        params.shadow = Shadow(24.0f, 0.0f, 4.0f, ((int)(255.0f * 0.1f + 0.5f) << 24), pressP);
        params.hasInnerShadow = pressP > 0.001f;
        params.innerShadow = InnerShadow(8.0f * pressP, pressP);
        DrawGlass(indVisual, params, dl);
    }

    if (interactive.IsAnimating() || interactive.IsHighlightVisible()) {
        interactive.Step(dt);
    }

    return changed;
}

}
