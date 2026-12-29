# MiniRV CPU Lab

**从一张求和电路到一颗能运行程序的单周期 CPU。** 用 SystemVerilog 搭建八指令 MiniRV，在 Verilator 中执行 RISC-V 程序，用 GTKWave 追踪寄存器写回和串口输出。另有一套 RV32IM 实现，方便对照硬件与软件各自做了哪些工作。

[读 CPU 源码](rv32-npc-mario/rtl/minirv_core.sv) · [自己接电路](circuits/) · [操作虚拟板](nvboard-labs/) · [查看波形](MiniRV-Practice/) · [对比减法开销](examples/subtract/)

![Logisim 求和电路在第九拍保存 45，左侧算出下一项 10，右侧输入端已得到 55](circuits/before.png)

图中左侧寄存器保存 **9**，右侧保存 **45**。沿中间那根线看，下一项 10 已经送到右侧加法器，输入端得到 55。再给一个上升沿，[结果写入寄存器](circuits/after.png)，比较器拉低写使能。换到 MiniRV 上，[同一个加法](rv32-npc-mario/tests/minirv.S)由一条 `ADD x10, x10, x6` 完成，能在 [235 ns 的波形](MiniRV-Practice/samples/sum.vcd)里找到。

## 先看结果

有 Python 3.10+ 就可以检查仓库里的实验记录。无需联网安装依赖，也无需游戏文件。

```sh
git clone https://github.com/MI-NI-CL/minirv-cpu-lab.git
cd minirv-cpu-lab
python check.py
```

[check.py](check.py) 读取 CSV、测试日志和 VCD 波形。要重新编译硬件并运行程序，请按 [CPU 构建说明](rv32-npc-mario/README.md) 准备工具链，再从仓库根目录运行下面三条命令。

```sh
python rv32-npc-mario/tools/build.py host --jobs 4
python rv32-npc-mario/tools/verify.py --smoke
python MiniRV-Practice/tools/practice.py send O
```

## 同一条写指令，两个目的地

```asm
addi x10, x0, 'O'    # 0x4F
lui  x15, 0x10000    # x15 = 0x10000000
sb   x10, 0(x15)     # 写一个字节
```

在 [send.S](MiniRV-Practice/send.S) 里把第二行的 `0x10000` 换成 `0x80001`，再运行一次。两次的写数据都是 `0x4F`，第 35 ns 的地址线解释了为什么只有一次能看到字符。

| 写入地址 | 去向 | 仿真串口 | 波形 |
| --- | --- | --- | --- |
| `0x10000000` | 串口发送寄存器 | 1 字节，显示 O | [uart.vcd](MiniRV-Practice/samples/uart.vcd) |
| `0x80001000` | 普通内存 | 0 字节 | [ram.vcd](MiniRV-Practice/samples/ram.vcd) |

[仿真板](rv32-npc-mario/sim/board.cpp) 按地址分派访存请求。这就是内存映射输入输出（MMIO）。完整实验还提供 [VS Code 本地扩展示例](MiniRV-Practice/tools/vscode-minirv/)。

## 处理器设计

| | [课程核 MiniRV](rv32-npc-mario/rtl/minirv_core.sv) | [扩展核 RV32IM](rv32-npc-mario/rtl/rv32_core.sv) |
| --- | --- | --- |
| 寄存器堆 | 16 × 32 位 | 32 × 32 位 |
| 指令 | ADD、ADDI、LUI、LW、LBU、SW、SB、JALR | 基本整数运算、分支、移位、乘除与求余等 |
| 具体取舍 | 数据加法器兼做访存地址和 JALR 目标计算 | 增加独立的译码、ALU 和访存模块 |
| 寄存器减法 `55 − 10` | 课程宏展开，24 拍 | 硬件执行 SUB，1 拍 |

两个顶层分别编译，每次运行一颗单核。`EBREAK` 标记测试结束。如果减数在编译时已知是 10，MiniRV 也可以只用一条 `ADDI`。[三种写法的实测波形和复测方法](examples/subtract/)解释了区别。

## 五项数字逻辑实验

| 实验 | 动手验证 | RTL 测试向量 |
| --- | --- | ---: |
| [一 · 选择器](nvboard-labs/rtl/lab01.sv) | 切换选择信号，让四路输入中的一路通过 | 1,024 |
| [二 · 译码与编码](nvboard-labs/rtl/lab02.sv) | 同时置位多个输入，检查优先级 | 512 |
| [三 · 加减法器与 ALU](nvboard-labs/rtl/lab03.sv) | 用 7 + 1 区分溢出和进位 | 2,048 |
| [六 · 移位寄存器与桶形移位器](nvboard-labs/rtl/lab06.sv) | 对照逐拍移位和三级选择器 | 12,549 |
| [七 · 状态机与 PS/2 键盘](nvboard-labs/rtl/lab07.sv) | 验证长按、松开、组合键及错误恢复 | 3,515 |

![NVBoard 上的四位补码运算，7 加 1 得到 1000，溢出标志为 1，进位为 0](nvboard-labs/evidence/lab03.png)

[五项实验日志](nvboard-labs/evidence/rtl.txt)共 19,648 组向量。[CPU 验收记录](rv32-npc-mario/evidence/acceptance.json)中的 `minirv_course` 单独列出 36 个课程程序和 1 个串口与计时器用例，其中 `wrong.c` 的预期返回值为 1。

## 字符输出和运行范围

课程核用 LiteNES 验证了 [22 帧串口输出](rv32-npc-mario/evidence/uart-play/minirv-22.json)。扩展部分用 FCEUX-AM，对照逐周期 RTL 仿真和 [C++ 指令解释器](rv32-npc-mario/sim/fast_rv32.cpp)。[运行方式与依赖](rv32-npc-mario/README.md)里列出了各入口。

项目在 AI 辅助下完成，验证范围为本地软件仿真。游戏运行需自行提供有权使用的兼容镜像。仓库不分发 ROM、游戏存档或第三方工具包。依赖版本见 [CPU 源码清单](rv32-npc-mario/tools/sources.lock.json)和 [NVBoard 工具说明](nvboard-labs/docs/依赖说明.md)。
