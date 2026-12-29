// 自检仅驱动板级输入，不读取 Verilator 的内部状态。
// 一组向量 = 一次 LED、调试读数、可见位与八个数码管段码的联合检查。
#include "Vlabs_top.h"
#include <algorithm>
#include <bitset>
#include <cstdint>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {
enum Button { R = 1, D = 2, C = 4, U = 8, L = 16 };

struct Bench {
    Vlabs_top& d;
    const char* group = "";
    unsigned n = 0, total = 0, pulses = 0, last_scan = 0;

    void expect(const char* signal, unsigned got, unsigned want) const {
        if (got == want) return;
        std::ostringstream msg;
        msg << group << " vector " << n + 1 << " sw=0x" << std::hex << d.sw
            << " last_PS2=0x" << last_scan << " " << signal
            << " expected=0x" << want << " got=0x" << got;
        throw std::runtime_error(msg.str());
    }

    void tick(int cycles = 1) {
        while (cycles-- > 0) {
            d.clk = 0; d.eval();
            d.clk = 1; d.eval();
            pulses += d.frame_error;
        }
    }

    void begin(unsigned lab, const char* title) {
        group = title;
        n = pulses = last_scan = 0;
        d.lab = lab; d.sw = 0; d.btn = 0;
        d.ps2_clk = 1; d.ps2_data = 1;
        d.rst = 1; tick();
        d.rst = 0; tick(4);
    }
    void pass() {
        std::cout << "[PASS] " << group << " (" << n << " vectors)\n";
        total += n;
    }
    void tap(Button b) {
        d.btn = b; tick(4); // 长按跨过多个上升沿，应该只执行一次。
        d.btn = 0; tick(2);
    }

    void board(unsigned led, uint32_t digits, unsigned visible) {
        // 从 0 到 F 的 NVBoard 低有效段码，bit0 是熄灭的小数点。
        static constexpr unsigned hex[] = {
             0x03,0x9f,0x25,0x0d,0x99,0x49,0x41,0x1f,
             0x01,0x09,0x11,0xc1,0x63,0x85,0x61,0x71
        };
        d.eval();
        expect("ledr", d.ledr, led);
        expect("digits", d.digits, digits);
        expect("visible", d.visible, visible);
        expect("frame_error at rest", d.frame_error, 0);
        const unsigned seg[] = {d.seg0,d.seg1,d.seg2,d.seg3,d.seg4,d.seg5,d.seg6,d.seg7};
        for (int i = 0; i < 8; ++i) {
            unsigned want = (visible >> i) & 1 ? hex[(digits >> (4*i)) & 15] : 0xff;
            if (seg[i] != want) expect(("seg" + std::to_string(i)).c_str(), seg[i], want);
        }
        ++n;
    }

    void combinational() {
        begin(1, "lab01 mux");
        for (unsigned sw = 0; sw < 1024; ++sw) {
            d.sw = sw;
            unsigned sel = sw & 3, f = sw >> (2 + 2*sel) & 3;
            uint32_t digits = (sel << 8) | f;
            for (int i = 0; i < 4; ++i)
                digits |= ((sw >> (2 + 2*i)) & 3) << (16 + 4*i);
            board(f, digits, 0xf5);
        }
        pass();

        begin(2, "lab02 encoder / decoder / Gray");
        for (unsigned sw = 0; sw < 512; ++sw) {
            d.sw = sw;
            unsigned x = sw & 255, valid = x && sw < 256, code = 0;
            if (valid) for (unsigned bits = x; bits > 1; bits >>= 1) ++code;
            unsigned one_hot = valid << code;
            unsigned gray = (x / 2) ^ x;
            board((one_hot << 8) | (valid << 4) | code,
                  (x << 24) | (gray << 16) | (x << 8) | code, 0xfc | valid);
        }
        pass();

        begin(3, "lab03 signed ALU / flags");
        for (unsigned sw = 0; sw < 2048; ++sw) {
            d.sw = sw;
            unsigned a = sw & 15, b = (sw >> 4) & 15, op = sw >> 8;
            int sa = int(a ^ 8) - 8, sb = int(b ^ 8) - 8; // 先还原到数学整数
            int exact = (op == 0) ? sa + sb : sa - sb;
            unsigned values[] = {a+b, a-b, ~a, a&b, a|b, a^b, sa<sb, a==b};
            unsigned y = values[op] & 15;
            unsigned c = op == 0 ? (a+b >= 16) : (op == 1 && a >= b);
            unsigned v = op <= 1 && (exact < -8 || exact > 7);
            unsigned borrow = op == 1 && a < b;
            board((borrow << 7) | ((y == 0) << 6) | (v << 5) | (c << 4) | y,
                  (op << 24) | (a << 16) | (b << 8) | y, 0x55);
        }
        pass();
    }

    void show6(unsigned q, unsigned random) {
        unsigned x = d.sw & 255, amount = (d.sw >> 8) & 7;
        // 用逐位移动模拟组合桶形移位器，独立于硬件的 1、2、4 级结构。
        unsigned barrel = x;
        for (unsigned i = 0; i < amount; ++i) {
            if (d.sw & 0x1000) barrel = (barrel * 2) & 255;
            else barrel = barrel / 2 + ((d.sw & 0x2000) ? (x & 128) : 0);
        }
        unsigned hi = (d.sw & 0x8000) ? x : q, lo = (d.sw & 0x4000) ? barrel : random;
        board((hi << 8) | lo, (x << 24) | (barrel << 16) | (q << 8) | random, 0xff);
    }
    void shifts() {
        begin(6, "lab06 barrel");
        for (unsigned k = 0; k < 8192; ++k) {
            d.sw = 0xc000 | (k & 0x7ff) | ((k >> 11) << 12);
            show6(0, 1);
        }
        pass();

        begin(6, "lab06 shift / serial / hold");
        for (unsigned x = 0; x < 256; ++x) {
            for (unsigned ctrl = 0; ctrl < 16; ++ctrl) {
                d.sw = 0x100 | x; tap(L);
                unsigned data = 255 - x, serial = ctrl >> 3;
                d.sw = (ctrl << 8) | data;
                unsigned next[] = {0, data, x/2, x*2, x/2 + (x&128),
                                   x/2 + serial*128, x/2 + (x%2)*128, x*2 + x/128};
                tap(L);
                show6(next[ctrl & 7] & 255, 1);
            }
        }
        pass();

        begin(6, "lab06 LFSR period / seed / step / reset");
        d.sw = 0x1a5; tap(U); show6(0, 0xa5);
        d.sw = 0; tap(U); show6(0, 1);
        std::bitset<256> seen;
        unsigned r = 1;
        for (int i = 0; i < 255; ++i) {
            expect("LFSR repeated or zero", seen[r] || r == 0, false);
            seen.set(r);
            unsigned parity = std::bitset<8>(r & 0x1d).count() % 2;
            r = (r >> 1) | (parity << 7);
            tap(R); show6(0, r);
        }
        expect("period end", r, 1);
        d.sw = 0x181; tap(C); show6(0x81, 0x80);
        d.sw = 0x4281; tick(8); show6(0x81, 0x80);
        tap(C); show6(0x40, 0x40);
        tap(D); show6(0, 1);
        pass();
    }

    void fsm() {
        begin(7, "lab07 Moore FSM / overlapping runs / synchronous reset");
        for (unsigned word = 0; word < 256; ++word) {
            d.sw = 0; tap(C); board(0, 0, 0x30);
            unsigned last = 2, run = 0, led = 0;
            for (int i = 7; i >= 0; --i) {
                unsigned bit = (word >> i) & 1;
                d.sw = 1 | (bit << 1); tap(C);
                run = (bit == last) ? run + 1 : 1;
                last = bit;
                unsigned state = bit * 4 + std::min(4u, run);
                led = (state << 4) | (run >= 4);
                board(led, 0, 0x30);
            }
            d.sw = 0; tick(3); board(led, 0, 0x30); // 没有单步脉冲时保留原状态
        }
        tap(C); board(0, 0, 0x30);
        pass();
    }

    // 通过引脚发送 Set 2 帧。flip 选择故意翻转的位，截断帧则等到接收超时。
    void send(unsigned scan, unsigned flip = 0, int bits = 11) {
        last_scan = scan;
        unsigned parity = 1 ^ (std::bitset<8>(scan).count() & 1);
        unsigned payload = ((1u << 10) | (parity << 9) | (scan << 1)) ^ flip;
        pulses = 0;
        for (int bit = 0; bit < bits; ++bit) {
            d.ps2_data = (payload >> bit) & 1;
            d.ps2_clk = 1; tick(4);
            d.ps2_clk = 0; tick(4);
        }
        d.ps2_clk = 1; d.ps2_data = 1;
        tick(bits == 11 ? 5 : (1 << 17) + 8);
        expect("frame_error pulses", pulses, flip || bits != 11);
    }
    void release(unsigned scan) { send(0xf0); send(scan); }

    void keyboard() {
        // 按键盘行排列，单独指定普通、Shift 两种字符及其扫描码。
        static constexpr unsigned codes[] = {
            0x0e,0x16,0x1e,0x26,0x25,0x2e,0x36,0x3d,0x3e,0x46,0x45,0x4e,0x55,
            0x15,0x1d,0x24,0x2d,0x2c,0x35,0x3c,0x43,0x44,0x4d,0x54,0x5b,0x5d,
            0x1c,0x1b,0x23,0x2b,0x34,0x33,0x3b,0x42,0x4b,0x4c,0x52,
            0x1a,0x22,0x21,0x2a,0x32,0x31,0x3a,0x41,0x49,0x4a,
            0x29,0x0d,0x5a,0x66,0x76
        };
        static constexpr char normal[] = "\x60" "1234567890-=qwertyuiop[]\\asdfghjkl;'zxcvbnm,./ \t\r\b\x1b";
        static constexpr char shifted[] = "~!@#$%^&*()_+QWERTYUIOP{}|ASDFGHJKL:\"ZXCVBNM<>? \t\r\b\x1b";
        static_assert(sizeof(normal) == sizeof(shifted) && sizeof(normal)-1 == sizeof(codes)/sizeof(*codes));
        unsigned count = 0, flags = 0;
        auto show = [&](unsigned scan = 0, unsigned ascii = 0) {
            board(flags | (scan ? 0x100 : 0),
                  ((count & 255) << 16) | (ascii << 8) | scan, scan ? 0x3f : 0x30);
        };

        begin(7, "lab07 PS/2 characters / typematic / release / Shift");
        for (int shift = 0; shift <= 1; ++shift) {
            if (shift) { send(0x12); flags = 0x200; show(); }
            unsigned i = 0;
            for (unsigned key : codes) {
                unsigned ch = (shift ? shifted : normal)[i++];
                send(key); ++count; show(key, ch);
                send(key); show(key, ch);
                send(0xf0); show(key, ch); // 仅有 F0 尚不能确定哪一个键已抬起
                send(key); show();
            }
        }
        release(0x12); flags = 0; show();
        pass();

        begin(7, "lab07 PS/2 modifiers / extended / counter wrap");
        count = 0;
        send(0x12); send(0x59); release(0x12); flags = 0x200; show();
        send(0x14); send(0xe0); send(0x14); release(0x14); flags = 0x600; show();
        send(0x1c); ++count; show(0x1c, 'A');
        release(0x1c); show();
        send(0xe0); release(0x14); flags = 0x200; show();
        release(0x59); flags = 0; show();
        send(0xe0); send(0x4a); send(0xe0); release(0x4a); show(); // 小键盘 / 不应算作普通 /
        while (count < 257) {
            send(0x45); ++count; show(0x45, '0');
            release(0x45); show();
        }
        pass();

        begin(7, "lab07 PS/2 start / parity / stop / timeout recovery");
        for (unsigned fault : {1u, 1u << 9, 1u << 10, 0u}) {
            tap(D); count = flags = 0; show();
            send(0xf0); send(0x1c, fault, fault ? 11 : 4);
            flags = 0x800; show(); // 错帧告警保持，前缀丢弃，下一通码可正常识别
            send(0x1c); ++count; show(0x1c, 'a');
            release(0x1c); show();
        }
        tap(D); count = flags = 0; show();
        pass();
    }
};
} // namespace

int run_checks(Vlabs_top& d) {
    try {
        Bench test{d};
        test.combinational();
        test.shifts();
        test.fsm();
        test.keyboard();
        std::cout << "[PASS] total " << test.total << " vectors\n";
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "[FAIL] " << ex.what() << '\n';
        return 1;
    }
}
