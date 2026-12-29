#pragma once
#include "Vlabs_top.h"
#include <SDL.h>
#include <string>

inline constexpr int lab_ids[] = {1,2,3,6,7};
inline constexpr SDL_Rect example_btn{670,388,265,63}, reset_btn{953,388,291,63};
inline SDL_Rect tab_at(int i) { return {670 + 117*i, 25, 106, 52}; }
extern Vlabs_top* dut;
extern std::string snapshot;
extern unsigned last_key;
void set_redraw();
SDL_Window* lab_window();
SDL_Renderer* lab_renderer();
void panel_close();
void close_font();
int key_at(int x,int y);
void kb_push_key(uint8_t scancode, bool down);
int run_checks(Vlabs_top&);
