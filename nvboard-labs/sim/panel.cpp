// 操作卡和读数占用本组实验闲置的 UART、VGA 区域，不向 RTL 注入答案。
#include "app.h"
#include <SDL_ttf.h>
#include <SDL_image.h>
#include <algorithm>
#include <bitset>
#include <cstdio>
#include <map>
#include <stdexcept>

namespace {
using std::string;
constexpr unsigned ink=0x153341, muted=0x446071, teal=0x006c60, mint=0x66e3be,
                   dark=0x102933, paper=0xf3f8f6, light=0xf5fcfa, dim=0xacc9cc;
std::map<int,TTF_Font*> fonts;
SDL_Renderer* r=nullptr;

TTF_Font* font(int size) {
    if(fonts.count(size))return fonts.at(size);
#ifdef _WIN32
    const char* paths[]={"C:/Windows/Fonts/msyh.ttc","C:/Windows/Fonts/simhei.ttf"};
#else
    const char* paths[]={"/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc","/System/Library/Fonts/PingFang.ttc"};
#endif
    for(auto p:paths)if(auto f=TTF_OpenFont(p,size))return fonts[size]=f;
    throw std::runtime_error("Missing CJK font (Microsoft YaHei / Noto Sans CJK)");
}
SDL_Color rgb(unsigned c){return {(Uint8)(c>>16),(Uint8)(c>>8),(Uint8)c,255};}
void box(SDL_Rect area,unsigned c) {
    auto color=rgb(c);
    SDL_SetRenderDrawColor(r,color.r,color.g,color.b,255);
    SDL_RenderFillRect(r,&area);
}
void text(int x,int y,int size,unsigned c,const string& s,int width=580,int center_h=0){
    if(s.empty())return;
    auto surface=TTF_RenderUTF8_Blended(font(size),s.c_str(),rgb(c));
    if(!surface)throw std::runtime_error(TTF_GetError());
    auto t=SDL_CreateTextureFromSurface(r,surface);
    int w=std::min(width,surface->w),h=surface->h*w/surface->w;
    SDL_Rect dest{x,y,w,h};
    if(center_h){ dest.x+=(width-w)/2;dest.y+=(center_h-h)/2; }
    SDL_RenderCopy(r,t,nullptr,&dest);
    SDL_DestroyTexture(t);
    SDL_FreeSurface(surface);
}
void button(SDL_Rect area,unsigned bg,unsigned fg,const string& s){
    box(area,bg); text(area.x,area.y,21,fg,s,area.w,area.h);
}
template<typename... A> string fmt(const char* f,A... a){
    char buf[256]; std::snprintf(buf,sizeof(buf),f,a...); return buf;
}
string bits(int n,int count){return std::bitset<16>(n).to_string().substr(16-count);}
int signed4(int n){return (n&7)-(n&8);}
struct Info{const char *title,*first,*second,*third,*hint;};
Info info(int n){
    switch(n){
        case 1:return {"两位四选一选择器","拨动 SW1、SW0 选择一路输入，右侧是低位。","X0 到 X3 依次接 SW3–2、5–4、7–6、9–8。","看 LD1–0 和最右侧数码管，核对选中的两位数据。","依次拨出 00、01、10、11，观察 F 的变化。"};
        case 2:return {"译码器与优先编码器","拨动 SW7–0，可同时打开多位。SW8 上拨时禁用。","LD4 是有效位，LD2–0 与最右一位数码管显示编号。","LD15–8 是译码后的独热位。全零时最右一位熄灭。","输入 00001110，再拨起 SW7，看编号从 3 变为 7。"};
        case 3:return {"四位补码加法器与 ALU","SW3–0 是 A，SW7–4 是 B，SW10–8 选择运算。","000 加   001 减   010 取反 A   011 与   100 或","101 异或   110 有符号小于   111 相等。结果在 LD3–0。","用 7 + 1 观察溢出，再用 −1 + 1 观察进位和零。"};
        case 6:return {"移位寄存器与桶形移位器","SW7–0 输入数据，SW10–8 同时指定模式和移位量。","L 单步寄存器，R 单步伪随机，C 同时走，U 装种，D 复位。","SW11 串入位，SW12 置 1 左移，SW13 置 1 算术移位。","先用 001 按 L 装数，再改 100 按 L 做算术右移。"};
        default:return {"状态机与 PS/2 键盘","按实体键盘或点击下方键帽。按住只计一次，松开灭四位。","数码管从左到右显示次数、ASCII、扫描码，各两位十六进制。","SW0 置 1，SW1 输入一位，点 C 采样，连续四位相同亮 LD0。","试按 A、Shift + A，再连点五次 C 检查重叠检测。"};
    }
}
void row(int i,const char* name,const string& value,bool accent=false){
    int y=568+i*61;
    box({30,y-9,577,1},0x31505a);
    text(32,y,21,dim,name,145);
    text(193,y-2,24,accent?mint:light,value,415);
}
void readouts(){
    unsigned n=dut->lab,s=dut->sw,l=dut->ledr,t=dut->digits;
    unsigned op=(s>>8)&7;
    text(32,506,25,light,"实时信号");
    text(414,510,19,mint,fmt("SW     %04X     HEX",s),192);
    switch(n) {
    case 1:
        row(0,"输入 X3 – X0",bits(s>>8,2)+"     "+bits(s>>6,2)+"     "+bits(s>>4,2)+"     "+bits(s>>2,2));
        row(1,"选择端 Y",bits(s,2)+"      选中 X"+std::to_string(s&3));
        row(2,"输出 F",bits(l,2)+fmt("      十进制 %u",l&3),true);
        row(3,"数码管顺序","X3  X2  X1  X0      Y      F");
        row(4,"CPU 中的用法","从多个来源选择写回寄存器的数据");
        break;
    case 2:
        row(0,"输入",bits(s,8)+(s&256?"     禁用":"     使能"));
        row(1,"有效与编号",l&16?"有效     "+bits(l,3)+fmt("     第 %u 位",l&7):"无效     000",true);
        row(2,"3-8 译码",bits(l>>8,8));
        row(3,"格雷码",bits(t>>16,8));
        row(4,"逆转换",bits(t>>24,8));
        break;
    case 3:{
        const char* ops[]={"A + B","A − B","~A","A & B","A | B","A ^ B","A < B","A == B"};
        row(0,"运算",bits(op,3)+"      "+ops[op]);
        row(1,"操作数",fmt("A = %d      B = %d",signed4(s),signed4(s>>4)));
        row(2,"四位结果",bits(l,4)+fmt("      补码值 %d",signed4(l)),true);
        row(3,"LD4 / LD5",fmt("进位 C = %d       溢出 V = %d",l>>4&1,l>>5&1));
        row(4,"LD6 / LD7",fmt("零 Z = %d          借位 B = %d",l>>6&1,l>>7&1));
        break;}
    case 6:{
        const char* modes[]={"清零","并行装入","逻辑右移","逻辑左移","算术右移","串行移入","循环右移","循环左移"};
        row(0,"寄存器模式",bits(op,3)+"      "+modes[op]);
        row(1,"寄存器 Q",bits(t>>8,8)+fmt("      %02X",t>>8&255));
        row(2,"桶形移位",fmt("%s %u 位      %02X",s&4096?"左移":s&8192?"算术右移":"逻辑右移",op,t>>16&255));
        row(3,"LFSR",bits(t,8)+fmt("      %02X",t&255),true);
        row(4,"数码管顺序","输入     桶形     寄存器     LFSR");
        break;}
    case 7:{
        row(0,"当前按键",l&256?fmt("按下    ASCII %02X    扫描码 %02X",t>>8&255,t&255):"已松开",true);
        row(1,"最近一次",last_key?fmt("ASCII %02X      扫描码 %02X",last_key>>8,last_key&255):"等待输入");
        row(2,"按键次数",fmt("%u      Shift %d      Ctrl %d",t>>16,l>>9&1,l>>10&1));
        row(3,"状态机",fmt("w = %d     状态 %u     z = %d",s>>1&1,l>>4&15,l&1));
        row(4,"指示灯",l&2048?"帧错误，按 D 复位":s&1?"LD7–4 状态      LD0 检测结果":"SW0 低，点 C 同步复位状态机");
        break;}
    }
    text(32,887,20,dim,"LD15 – 0",140);
    string out=bits(l,16);
    for(int i=0;i<4;i++)text(194+i*102,885,23,mint,out.substr(i*4,4));
}
}

void panel_close(){for(auto f:fonts)TTF_CloseFont(f.second);fonts.clear();}
void lab_present(SDL_Renderer* renderer){
    r=renderer;
    box({640,0,640,480},paper); box({0,480,640,480},dark);
    for(int i=0;i<5;i++){
        bool active=lab_ids[i]==dut->lab;
        button(tab_at(i),active?teal:0xDFEBE7,active?light:ink,fmt("实验 %d",lab_ids[i]));
    }
    Info p=info(dut->lab);
    text(670,98,32,ink,p.title);
    text(670,166,21,ink,p.first);
    text(670,209,21,ink,p.second);
    text(670,252,21,ink,p.third);
    box({670,316,5,34},teal);
    text(688,317,20,teal,p.hint,552);
    button(example_btn,teal,light,dut->lab==7?"示例   按下 A 一秒":"载入示例");
    button(reset_btn,0xdbe9e5,ink,"清空开关并复位");
    readouts();
    if(!snapshot.empty()){
        int w,h; SDL_GetRendererOutputSize(r,&w,&h);
        SDL_Surface* s=SDL_CreateRGBSurfaceWithFormat(0,w,h,32,SDL_PIXELFORMAT_ARGB8888);
        if(!s || SDL_RenderReadPixels(r,nullptr,s->format->format,s->pixels,s->pitch) || IMG_SavePNG(s,snapshot.c_str()))
            throw std::runtime_error(SDL_GetError());
        SDL_FreeSurface(s);snapshot.clear();
    }
    SDL_RenderPresent(r);
}
