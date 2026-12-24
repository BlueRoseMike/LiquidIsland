#pragma once

#include <linux/input.h>
#include <vector>
#include <functional>
#include "VectorStruct.h"
#include "TouchPointer.h"

namespace Touch {
    struct touchObj {
        My_Vector2 pos{};
        int id = 0;
        bool isDown = false;
        bool uiCaptured = false;   // 这根手指按下时落在菜单上且没开穿透: 只给菜单用, 不转发给游戏 (直到抬起)
    };

    struct Device {
        int fd;
        float S2TX;
        float S2TY;
        input_absinfo absX, absY;
        touchObj Finger[10];

        Device() { memset((void *) this, 0, sizeof(*this)); }
    };

    // 返回 false = 没找到触摸屏, 或建不了虚拟触摸屏 (多半是没有 root). 失败时不会留下被独占的触摸屏.
    bool Init(const My_Vector2 &s, bool p_readOnly);

    void Close();

    void Down(float x, float y);

    void Move(float x, float y);

    void Up();

    void Move(touchObj *touch, float x, float y);

    void Upload();

    // 把触摸线程攒下的指针事件喂给 ImGui. 每帧在主线程、ImGui::NewFrame() 之前调用一次.
    void PumpImGui();

    // 触摸穿透 (旧版 TouchHelperA.cpp 开头留着一句 "TODO 触摸穿透", 一直没做; 这里补上).
    // 本程序独占了触摸屏 (EVIOCGRAB), 再把手指通过虚拟触摸屏原样转发给系统, 所以旧版里
    // 点菜单的同时也一定点到了菜单底下的游戏. 现在:
    //   SetUiRects    主线程每帧告诉触摸层菜单占哪些矩形 (最多 8 个)
    //   SetPassThrough(false)  手指按下时落在这些矩形里 -> 这根手指不转发 (滑出矩形也不转发, 直到抬起);
    //                          落在外面的手指照常转发, 两类手指互不影响
    //   SetPassThrough(true)   全部转发 (旧行为, 也是不调用时的默认)
    // 只监听模式 (Init 的 p_readOnly = true) 下没有转发这一环, 这两个函数不起作用.
    void SetUiRects(const UiRect *rects, int count);
    void SetPassThrough(bool on);
    bool GetPassThrough();

    void SetCallBack(const std::function<void(std::vector<Device> *)> &cb);

    My_Vector2 Touch2Screen(const My_Vector2 &coord);

    My_Vector2 GetScale();

    void setOrientation(int orientation);

    void setOtherTouch(bool p_otherTouch);
}
