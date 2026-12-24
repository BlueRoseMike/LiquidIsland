/**
 * 多指触摸 -> ImGui 单指针 的换算 (不依赖平台, 方便单独测试)
 * 2026/12/23
 *
 * ImGui 只有一个 "鼠标". 旧版把 "本包最后一个 slot 的状态" 直接写进 io.MousePos / io.MouseDown:
 * 只要屏幕上还按着别的手指 (比如左手在摇杆上), MouseDown 就一直是 true, 第二根手指落下时
 * ImGui 看不到新的按下沿, 菜单整个没反应; 而且指针位置会在两根手指之间来回跳.
 *
 * 这里的规则: 最后按下的那根手指充当指针.
 *   - 新手指按下: 如果已有指针手指, 先发它的 "抬起", 再发新位置 + "按下"
 *   - 指针手指移动: 发位置 (并重申按下)
 *   - 指针手指抬起: 发 "抬起"; 其余还按着的手指不会自动变成指针
 *   - 非指针手指的移动 / 抬起: 不管
 * 产生的事件由调用方排队, 主线程在 ImGui::NewFrame() 前喂给 io.AddMouse*Event
 * (ImGui 的事件队列会把同一帧里的 抬起 / 按下 拆到不同帧, 所以接管时点击不会丢).
 */
#pragma once

namespace Touch {

struct PointerEvent {
    enum Kind { Pos, Button } kind;
    float x, y;     // Pos 用 (屏幕像素)
    bool  down;     // Button 用
};

class PointerTracker {
public:
    // 一个触摸包 (到 SYN_REPORT 为止) 处理完后调用一次.
    //   dev         设备下标
    //   newDownSlot 本包里新按下的 slot, 没有传 -1
    //   get(slot, x, y) -> bool   返回该设备这个 slot 现在是否按着, 并给出屏幕坐标
    //   emit(PointerEvent)        输出事件
    template <class Get, class Emit>
    void Report(int dev, int newDownSlot, Get&& get, Emit&& emit) {
        float x = 0.0f, y = 0.0f;
        if (newDownSlot >= 0 && get(newDownSlot, x, y)) {
            if (slot_ >= 0) emit(PointerEvent{PointerEvent::Button, 0.0f, 0.0f, false});
            dev_ = dev;
            slot_ = newDownSlot;
            emit(PointerEvent{PointerEvent::Pos, x, y, false});
            emit(PointerEvent{PointerEvent::Button, 0.0f, 0.0f, true});
            return;
        }
        if (dev_ != dev || slot_ < 0) return;   // 这个设备上没有指针手指
        if (get(slot_, x, y)) {
            emit(PointerEvent{PointerEvent::Pos, x, y, false});
            emit(PointerEvent{PointerEvent::Button, 0.0f, 0.0f, true});   // 重申按下 (已经按着时 ImGui 会去重)
        } else {
            emit(PointerEvent{PointerEvent::Button, 0.0f, 0.0f, false});
            dev_ = slot_ = -1;
        }
    }

    void Reset() { dev_ = slot_ = -1; }
    bool HasPointer() const { return slot_ >= 0; }

private:
    int dev_ = -1, slot_ = -1;   // 当前充当指针的手指
};

}
