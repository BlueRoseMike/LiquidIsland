/**
 * ytbl 液态玻璃 - 背景捕获
 * 把当前帧缓冲中玻璃矩形身后的区域 glCopyTexSubImage2D 到一张复用纹理.
 * 纹理只增不减 (按 256 像素一档扩容), 采样参数在创建时设置一次即可.
 */
#pragma once

#include <GLES3/gl3.h>
#include <imgui.h>

namespace ytbl {

inline GLuint s_CaptureTex = 0;
inline int s_CaptureW = 0;
inline int s_CaptureH = 0;

inline void SetCaptureTexParams() {
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

// 返回捕获纹理 (已绑定到当前激活纹理单元的 GL_TEXTURE_2D). 0 = 失败
inline GLuint EnsureCaptureTexture(int w, int h) {
    if (w <= 0 || h <= 0) return 0;
    if (s_CaptureTex == 0) {
        glGenTextures(1, &s_CaptureTex);
        glBindTexture(GL_TEXTURE_2D, s_CaptureTex);
        SetCaptureTexParams();
    } else {
        glBindTexture(GL_TEXTURE_2D, s_CaptureTex);
    }
    if (w > s_CaptureW || h > s_CaptureH) {
        // 按 256 像素一档往上取整: 面板第一次展开时捕获区每帧都大一点, 不取整的话每帧都要重新分配一次纹理
        // (120 帧下头四十来帧, 帧帧都在丢掉旧纹理、申请一张稍大的). 着色器按实际捕获的大小采样, 多出来的边角用不到
        const int newW = w > s_CaptureW ? ((w + 255) & ~255) : s_CaptureW;
        const int newH = h > s_CaptureH ? ((h + 255) & ~255) : s_CaptureH;
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, newW, newH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        s_CaptureW = newW;
        s_CaptureH = newH;
    }
    return s_CaptureTex;
}

// (x,y) 为左上角原点的屏幕像素坐标; 内部转换为 GL 的左下角原点
inline bool CaptureRegion(int x, int y, int w, int h, int screenW, int screenH) {
    (void)screenW;
    if (w <= 0 || h <= 0) return false;
    if (!EnsureCaptureTexture(w, h)) return false;
    int glY = screenH - (y + h);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, x, glY, w, h);
    return glGetError() == GL_NO_ERROR;
}

inline void ReleaseCapture() {
    if (s_CaptureTex != 0) {
        glDeleteTextures(1, &s_CaptureTex);
        s_CaptureTex = 0;
    }
    s_CaptureW = 0;
    s_CaptureH = 0;
}

// EGL 上下文已经没了 (例如 Surface 重建) 时调用: 只丢弃句柄, 不调用 GL
inline void ForgetCapture() {
    s_CaptureTex = 0;
    s_CaptureW = 0;
    s_CaptureH = 0;
}

}
