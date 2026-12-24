#include "draw.h"             // 绘制套
#include "AndroidImgui.h"     // 创建绘制套
#include "GraphicsManager.h"  // 获取 当前渲染模式
#include "LiquidIsland/liquid_island.h"

#include <atomic>
#include <mutex>
#include <thread>
#include <unistd.h>

// 镜像轮询: 让录屏 / 投屏出去的画面里也有悬浮窗 (框架原有功能, 只在没开 "防止录屏" 时做).
// 库里的 ProcessMirrorDisplay() 每秒要起一个 `dumpsys display` 子进程并等它跑完. 旧版在渲染循环里直接调,
// 等于每秒把渲染线程卡住一下 (几十毫秒; 开合动画或拖滑块正好撞上就是一次掉帧). 这里挪到单独的线程.
// 它要读写 Surface 的缓存表, 所以和 Surface 的销毁 / 重建用 g_surface_mutex 互斥 (见 drawBegin).
static std::atomic<bool> g_mirror_on{false};
static void mirror_thread_main() {
    for (;;) {
        if (g_mirror_on.load()) {
            std::lock_guard<std::mutex> lk(g_surface_mutex);
            if (g_mirror_on.load()) android::ANativeWindowCreator::ProcessMirrorDisplay();   // 自带节流: 每秒最多真跑一次
        }
        usleep(250 * 1000);
    }
}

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

    if (!Touch::Init({(float)::abs_ScreenX, (float)::abs_ScreenY}, false)) { // 最后一个参数改成 true 只监听
        // 没找到触摸屏, 或建不了虚拟触摸屏 (一般是没用 root 运行). 悬浮窗照常显示, 但菜单点不了
        puts("[!] 触摸初始化失败: 菜单将无法操作 (需要 root 权限运行)");
    }
    Touch::setOrientation(displayInfo.orientation);

    ::init_My_drawdata(); // 初始化绘制数据 (字体 + 液态灵动岛)

    std::thread(mirror_thread_main).detach();

    static bool flag = true;
    while (flag) {
        drawBegin();
        g_mirror_on.store(!permeate_record);   // 开了 "防止录屏" 就不往录屏里镜像
        li::NewFrame();           // 清空上一帧玻璃任务 (必须在 ImGui::NewFrame 之前)
        Touch::PumpImGui();       // 触摸 -> ImGui 指针事件 (必须在 ImGui::NewFrame 之前)
        graphics->NewFrame();

        Layout_tick_UI(&flag);

        graphics->EndFrame();
        frame_pace();             // 帧率上限 (设置页可调; 默认跟随屏幕, 不等待)
    }

    g_mirror_on.store(false);
    li::Shutdown();               // GL 上下文销毁前释放玻璃资源
    graphics->Shutdown();
    {
        std::lock_guard<std::mutex> lk(g_surface_mutex);
        android::ANativeWindowCreator::Destroy(::window);
    }
    // 读触摸的线程和镜像线程还在跑 (阻塞在 read / sleep 里, 没法干净地叫停). 从 main 正常返回会去析构
    // 它们正在用的全局对象, 退出时偶尔会崩. 直接结束进程: 独占的触摸屏和虚拟触摸屏由内核随进程一起收回
    fflush(nullptr);
    _exit(0);
}
