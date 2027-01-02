# MiniRV · 单周期 RISC-V 处理器设计与仿真

本项目用 SystemVerilog 实现了支持 8 条指令的单周期 MiniRV，配套 C++ 仿真板、内存映射外设和 Verilator 测试。作为计算机组成原理课程设计的扩展，项目还实现了单周期 RV32IM 核，用于比较两种处理器执行同一运算所需的时钟周期数。

[MiniRV 源码](rv32-npc-mario/rtl/minirv_core.sv) · [仿真环境](rv32-npc-mario/README.md) · [Logisim 电路](circuits/) · [NVBoard 实验](nvboard-labs/) · [GTKWave 波形](MiniRV-Practice/)

![GTKWave 累加波形，235 ns 上升沿将 a0 从 45 更新为 55](MiniRV-Practice/sum.png)

[累加程序](rv32-npc-mario/tests/minirv.S)最后一次执行 `add x10, x10, x6` 时，两个操作数分别为 45 和 10。**235 ns 上升沿将 55 写入 x10。** 寄存器更新后，加法器短暂输出 65，x10 仍保持 55。[原始波形](MiniRV-Practice/samples/sum.vcd) · [GTKWave 观察步骤](MiniRV-Practice/#寄存器写回)

## 本地运行

### 核对已有实验记录

需要 Python 3.10 或更高版本，仅使用标准库。克隆后从仓库根目录运行，无需安装仿真工具。

```sh
git clone https://github.com/MI-NI-CL/minirv-cpu-lab.git
cd minirv-cpu-lab
python check.py
```

[check.py](check.py) 读取已有的 CSV、日志和波形，不会重新编译 RTL。正常运行时输出 7 行 `[OK]`。

| 验证对象 | 记录 | 检查内容 |
| --- | --- | --- |
| Logisim 累加器 | [53 个采样点](circuits/逐拍验证.csv) | 复位、写入、停止条件与结果保持 |
| NVBoard 数字逻辑 | [5 项实验，19,648 组输入](nvboard-labs/evidence/rtl.txt) | 各实验的测试向量数和通过状态 |
| MiniRV 程序 | [36 个课程程序和 1 个外设用例](rv32-npc-mario/evidence/acceptance.json) | 退出原因、返回值、串口与计时器活动 |
| 指令波形 | [累加与字节写入](MiniRV-Practice/) · [减法对照](examples/subtract/) | 写回值、地址、字节掩码和执行周期数 |

### 从源码运行仿真

Windows x64 环境需要 Python、MSYS2 UCRT64、Verilator、Make 和 RISC-V GCC。首次使用按[工具链说明](rv32-npc-mario/README.md)准备依赖。以下命令均从仓库根目录执行。

```powershell
python rv32-npc-mario/tools/build.py host --jobs 4
python rv32-npc-mario/tools/verify.py --smoke
python MiniRV-Practice/tools/practice.py check
```

第一条命令生成 `npc-mini` 和 `npc` 两个仿真器。第二条运行 13 项基础测试，第三条重新执行累加、串口和内存对照实验。安装 GTKWave 后，可用 `python MiniRV-Practice/tools/practice.py sum --sample` 打开上图对应的信号。

## 处理器设计

| | [MiniRV](rv32-npc-mario/rtl/minirv_core.sv) | [RV32IM](rv32-npc-mario/rtl/rv32_core.sv) |
| --- | --- | --- |
| 通用寄存器 | 16 × 32 位 | 32 × 32 位 |
| 指令 | ADD、ADDI、LUI、LW、LBU、SW、SB、JALR | RV32I 整数指令及 M 扩展乘除法 |
| 执行通路 | 算术运算、访存地址和跳转目标共用数据加法器 | 独立的译码、ALU 和访存模块 |
| 寄存器减法 `55 − 10` | 汇编宏展开后执行 24 个时钟周期 | 硬件执行一条 `SUB`，用 1 个时钟周期 |

两个处理器分别编译运行。上表只统计两个操作数均来自寄存器时的减法指令序列。若编译时已知减数为 10，MiniRV 直接执行 `ADDI` 加上 −10，也只需 1 个时钟周期。[三组波形与复测命令](examples/subtract/)

### 加法器复用与寄存器写回

MiniRV 的 8 条指令中有 7 条使用同一个数据加法器。`ADD` 和 `ADDI` 直接写回运算结果，4 条访存指令用结果寻址，`JALR` 将结果最低位清零后作为跳转目标。`LUI` 则将指令高 20 位与 12 个零拼接后写回。

```systemverilog
assign sum = operand1 + (add_register ? operand2 : immediate);
assign sequential_pc = pc + 32'd4;
assign next_pc = jump ? {sum[31:1], 1'b0} : sequential_pc;
```

执行 `JALR` 时，处理器在同一个时钟周期内计算跳转目标和返回地址。独立的 `PC + 4` 通路提供返回地址，数据加法器同时计算目标地址。[数据通路](rv32-npc-mario/rtl/minirv_core.sv) · [寄存器堆](rv32-npc-mario/rtl/rv32_regfile.sv)

### 存储器与串口

[串口程序](MiniRV-Practice/send.S)使用 `SB` 写出大写字母 O 的编码 `0x4F`。把基址寄存器 `x15` 的值从 `0x10000000` 改为 `0x80001000`，同一条存储指令就会写入 RAM。

![同一条 SB 指令在仿真板上按地址选中 UART 或 RAM](MiniRV-Practice/store-byte.png)

| 目标地址 | 提交时刻 | 字节掩码 | 结果 |
| --- | --- | --- | --- |
| [0x10000000](MiniRV-Practice/samples/uart.vcd) | 35 ns | `0001` | 串口输出 1 字节，显示 O |
| [0x80001000](MiniRV-Practice/samples/ram.vcd) | 35 ns | `0001` | 写入 RAM，串口输出 0 字节 |

[仿真板](rv32-npc-mario/sim/board.cpp)根据地址选择设备，字节掩码决定修改目标字中的哪些字节。[非零偏移的字节写入实验](MiniRV-Practice/#字节写掩码)展示了如何只替换第二个字节。

## 数字逻辑实验

### Logisim 累加电路

![第九个有效上升沿之后，计数寄存器保存 9，累加寄存器保存 45，数据输入端为 55](circuits/before.png)

> 从 1 加到 10 只要 10 个时钟周期，接线快给我接死了。

第 10 个有效上升沿将 55 写入累加寄存器。随后加法器输出 65，比较器已关闭写使能，再输入 3 个时钟脉冲，寄存器仍为 55。[写入后的电路状态](circuits/after.png)

页首的 MiniRV 波形也出现过 65，但原因不同。寄存器更新后，仿真平台仍短暂保留上一条 `ADD` 指令。到 240 ns，输入指令切换为 `ADDI`，下一个上升沿写入的目标已变为 `x6`。

[选择器与数码管接线](circuits/) · [累加电路源文件](circuits/Sum1to10.circ) · [逐周期验证记录](circuits/逐拍验证.csv)

### NVBoard 实验

| 实验六 · 移位寄存器与桶形移位器 | 实验七 · PS/2 键盘 |
| --- | --- |
| ![寄存器 Q 保持 81，算术右移四位输出 F8](nvboard-labs/evidence/lab06.png) | ![第一次按下 A 键，显示 01 61 1C](nvboard-labs/evidence/lab07.png) |
| 输入 `0x81`，桶形移位器算术右移四位得到 `0xF8`，寄存器 Q 仍为 `0x81`。 | 首次按下 A 键，依次显示按键次数 `01`、小写 a 的 ASCII 码 `61` 和扫描码 `1C`。 |

| 模块 | 关键测试 | RTL 测试向量 |
| --- | --- | ---: |
| [四选一选择器](nvboard-labs/rtl/lab01.sv) | 四路输入依次为 0、1、2、3，选择码从 10 切到 11，输出从 2 切到 3 | 1,024 |
| [优先编码器](nvboard-labs/rtl/lab02.sv) | 区分全零输入与仅第 0 位有效的输入 | 512 |
| [四位 ALU](nvboard-labs/rtl/lab03.sv) | 7 + 1 得到 `1000`，补码溢出标志为 1，进位为 0 | 2,048 |
| [移位寄存器与桶形移位器](nvboard-labs/rtl/lab06.sv) | `0x81` 算术右移 4 位得到 `0xF8`，对照时序和组合逻辑的输出 | 12,549 |
| [PS/2 键盘](nvboard-labs/rtl/lab07.sv) | 长按同一按键仅计数一次，松开再按才递增 | 3,515 |

[运行虚拟开发板](nvboard-labs/) · [四位 ALU 实验截图](nvboard-labs/evidence/lab03.png) · [从选择器到 ADDI 数据通路](nvboard-labs/docs/从实验到处理器.md)

## 程序验证与串口应用

课程验收首先检查 `EBREAK` 退出原因，再核对 `a0`。其中 `wrong` 用例的预期返回值是 1，其余用例为 0。[外设用例](rv32-npc-mario/tests/io.c)向串口写出 26 字节，并读取计时器 6 次。

字符游戏实验使用 MiniRV 执行 LiteNES，通过内存映射接口输出 128 列 × 60 行的字符画面。课程实验中，两次从复位开始运行，各输出 22 帧。原始串口记录相差 12 字节，差异全部来自计时文字。分离计时信息后，两次提取的画面内容逐字节一致，计入换行符后每份共 **170,280 字节**。

![MiniRV 串口第 17 帧输出，128 列 × 60 行](rv32-npc-mario/evidence/uart-play/frame-17.png)

第 17 帧首次显示标题。上图来自课程报告中的串口实验，每个字符都由 MiniRV 执行程序后通过串口输出。

[本地运行与帧比对方法](rv32-npc-mario/#字符帧与串口记录) · [另一次 MiniRV 运行统计](rv32-npc-mario/evidence/uart-play/minirv-22.json) · [RV32IM 与解释器对照](rv32-npc-mario/evidence/uart-play/compare.json)

## 实验范围与依赖

验证在本地软件仿真环境中完成。部分 RTL 和测试程序使用 AI 辅助编写。运行可选游戏示例需自行提供有权使用的兼容镜像，仓库不分发 ROM、游戏存档或第三方工具包。

[CPU 依赖版本](rv32-npc-mario/tools/sources.lock.json) · [NVBoard 依赖说明](nvboard-labs/docs/依赖说明.md) · [VS Code 串口实验扩展](MiniRV-Practice/tools/vscode-minirv/)
