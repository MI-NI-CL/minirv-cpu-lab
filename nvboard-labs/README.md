# NVBoard 数字逻辑实验

五个实验共用一个 [SystemVerilog 顶层](rtl/labs_top.sv) 和一份 [引脚约束](board/labs.nxdc)。Verilator 执行电路，NVBoard 提供开关、按键、LED、数码管和 PS/2 键盘。[从实验到处理器](docs/从实验到处理器.md) 对照 MiniRV 中的实际信号解释数据通路。

## Windows 上从源码运行

准备 64 位 Windows、Python 3.10 以上版本、Windows 自带的 tar 和 MSYS2 UCRT64 的 GCC、binutils 及常用 shell 工具。使用不含空格的英文路径。MSYS2 安装在其他位置时，先设置环境变量 `MSYS2_ROOT` 指向安装根目录。面板需要微软雅黑或黑体。

在本目录打开 PowerShell，依次执行：

```powershell
python -X utf8 tools/fetch_deps.py
.\build.cmd
.\verify.cmd --no-pause
.\run.cmd 1
```

首次运行脚本从上游获取校验过的 [依赖](docs/依赖说明.md)，不会全局安装软件。构建和自检在本地完成。自检通过后显示 `All five labs passed`，本次日志、VCD 和截图写入 `build/verify/`，与仓库内的 [实验记录](evidence/) 分开。

运行窗口打开后按 F1、F2、F3、F6、F7 切换实验，也可以直接执行 `.\run.cmd 7` 打开实验七。开关从右到左依次为 SW0 至 SW15，数码管最右是第 0 位，默认显示十六进制。点击“载入示例”会恢复一组输入并复位，实验七的示例会模拟按住 A 约一秒。

| 入口 | 代码 | 一次可观察的变化 | 本地自检 |
|---|---|---|---:|
| [F1](evidence/lab01.png) | [选择器](rtl/lab01.sv) | 载入示例，拨动 SW0，输出从 2 变为 3 | 1,024 |
| [F2](evidence/lab02.png) | [译码器、编码器](rtl/lab02.sv) | 输入 0E 时编号为 3，再置 SW7 后编号为 7 | 512 |
| [F3](evidence/lab03.png) | [全加器、加减法器与 ALU](rtl/lab03.sv) | 7 加 1 得 8 的位型，LD5 亮，LD4 灭 | 2,048 |
| [F6](evidence/lab06.png) | [寄存器、桶形移位器与 LFSR](rtl/lab06.sv) | 点 R，最低两位依次为 01、80、40、20、10、88 | 12,549 |
| [F7](evidence/lab07.png) | [九状态检测器](rtl/lab07_fsm.sv) 和 [PS/2 键盘](rtl/lab07.sv) | 连点 C 四次点亮 LD0，按住 A 显示 01 61 1C | 3,515 |

## 引脚与操作

**实验一**　SW1 至 SW0 是选择端，SW3 至 SW2 为 X0，随后三组各两位分别接 X1、X2、X3。LD1 至 LD0 显示 F。数码管从左到右显示 X3、X2、X1、X0、空、Y、空、F。

**实验二**　SW7 至 SW0 是输入。SW8 默认为 0，拨到 1 禁用编码。右端数码管和 LD2 至 LD0 显示最高有效位编号。LD4 表示有效，LD15 至 LD8 显示对应的独热码。全零时 LD4 和最右位熄灭，仅 SW0 有效时 LD4 亮且显示 0。其余三对数码管从左到右显示格雷码逆转换、格雷码、原输入。[数码管译码](rtl/hex7.sv) 使用 NVBoard 的 a 到 g 加小数点排列，低电平点亮。

**实验三**　SW3 至 SW0 接 A，SW7 至 SW4 接 B。LD3 至 LD0 为结果，LD4 至 LD7 分别为最高位进位、溢出、零和借位。减法有借位时进位为 0。非加减操作只有零标志随结果改变。四个亮起的数码管从左到右显示操作码、A、B、结果。

| SW10 至 SW8 | 000 | 001 | 010 | 011 | 100 | 101 | 110 | 111 |
|---|---|---|---|---|---|---|---|---|
| ALU | 加 | 减 | A 按位取反 | 与 | 或 | 异或 | 有符号 A 小于 B | A 等于 B |
| 实验六寄存器 | 清零 | 并行置数 | 逻辑右移 | 逻辑左移 | 算术右移 | 最高位串行输入 | 循环右移 | 循环左移 |

**实验六**　SW7 至 SW0 为输入，SW10 至 SW8 同时指定寄存器操作和桶形移位量。SW11 是串行输入，SW12 置 1 向左，SW13 置 1 做算术移位。数码管从左到右显示输入、桶形结果、寄存器和伪随机数，各占两位。默认 LED 高八位显示寄存器，低八位显示伪随机数。SW15、SW14 分别将其切到输入和桶形结果。

| L | R | C | U | D |
|---|---|---|---|---|
| 寄存器单步 | LFSR 单步 | 两者同时单步 | 将 SW7 至 SW0 装入 LFSR，零改为 1 | 复位 |

**实验七**　两个电路并行运行。SW0 开启检测器，SW1 是输入位，点 C 采一位。SW0 为 0 时点 C 同步复位检测器。LD7 至 LD4 显示状态，连续至少四个 0 或四个 1 时 LD0 亮。键盘可用实体按键和图中的键帽。LD8、LD9、LD10、LD11 表示键按下、Shift、Ctrl、帧错误。D 同时复位检测器和键盘。

按键次数位于第 5、4 位，ASCII 位于第 3、2 位，扫描码位于第 1、0 位。最左两位留空。按键计数从 00 到 FF，随后回到 00。长按重复通码只计一次，松手低四位熄灭，左下方保留最近一次读数。Shift 可输入大写及符号，Ctrl 独立显示。修饰键、方向键不计入字符次数。按单个字符键顺序输入，未实现多字符键同时按下时的优先级切换和小键盘输入。

## 复测与重建

- [sim/check.cpp](sim/check.cpp) 只驱动顶层引脚，用独立参考计算检查 LED、八个段码和调试输出。总计 **19,648 组**，每组为一次联合输出核对。详见 [RTL 日志](evidence/rtl.txt)。
- [sim/main.cpp](sim/main.cpp) 通过 SDL 事件队列回放开关、短按、键盘和组合键，使用 NVBoard 本身的 PS/2 串行发送器。见 [无窗口联调](evidence/board.txt) 和 [Windows 驱动联调](evidence/native.txt)。两者均为自动化事件。需要复测后者时，可在装有 pywin32 的 Python 环境里运行 `python tools/native_check.py`。此项会在独立 Windows 桌面检查窗口启动和板卡交互。
- [evidence/labs.vcd](evidence/labs.vcd) 是有代表性的短波形。用 GTKWave 打开，加入 lab、sw、btn、ledr、digits、visible、ps2_clk、ps2_data。另可展开 labs_top 下的 detector、keyboard 和 lfsr。时间单位 1 ns，每周期 20 ns。波形没有收录全部穷举向量。
- 构建器用 NVBoard 自带的 `auto_pin_bind.py` 生成接线。适配层 [sim/nv_adapter.cpp](sim/nv_adapter.cpp) 编译官方键盘、事件与板卡循环，处理 Windows 计时和鼠标键帽。串口与 VGA 空闲区域显示本地实验说明及信号，展示由 [sim/panel.cpp](sim/panel.cpp) 完成。

## 依据及边界

[一生一芯 E5](https://ysyx.oscc.cc/docs/2407/e/5.html#完成数字电路实验) 引用的南大讲义给出各项上板验收内容，见[一](https://nju-projectn.github.io/dlco-lecture-note/exp/01.html)、[二](https://nju-projectn.github.io/dlco-lecture-note/exp/02.html)、[三](https://nju-projectn.github.io/dlco-lecture-note/exp/03.html)、[六](https://nju-projectn.github.io/dlco-lecture-note/exp/06.html)、[七](https://nju-projectn.github.io/dlco-lecture-note/exp/07.html)。

这些电路和自检程序由 AI 辅助实现，在本地完成 Verilator 仿真和 NVBoard 联调。验证范围为软件仿真，不含实体 FPGA 测试。
