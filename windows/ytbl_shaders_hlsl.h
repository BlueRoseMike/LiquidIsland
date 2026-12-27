/**
 * ytbl 液态玻璃 - HLSL (vs_4_0 / ps_4_0) 折射 / 模糊 / 色散 着色器
 * 由 ytbl_shaders.h 的 GLSL ES 3.00 版逐行移植, 结果一致. 和 GLSL 版的区别:
 *   - 捕获纹理第 0 行 = 捕获区上沿 (CopySubresourceRegion), 不像 glCopyTexSubImage2D 那样上下颠倒, contentUv 不翻转
 *   - 采样用 SampleLevel: 色散分支按像素分叉, 里面不能用需要导数的 Sample (捕获纹理只有一级 mip, 结果相同)
 *   - 顶点着色器用 SV_VertexID 生成两个三角形, 不需要顶点缓冲 / 输入布局
 * cbuffer 每行正好 16 字节, 和 ytbl.cpp 里的 GlassCB 一一对应
 */
#pragma once

namespace ytbl {

inline const char* const kGlassShaderHlsl = R"HLSL(
cbuffer GlassCB : register(b0)
{
    float4 uNdcRect;
    float2 uSize;              float2 uCaptureOriginOffset;
    float2 uCaptureSize;       float2 uCaptureTextureSize;
    float4 uCornerRadii;
    float  uRefractionHeight;  float uRefractionAmount; float uDepthEffect;   float uDispersion;
    float  uBlurRadius;        float uOpacity;          float uVibrancy;      float uTintMode;
    float3 uColorCtrl;         float uUseTexture;
    float4 uSurfaceColor;
    float  uHighlightMode;     float uHighlightColorAlpha; float uHighlightAngle; float uHighlightFalloff;
    float  uHighlightAlpha;    float uHighlightWidth;   float uHighlightBlur; float uOpaque;
    float4 uHighlightColor;
    float4 uFallback;
    float  uBackdropScaleX;    float uBackdropScaleY;   float uBackdropMix;   float uInnerShadowRadius;
    float4 uInnerShadowColor;
    float2 uInnerShadowOffset; float uInnerShadowAlpha; float uIHMode;
    float2 uIHPosition;        float uIHRadius;         float uIHAlpha;
};
Texture2D    uContent : register(t0);
SamplerState uSampler : register(s0);

struct VSOut { float4 pos : SV_POSITION; float2 coord : TEXCOORD0; };

VSOut VSMain(uint id : SV_VertexID)
{
    // (0,0) (1,0) (1,1) / (0,0) (1,1) (0,1)
    float2 t = float2((id == 1u || id == 2u || id == 4u) ? 1.0 : 0.0,
                      (id == 2u || id == 4u || id == 5u) ? 1.0 : 0.0);
    VSOut o;
    o.pos = float4(lerp(uNdcRect.x, uNdcRect.z, t.x), lerp(uNdcRect.y, uNdcRect.w, t.y), 0.0, 1.0);
    o.coord = t * uSize;
    return o;
}

float radiusAt(float2 coord, float4 radii)
{
    if (coord.x >= 0.0) return coord.y <= 0.0 ? radii.y : radii.z;
    return coord.y <= 0.0 ? radii.x : radii.w;
}
float sdRoundedRect(float2 coord, float2 halfSize, float radius)
{
    float2 cornerCoord = abs(coord) - (halfSize - float2(radius, radius));
    float outside = length(max(cornerCoord, float2(0.0, 0.0))) - radius;
    float inside = min(max(cornerCoord.x, cornerCoord.y), 0.0);
    return outside + inside;
}
float2 gradSdRoundedRect(float2 coord, float2 halfSize, float radius)
{
    float2 cornerCoord = abs(coord) - (halfSize - float2(radius, radius));
    float2 sgn = float2(sign(coord));
    if (cornerCoord.x >= 0.0 || cornerCoord.y >= 0.0) {
        float2 g = max(cornerCoord, float2(0.0, 0.0));
        float gl = length(g);
        return sgn * (gl > 0.0001 ? g / max(gl, 0.0001) : float2(0.0, 0.0));
    }
    float gradX = step(cornerCoord.y, cornerCoord.x);
    return sgn * float2(gradX, 1.0 - gradX);
}
float circleMap(float x)
{
    float safeX = clamp(x, 0.0, 1.0);
    return 1.0 - sqrt(max(1.0 - safeX * safeX, 0.0));
}
float2 safeNormalize(float2 v)
{
    float len = length(v);
    return len > 0.0001 ? v / max(len, 0.0001) : float2(0.0, 0.0);
}
float2 contentUv(float2 pixel)
{
    float2 storage = max(uCaptureTextureSize, float2(1.0, 1.0));
    float2 valid = max((uCaptureSize - float2(0.5, 0.5)) / storage, float2(0.0, 0.0));
    return clamp(pixel / storage, float2(0.0, 0.0), valid);
}
float4 backdropSample(float2 pixel)
{
    float4 c = uContent.SampleLevel(uSampler, contentUv(pixel), 0.0);
    float fbA = saturate(c.a);
    c.rgb += uFallback.rgb * uFallback.a * (1.0 - fbA);
    c.a = fbA + uFallback.a * (1.0 - fbA);
    return c;
}
float4 sampleContent(float2 coord)
{
    float2 pixel = coord + uCaptureOriginOffset;
    float4 base = backdropSample(pixel);
    float mixAmount = saturate(uBackdropMix);
    if (mixAmount <= 0.0) return base;
    float2 scale = float2(uBackdropScaleX, uBackdropScaleY);
    if (scale.x <= 0.001 || scale.y <= 0.001) return base;
    float2 center = uCaptureSize * 0.5;
    float2 transformedPixel = center + (pixel - center) / scale;
    float4 layer = backdropSample(transformedPixel) * mixAmount;
    return layer + base * (1.0 - layer.a);
}
float4 blurContent(float2 coord, float radius)
{
    if (uUseTexture < 0.5) return uFallback;
    float4 c;
    if (radius <= 0.5) {
        c = sampleContent(coord);
    } else {
        float stepSize = radius * 0.5;
        float2 diag = float2(stepSize, stepSize) * 0.7;
        c  = sampleContent(coord);
        c += sampleContent(coord + float2(stepSize, 0.0));
        c += sampleContent(coord - float2(stepSize, 0.0));
        c += sampleContent(coord + float2(0.0, stepSize));
        c += sampleContent(coord - float2(0.0, stepSize));
        c += sampleContent(coord + diag);
        c += sampleContent(coord + float2(diag.x, -diag.y));
        c += sampleContent(coord + float2(-diag.x, diag.y));
        c += sampleContent(coord - diag);
        c /= 9.0;
    }
    if (c.a <= 0.001) return float4(0.0, 0.0, 0.0, 0.0);
    c.rgb = saturate(c.rgb / c.a);
    if (uOpaque > 0.5 && c.a > 0.001) c.a = 1.0;
    return c;
}
float3 applyColorControls(float3 c, float3 bcs)
{
    float brightness = bcs.x;
    float contrast = bcs.y;
    float saturation = bcs.z;
    float invSat = 1.0 - saturation;
    float3 lum = float3(0.213, 0.715, 0.072) * invSat;
    float t = 0.5 - contrast * 0.5 + brightness;
    return float3(dot(c, contrast * (lum + float3(saturation, 0.0, 0.0))) + t,
                  dot(c, contrast * (lum + float3(0.0, saturation, 0.0))) + t,
                  dot(c, contrast * (lum + float3(0.0, 0.0, saturation))) + t);
}

float4 PSMain(VSOut input) : SV_Target
{
    float2 vCoord = input.coord;
    float2 halfSize = uSize * 0.5;
    float2 centeredCoord = vCoord - halfSize;
    float radius = radiusAt(centeredCoord, uCornerRadii);
    float sd = sdRoundedRect(centeredCoord, halfSize, radius);
    float2 contentCoord = vCoord;
    float d = 0.0;
    float2 grad = float2(0.0, 0.0);
    bool lensOn = uRefractionHeight > 0.0001 && uRefractionAmount > 0.0;
    bool inBand = lensOn && (-sd < uRefractionHeight);
    if (inBand) {
        float sdC = min(sd, 0.0);
        d = circleMap(1.0 - (-sdC / uRefractionHeight)) * (-uRefractionAmount);
        float gradRadius = min(radius * 1.5, min(halfSize.x, halfSize.y));
        grad = safeNormalize(gradSdRoundedRect(centeredCoord, halfSize, gradRadius)
                             + uDepthEffect * safeNormalize(centeredCoord));
        contentCoord = vCoord + d * grad;
    }
    float4 color;
    if (inBand && uDispersion > 0.0) {
        float edgeX = abs(centeredCoord.x / max(halfSize.x, 0.001));
        float edgeY = abs(centeredCoord.y / max(halfSize.y, 0.001));
        float dispersionIntensity = uDispersion * clamp(edgeX * edgeY, 0.0, 1.0);
        float2 dispersedCoord = d * grad * dispersionIntensity;
        color = float4(0.0, 0.0, 0.0, 0.0);
        float4 red = blurContent(contentCoord + dispersedCoord, uBlurRadius);
        color.r += red.r / 3.5; color.a += red.a / 7.0;
        float4 orange = blurContent(contentCoord + dispersedCoord * (2.0 / 3.0), uBlurRadius);
        color.r += orange.r / 3.5; color.g += orange.g / 7.0; color.a += orange.a / 7.0;
        float4 yellow = blurContent(contentCoord + dispersedCoord * (1.0 / 3.0), uBlurRadius);
        color.r += yellow.r / 3.5; color.g += yellow.g / 3.5; color.a += yellow.a / 7.0;
        float4 green = blurContent(contentCoord, uBlurRadius);
        color.g += green.g / 3.5; color.a += green.a / 7.0;
        float4 cyan = blurContent(contentCoord - dispersedCoord * (1.0 / 3.0), uBlurRadius);
        color.g += cyan.g / 3.5; color.b += cyan.b / 3.0; color.a += cyan.a / 7.0;
        float4 blue = blurContent(contentCoord - dispersedCoord * (2.0 / 3.0), uBlurRadius);
        color.b += blue.b / 3.0; color.a += blue.a / 7.0;
        float4 purple = blurContent(contentCoord - dispersedCoord, uBlurRadius);
        color.r += purple.r / 7.0; color.b += purple.b / 3.0; color.a += purple.a / 7.0;
        color.a = clamp(color.a, 0.0, 1.0);
    } else {
        color = blurContent(contentCoord, uBlurRadius);
    }
    float3 bcs = uColorCtrl;
    if (uVibrancy > 0.5) bcs.z *= 1.5;
    color.rgb = applyColorControls(color.rgb, bcs);
    color.a *= uOpacity;
    if (uTintMode > 1.5) {
        color = float4(lerp(color.rgb, uSurfaceColor.rgb, uSurfaceColor.a),
                       color.a + uSurfaceColor.a * (1.0 - color.a));
    } else if (uTintMode > 0.5) {
        float luma = dot(color.rgb, float3(0.213, 0.715, 0.072));
        float3 hue = uSurfaceColor.rgb * (0.35 + 1.3 * luma);
        color.rgb = lerp(color.rgb, hue, 0.75 * uSurfaceColor.a);
        color.a = max(color.a, 0.75 * uSurfaceColor.a);
    }
    if (uHighlightMode > 0.5) {
        float gradRadius = min(radius * 1.5, min(halfSize.x, halfSize.y));
        float2 hgrad = gradSdRoundedRect(centeredCoord, halfSize, gradRadius);
        float edgeDistance = abs(sd);
        float edgeBand = 1.0 - smoothstep(max(uHighlightWidth - uHighlightBlur, 0.0),
                                          uHighlightWidth + uHighlightBlur, edgeDistance);
        float hd = dot(hgrad, float2(cos(uHighlightAngle), sin(uHighlightAngle)));
        float intensity = pow(abs(hd), max(uHighlightFalloff, 0.001));
        if (uHighlightMode > 2.5) {
            float ha = uHighlightAlpha * uHighlightColorAlpha * edgeBand;
            color.rgb += uHighlightColor.rgb * ha; color.a = saturate(color.a + ha);
        } else if (uHighlightMode > 1.5) {
            float ha = intensity * edgeBand * uHighlightAlpha * step(0.0, hd);
            color.rgb = lerp(color.rgb, float3(1.0, 1.0, 1.0), ha); color.a += ha * (1.0 - color.a);
        } else {
            float ha = intensity * edgeBand * uHighlightAlpha;
            color.rgb += uHighlightColor.rgb * ha; color.a = saturate(color.a + ha);
        }
    }
    if (uInnerShadowAlpha > 0.001) {
        float2 offCoord = centeredCoord - uInnerShadowOffset;
        float isd = sdRoundedRect(offCoord, halfSize, radius);
        float mask = saturate(isd / max(uInnerShadowRadius, 1.0));
        float insideA = saturate(0.5 - sd);
        float sa = mask * insideA * uInnerShadowAlpha;
        color.rgb = lerp(color.rgb, uInnerShadowColor.rgb, sa);
        color.a += sa * (1.0 - color.a);
    }
    if (uIHMode > 0.5 && uIHAlpha > 0.001) {
        float p = uIHAlpha;
        float spot = 1.0 - smoothstep(uIHRadius * 0.5, uIHRadius, distance(vCoord, uIHPosition));
        float add = 0.08 * p + 0.15 * p * spot;
        color.rgb += float3(add, add, add);
        color.a = saturate(color.a + add);
    }
    float edgeWidth = max(fwidth(sd), 0.75);
    color.a *= 1.0 - smoothstep(0.0, edgeWidth, sd);
    return color;
}
)HLSL";

}
