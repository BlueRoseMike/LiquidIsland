#include "draw.h"             // 绘制套
#include "AndroidImgui.h"     // 创建绘制套
#include "GraphicsManager.h"  // 获取 当前渲染模式
#include "LiquidIsland/liquid_island.h"

int main(int argc, char *argv[]) {
    ::parse_launch_args(argc, argv);   // --open --preset clear --accent 8AC8FF --quality 0 --tab 0

    // 液态玻璃需要 glCopyTexSubImage2D 捕获帧缓冲, 必须走 OpenGL ES 3.
    // (Vulkan 也能跑, 但套件会自动退化成平面绘制, 没有玻璃效果)
    ::graphics = GraphicsManager::getGraphicsInterface(GraphicsManager::OPENGL);

    // 获取屏幕信息
    ::screen_config();

    ::native_window_screen_x = (::displayInfo.height > ::displayInfo.width ? ::displayInfo.height : ::displayInfo.width);
    ::native_window_screen_y = (::displayInfo.height > ::displayInfo.width ? ::displayInfo.height : ::displayInfo.width);
    ::abs_ScreenX = (::displayInfo.height > ::displayInfo.width ? ::displayInfo.height : ::displayInfo.width);
    ::abs_ScreenY = (::displayInfo.height < ::displayInfo.width ? ::displayInfo.height : ::displayInfo.width);

    ::window = android::ANativeWindowCreator::Create("AImGui", native_window_screen_x, native_window_screen_y, permeate_record);
    graphics->Init_Render(::window, native_window_screen_x, native_window_screen_y);

    Touch::Init({(float)::abs_ScreenX, (float)::abs_ScreenY}, false); // 最后一个参数改成 true 只监听
    Touch::setOrientation(displayInfo.orientation);

    ::init_My_drawdata(); // 初始化绘制数据 (字体 + 液态灵动岛)

    static bool flag = true;
    while (flag) {
        drawBegin();
        if (permeate_record == false) {
            android::ANativeWindowCreator::ProcessMirrorDisplay();
        }
        li::NewFrame();           // 清空上一帧玻璃任务 (必须在 ImGui::NewFrame 之前)
        Touch::PumpImGui();       // 触摸 -> ImGui 指针事件 (必须在 ImGui::NewFrame 之前)
        graphics->NewFrame();

        Layout_tick_UI(&flag);

        graphics->EndFrame();
        frame_pace();             // 帧率上限 (设置页可调; 默认跟随屏幕, 不等待)
    }

    li::Shutdown();               // GL 上下文销毁前释放玻璃资源
    graphics->Shutdown();
    android::ANativeWindowCreator::Destroy(::window);
    return 0;
}
