// Use the project's simulation loop and board as a library, with no shell or terminal.
#include "course_loop.inc"

namespace {
using Handle = void*;
using Status = int;
using Callback = Handle (*)(Handle,Handle);
template<class F> F nodeapi(const char* name) {
    return reinterpret_cast<F>(GetProcAddress(GetModuleHandleW(nullptr),name));
}
using FnGetArgs = Status (*)(Handle,Handle,size_t*,Handle*,Handle*,void**);
using FnGetText = Status (*)(Handle,Handle,char16_t*,size_t,size_t*);
using FnInt = Status (*)(Handle,int32_t,Handle*);
using FnThrow = Status (*)(Handle,const char*,const char*);
using FnCreate = Status (*)(Handle,const char*,size_t,Callback,void*,Handle*);
Handle simulate(Handle env,Handle info) {
    auto error = nodeapi<FnThrow>("napi_throw_error");
    if (!error) return nullptr;
    try {
        auto getArgs=nodeapi<FnGetArgs>("napi_get_cb_info");
        auto getText=nodeapi<FnGetText>("napi_get_value_string_utf16");
        auto sendInt=nodeapi<FnInt>("napi_create_int32");
        size_t n=1,len=0; Handle arg=nullptr,answer=nullptr;
        if (!getArgs || !getText || !sendInt || getArgs(env,info,&n,&arg,nullptr,nullptr)
            || n!=1 || getText(env,arg,nullptr,0,&len) || !len || len>1200)
            throw std::runtime_error("Invalid MiniRV output path");
        std::u16string addr(len+1,0);
        if(getText(env,arg,addr.data(),addr.size(),&len)) throw std::runtime_error("Bad path");
        addr.resize(len);
        const auto base=std::filesystem::path(addr);
        Options opts;
        opts.image=base/"program.bin"; opts.uart_log=base/"uart.serial";
        opts.vcd=base/"uart.vcd"; opts.stats=base/"stats.json";
        opts.quiet=true; opts.max_cycles=512; opts.trace_cycles=512;
        int code=run(opts);
        if(sendInt(env,code,&answer)) throw std::runtime_error("MiniRV: result unavailable");
        return answer;
    } catch (const std::exception& e) {error(env,nullptr,e.what()); return nullptr;}
}
}
extern "C" __declspec(dllexport) Handle napi_register_module_v1(Handle env,Handle) {
    Handle fn=nullptr;auto add=nodeapi<FnCreate>("napi_create_function");
    if (!add || add(env,"simulate",8,simulate,nullptr,&fn)) return nullptr;
    return fn;
}
