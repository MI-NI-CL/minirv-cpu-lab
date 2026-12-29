#include "app.h"
#include "trace.h"
#include <nvboard.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

void nvboard_bind_all_pins(Vlabs_top*);
Vlabs_top* dut=nullptr;
std::string snapshot;
unsigned last_key=0;
static int mouse_key=0;
static bool defer_poll=false;
static unsigned key_release_ms=0;
static bool smoke=false;

static void cycle(){
    dut->clk=0; dut->eval();
    dut->clk=1; dut->eval();
    if(dut->lab==7 && (dut->ledr&0x100)) {
        last_key=dut->digits & 0xffff;
    }
}

static void select_lab(int n,bool example){
    // 示例仅设置外部引脚，LED、数码管和运算结果一律从 RTL 读取。
    if(mouse_key){kb_push_key(mouse_key,false); mouse_key=0;}
    if(key_release_ms){kb_push_key(SDL_SCANCODE_A,false); key_release_ms=0;}
    dut->lab=n;
    dut->btn=0;
    dut->sw=0;
    if(example) {
        if(n==1) dut->sw=0x392; // X3..X0=3,2,1,0，选中 X2
        if(n==2) dut->sw=14;
        if(n==3) dut->sw=0x17;
        if(n==6) dut->sw=0x181;
        if(n==7) dut->sw=3;
    }
    dut->rst=1; cycle(); cycle(); dut->rst=0; cycle();
    last_key=0;
    if(lab_window()) set_redraw();
}

static bool hit(SDL_Rect r,int x,int y){
    SDL_Point p{x,y};
    return SDL_PointInRect(&p,&r);
}

static void example_input(){
    select_lab(dut->lab,true);
    if(dut->lab==7) {
        kb_push_key(SDL_SCANCODE_A,true);
        key_release_ms=SDL_GetTicks()+1050;
    }
}

// NVBoard 的事件读取每帧进行一次。短按的按下和松开若同帧到达，
// 先让硬件采到按下沿，下帧再读松开，避免吞掉单步。
int lab_poll_event(SDL_Event *e){
    if(defer_poll) {defer_poll=false; return 0;}
    while(SDL_PollEvent(e)) {
        if(e->type==SDL_KEYDOWN || e->type==SDL_KEYUP) {
            int k=e->key.keysym.scancode;
            if(k>=SDL_SCANCODE_F1 && k<=SDL_SCANCODE_F12){
                int n=k-SDL_SCANCODE_F1+1;
                if(e->type==SDL_KEYDOWN && !e->key.repeat &&
                   std::find(std::begin(lab_ids),std::end(lab_ids),n)!=std::end(lab_ids))
                    select_lab(n,true);
                continue;
            }
            if(k<=0 || k>=256 || dut->lab!=7) continue;
        }
        if(e->type==SDL_MOUSEBUTTONUP) {
            if(mouse_key){kb_push_key(mouse_key,false); mouse_key=0;}
            dut->btn=0; // 拖到按钮外松手也能正确释放
            continue;
        }
        if(e->type==SDL_MOUSEBUTTONDOWN) {
            int x=e->button.x, y=e->button.y;
            if(x>=640) {
                for(int i=0;i<5;i++) if(hit(tab_at(i),x,y)) select_lab(lab_ids[i],true);
                if(hit(example_btn,x,y)) example_input();
                if(hit(reset_btn,x,y)) select_lab(dut->lab,false);
                if(dut->lab==7 && (mouse_key=key_at(x,y))!=0) kb_push_key(mouse_key,true);
                continue;
            }
            defer_poll=true;
        }
        if(e->type==SDL_WINDOWEVENT && e->window.event==SDL_WINDOWEVENT_FOCUS_LOST) {
            dut->btn=0;
            if(mouse_key){kb_push_key(mouse_key,false);mouse_key=0;}
        }
        return 1;
    }
    return 0;
}

static bool batch(){
    if(key_release_ms && SDL_TICKS_PASSED(SDL_GetTicks(),key_release_ms)){
        kb_push_key(SDL_SCANCODE_A,false);
        key_release_ms=0;
    }
    for(int i=0;i<1024;i++) {
        if(!nvboard_update())return false;
        cycle();
    }
    SDL_Delay(1);
    return true;
}

static void pump(int ms=95){
    auto begin=SDL_GetTicks();
    do { if(!batch()) throw std::runtime_error("Board closed early"); }
    while(SDL_GetTicks()-begin<unsigned(ms));
}
static void mouse(int x,int y,bool down) {
    SDL_Event e{};
    e.type=down?SDL_MOUSEBUTTONDOWN:SDL_MOUSEBUTTONUP;
    e.button.button=SDL_BUTTON_LEFT;
    e.button.state=down?SDL_PRESSED:SDL_RELEASED;
    e.button.windowID=SDL_GetWindowID(lab_window());
    SDL_RenderLogicalToWindow(lab_renderer(),float(x),float(y),&e.button.x,&e.button.y);
    if(SDL_PushEvent(&e)!=1) throw std::runtime_error(SDL_GetError());
}
static void click(int x,int y){ mouse(x,y,true); mouse(x,y,false); pump(); }
static void key(int sc,bool down){
    SDL_Event e{};
    e.type=down?SDL_KEYDOWN:SDL_KEYUP;
    e.key.windowID=SDL_GetWindowID(lab_window());
    e.key.keysym.scancode=SDL_Scancode(sc);
    e.key.state=down?SDL_PRESSED:SDL_RELEASED;
    if(SDL_PushEvent(&e)!=1)throw std::runtime_error(SDL_GetError());
    pump();
}
static void expect(bool ok,const char* what){
    if(!ok) {
        std::fprintf(stderr,"FAIL %s lab=%d sw=%04x btn=%x led=%04x digits=%08x visible=%02x\n",
                     what,dut->lab,dut->sw,dut->btn,dut->ledr,dut->digits,dut->visible);
        throw std::runtime_error(what);
    }
    std::cout<<"[PASS] "<<what<<std::endl;
}
static void shot(const std::string& file){
    snapshot=file+".png"; set_redraw(); pump();
    expect(snapshot.empty(),"NVBoard frame captured");
}
static void board_test(const std::string& dir){
    // 注入板卡自己的 SDL 事件队列，不移动系统指针，不向其他窗口发送按键。
    pump(150);
    expect(dut->lab==1 && dut->ledr==2,"01 initial mux");
    click(520,420);
    expect(dut->sw==0x393 && dut->ledr==3,"01 physical switch SW0 selects X3");
    shot(dir+"/lab01");
    click(825,48);
    expect(dut->lab==2 && dut->ledr==0x813 && dut->seg0==0x0d,"02 highest priority and seven-segment 3");
    shot(dir+"/lab02");
    key(SDL_SCANCODE_F3,true); key(SDL_SCANCODE_F3,false);
    expect(dut->lab==3 && dut->ledr==0x28,"03 signed overflow 7+1");
    shot(dir+"/lab03");
    click(1060,48); click(535,265);
    expect(dut->lab==6 && dut->ledr==0x8180,"06 C loads 81 and advances LFSR");
    click(535,265); expect(dut->ledr==0x8140,"06 short click advances once");
    click(280,420); click(220,420); click(130,420);
    expect(dut->sw==0x2481 && dut->digits==0x81f88140u,"06 independent arithmetic barrel");
    shot(dir+"/lab06");
    click(1170,48);
    for(int i=0;i<5;i++)click(535,265);
    expect(dut->lab==7 && dut->ledr==0x81,"07 overlapping five ones");
    key(SDL_SCANCODE_A,true); key(SDL_SCANCODE_A,true);
    expect(dut->digits==0x01611c && dut->visible==0x3f,"07 NVBoard make + repeat via PS/2");
    shot(dir+"/lab07");
    key(SDL_SCANCODE_A,false);
    expect(dut->digits==0x010000 && dut->visible==0x30,"07 F0 break blanks four digits");
    key(SDL_SCANCODE_LSHIFT,true); mouse(730,743,true); pump();
    expect(dut->digits==0x02411c && (dut->ledr&0x300)==0x300,"07 Shift and mouse keycap");
    mouse(730,743,false); key(SDL_SCANCODE_LSHIFT,false);
    expect(dut->ledr==0x81 && dut->visible==0x30,"07 modifier released");
    click(1050,417);
    expect(!dut->digits && !dut->ledr && !dut->sw,"board reset");
    click(770,417);
    expect(dut->digits==0x01611c,"keyboard example sends real PS/2 make");
    pump(1150);
    expect(dut->visible==0x30 && dut->digits==0x010000,"keyboard example auto release");
}

int main(int argc,char** argv){
    try {
        VerilatedContext ctx;
        ctx.threads(1);
        std::string arg=argc>1?argv[1]:"1";
        if(arg=="--trace")ctx.traceEverOn(true);
        Vlabs_top model{&ctx};
        dut=&model;
        if(arg=="--test")return run_checks(model);
        if(arg=="--trace"){
            record_trace(model,ctx,argc>2?argv[2]:"labs.vcd");
            std::cout<<"[PASS] VCD recorded\n";
            return 0;
        }
        smoke=arg=="--smoke";
        int n=smoke?1:std::stoi(arg);
        if(std::find(std::begin(lab_ids),std::end(lab_ids),n)==std::end(lab_ids))return 2;
        SDL_SetMainReady();
        SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");
        if(smoke && !std::getenv("NVLAB_NATIVE_CHECK")) {
            SDL_setenv("SDL_VIDEODRIVER","dummy",1);
            SDL_setenv("SDL_RENDER_DRIVER","software",1);
        }
        char* base=SDL_GetBasePath();
        if(!base)throw std::runtime_error(SDL_GetError());
        auto root=std::filesystem::u8path(base).parent_path().parent_path();
        SDL_free(base);
        auto nv=(root/"vendor/nvboard").u8string();
        if(!std::filesystem::exists(root/"vendor/nvboard/resources"))
            throw std::runtime_error("Keep bin/ next to vendor/nvboard/resources");
        #ifdef _WIN32
        _putenv_s("NVBOARD_HOME",nv.c_str()); // SDL DLL 与 MSYS2 UCRT 有独立的环境变量表
#else
        setenv("NVBOARD_HOME",nv.c_str(),1);
#endif
        dut->ps2_clk=0; dut->ps2_data=1;
        select_lab(n,true);
        nvboard_bind_all_pins(dut);
        nvboard_init();
        if(smoke && std::getenv("NVLAB_NATIVE_CHECK"))std::cout<<"SDL video: "<<SDL_GetCurrentVideoDriver()<<std::endl;
        SDL_SetWindowTitle(lab_window(),"NVBoard   |   数字逻辑实验    ·    F1   F2   F3   F6   F7");
        if(smoke){
            std::string dir=argc>2?argv[2]:"evidence";
            std::filesystem::create_directories(dir);
            board_test(dir);
        }else while(batch()){}
        dut->final();
        panel_close(); close_font();
        nvboard_quit();
        return 0;
    }catch(const std::exception& e){
        std::cerr<<"ERROR: "<<e.what()<<std::endl;
        return 1;
    }
}
