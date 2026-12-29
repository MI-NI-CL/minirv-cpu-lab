#pragma once
#include "Vlabs_top.h"
#include <verilated_vcd_c.h>
#include <stdexcept>

// 短波形与穷举测试分开，打开波形就能看到关键的边界情况。
inline void record_trace(Vlabs_top& d, VerilatedContext& ctx, const char* path) {
    VerilatedVcdC v;
    d.trace(&v, 12);
    v.open(path);
    if(!v.isOpen()) throw std::runtime_error("Could not open VCD");
    auto tick = [&](){
        for (int i=0;i<2;++i) {
            d.clk=i; d.eval(); v.dump(ctx.time()); ctx.timeInc(10);
        }
    };
    auto press = [&](int b){ d.btn=b; tick(); tick(); d.btn=0; tick(); };
    auto frame = [&](int key){
        int parity=1;
        for(int i=0;i<8;i++) parity^=(key>>i)&1;
        unsigned bits=(1<<10)|(parity<<9)|(key<<1);
        for(int i=0;i<11;++i) {
            d.ps2_data=(bits>>i)&1;
            d.ps2_clk=1; for(int j=0;j<6;++j) tick();
            d.ps2_clk=0; for(int j=0;j<6;++j) tick();
        }
        tick(); tick();
    };
    d.btn=0; d.ps2_clk=0; d.ps2_data=1; d.lab=1; d.sw=0; d.rst=1; tick(); d.rst=0;
    for(int i=0;i<4;i++){d.sw=0x390+i;tick();}
    d.lab=2;
    for(auto x:{0,1,14,142,398}) {d.sw=x;tick();}
    d.lab=3;
    for(auto x:{0x017,0x10f,0x110,0x118,0x618,0x711}) {d.sw=x;tick();}
    d.lab=6;d.sw=0x181;press(4);d.sw=0x2481;
    for(int i=0;i<6;i++) press(4);
    d.lab=7;d.sw=0;press(4);d.sw=3;
    for(int i=0;i<5;i++)press(4);
    d.sw=1;press(4); frame(0x1c);frame(0x1c);frame(0xf0);frame(0x1c);
    v.close();
}
