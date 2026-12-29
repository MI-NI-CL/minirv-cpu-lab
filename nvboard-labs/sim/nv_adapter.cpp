// 直接编译南大 NVBoard 的键盘、输入分发和板卡循环。在两个闲置区域绘制实验读数，
// 并使鼠标可按图中的键帽。键码和 PS/2 位时序始终由 NVBoard 产生。
#include <SDL.h>
#include <chrono>
#include <nvboard.h>
#include <keyboard.h>
#ifdef _SPACE
#undef _SPACE  // MinGW ctype.h 与 NVBoard 的空格键宏冲突
#endif
#include "keyboard.cpp"

int key_at(int x, int y) {
    SDL_Point pt{x,y};
    for(int i=1; i<256; ++i)
        if(keys[i].map0 && SDL_PointInRect(&pt, &keys[i].rect)) return i;
    return 0;
}

int lab_poll_event(SDL_Event *ev);
#define SDL_PollEvent lab_poll_event
#include "event.cpp"
#undef SDL_PollEvent

void lab_present(SDL_Renderer *renderer);
#define SDL_RenderPresent lab_present
#include "nvboard.cpp"
#undef SDL_RenderPresent

// Windows 下使用单调的 64 位微秒计时，避免 long 类型只有 32 位。
using Clock = std::chrono::steady_clock;
static Clock::time_point boot;
void init_nvboard_timer() { boot = Clock::now(); }
uint64_t nvboard_get_time() {
    return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-boot).count();
}
SDL_Window* lab_window() { return main_window; }
SDL_Renderer* lab_renderer() { return main_renderer; }
