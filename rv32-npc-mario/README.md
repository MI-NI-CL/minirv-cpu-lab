# 单周期 MiniRV 和 RV32IM 仿真

[MiniRV](rtl/minirv_core.sv) 和 [RV32IM](rtl/rv32_core.sv) 分别编译为两个仿真器，共用同一套内存、串口和计时器模型。MiniRV 有 16 个 32 位寄存器，支持 ADD、ADDI、LUI、LW、LBU、SW、SB 和 JALR。RV32IM 另有一个 [C++ 解释器](sim/fast_rv32.cpp)，用于对照程序执行结果。

以下命令均在 `rv32-npc-mario` 目录运行。基础测试和课程验收无需游戏镜像。

## 构建仿真器与 13 项基础测试

Windows 环境需要 Python 3.10+、MSYS2 UCRT64 的 GCC/G++ 和基本工具。MSYS2 默认位于 `C:\msys64`，其他位置可用 `NPC_MSYS2` 指定。建议在无空格的英文路径下编译。首次准备时 [环境脚本](tools/setup-windows.ps1) 下载并校验指定版本的 Verilator、Make 和 RISC-V GCC，解压到当前目录下的 `build/`。已准备好 Verilator、Make、宿主 C++ 编译器和 RISC-V 交叉工具链时可跳过这一步。`RISCV_PREFIX` 可指向交叉编译器前缀，例如 `riscv-none-elf-`。

```powershell
powershell -NoProfile -File .\tools\setup-windows.ps1
python tools/build.py host --jobs 4
python tools/verify.py --smoke
```

`host` 从 SystemVerilog 和 C++ 生成 `bin/npc-mini.exe` 与 `bin/npc.exe`。工具链就绪后，最后一条命令离线汇编并执行 13 项检查，涵盖两种指令集、访存越界、非对齐、非法指令以及 MiniRV 对 x16 和 SUB 的拒绝。成功后打印 `Passed 13 RTL checks`。Windows 下也可以在构建后双击 `verify.cmd`。

打开 [求和程序](tests/minirv.S)，对照 GTKWave 中的 `build/verify/minirv.vcd`。观察 `clk`、`instruction`、`commit_rd_enable`、`commit_rd_value` 和 `a0`。从 1 加到 10 时，最终一次 ADD 把 55 写入 x10。程序接下来还会验证读写和跳转，正常退出时 a0 归零。

## 课程验收与解释器对照

```powershell
python tools/verify.py --rebuild --course
python tools/build.py fast --jobs 4
python tools/verify_fast.py --programs-only
```

首次运行课程验收时，构建程序按 [源码清单](tools/sources.lock.json) 获取指定版本的 AM 头文件、指令展开工具和 CPU 测试源文件。缓存位于 `build/am`、`build/am-kernels`，按 LF 规范化后检查 SHA-256。生成查表数据还需宿主 GCC。下一次可用 `python tools/verify.py --course` 直接重跑已生成的程序。

| 运行方式 | 验收范围 | 查看结果 |
| --- | --- | --- |
| `--smoke` | 13 项独立检查，已包含在下面的 50 项中 | `build/verify/result.json` |
| `--rebuild --course` | 50 项基础检查和 37 项专用 MiniRV 检查 | `build/verify/result.json` 的 `cpu` 和 `minirv_course` 字段 |
| `--programs-only` | 47 个程序在 RV32IM RTL 与解释器上的退出码、标准输出和状态对照 | 控制台打印 `PASS 47 RV32IM program comparisons` |

37 项专用 MiniRV 检查包括 36 个 `cpu-tests` 程序和 1 个 [串口与计时器用例](tests/io.c)。`wrong.c` 应返回 1，其余程序应返回 0。串口预期输出为 `NPC UART + timer OK (055)`。每次验收会刷新 `build/verify/result.json`。仓库保留[原始验收记录](evidence/acceptance.json)、[指令统计](evidence/minirv-instruction-audit.json)、[求和波形](evidence/minirv.vcd)与[串口输出](evidence/uart-timer.txt)。不同数据集有重叠，不能直接加总。

## 单周期数据通路

```mermaid
flowchart LR
    PC[PC 寄存器] -->|取指地址| RAM[仿真 RAM]
    RAM -->|32 位指令| DEC[指令译码]
    DEC -->|寄存器编号| RF[16×32 寄存器堆]
    DEC -->|扩展立即数与运算选择| EX[加法器与 PC 选择]
    RF -->|源操作数| EX
    RF -->|存储数据| LSU[访存单元]
    EX -->|有效地址| LSU
    LSU -->|地址、写数据和字节掩码| BUS[存储与 MMIO]
    BUS --> RAM
    BUS --> RTC[时钟]
    BUS --> UART[串口]
    BUS --> KEY[键盘]
    BUS -->|读数据| LSU
    EX -->|运算结果| WB[写回选择]
    LSU -->|扩展后的读数据| WB
    WB -->|时钟上升沿写回| RF
    EX -->|PC 加 4 或 JALR 目标| PC
```

1. `rtl/minirv_core.sv` 是独立 MiniRV 数据通路，`rtl/rv32_core.sv` 是 RV32IM 扩展核。当前 PC 指向的指令在同一个时钟周期内完成译码、执行和访存，时钟上升沿更新 PC 及目标寄存器。`x0` 恒为零，`EBREAK` 以 `a0` 为退出值。
2. 仿真板提供内存、串口、时钟和按键接口。程序通过 `putch()` 发送字符，每帧写完后触发一次帧同步。
3. 窗口按帧起始标记组装字符。按键经输入管道和 MMIO 交给客体，同一按键的按下和松开分两轮扫描读取。

### 指令和地址

| 项目 | 实现 |
| --- | --- |
| MiniRV 硬件 | `npc-mini.exe`，16 个 32 位寄存器，八条课程指令，独立译码与加法数据通路 |
| RV32IM 硬件 | `npc.exe`，32 个 32 位寄存器，执行 RV32IM 整数指令，用于字符版逐周期对照 |
| 入口与 RAM | 复位 PC `0x80000000`，128 MiB、小端内存。最高 8 MiB 为只读卡带窗口 |
| 串口 | `0x10000000` 的低字节发送字符，`0x10000004` 提供就绪状态 |
| 时钟 | 高字 `0x20000004` 锁存当前微秒计数，低字 `0x20000000` 读出同一时刻的低 32 位 |
| 键盘 | `0xa0000060` 读取一个事件，位 15 表示按下，低位是按键编号 |
| 字符帧标记 | 客体写 `0x10000008`，仿真器刷新串口输出并增加已完成帧数 |
| 异常 | 非法指令、未对齐及越界访问停止仿真并记录原因。半字和字访存在 RTL 层要求自然对齐 |

MiniRV 的 `add/addi`、访存地址和 `jalr` 目标共用加法器。`lbu` 按地址低两位选择一个字节并零扩展，`sb` 生成对应的字节写掩码。其他高级运算由编译阶段展开成八条指令组成的序列。本工程的验收平台是 Windows 下的 Verilator 软件仿真。


## 可选的串口应用

仓库不包含卡带 ROM 和内存快照，构建过程不下载或提取 ROM。请只使用有权使用的兼容 iNES 文件。两个运行窗口都显示 128 × 60 字符，需 Python 的 Tkinter 支持。使用扩展核的客体程序还需 Git。下列路径仅为本地文件示例。

| 执行方式 | 客体程序 | 构建与运行 |
| --- | --- | --- |
| MiniRV 逐周期仿真 | LiteNES | `python tools/build_minirv.py --game`，然后 `python tools/viewer.py --course "example.nes"` |
| RV32IM 逐周期仿真 | FCEUX-AM | `python tools/build.py guest`，然后 `python tools/viewer.py --rtl "example.nes"` |
| RV32IM 指令解释 | FCEUX-AM | 已完成 `guest` 和 `fast` 后，运行 `python tools/viewer.py "example.nes"` |

窗口将方向键或 WASD、J 或空格、K、Enter 映射到手柄输入，Esc 退出。MiniRV 逐周期模拟的启动耗时明显高于解释器。实际启动时长受机器性能、软件与卡带内容影响。

`play-course.cmd` 与 `play.cmd` 分别启动课程模式与快速模式，可传入本地文件路径。若省略路径，工具会检查本地 `bin/mario.nes`。`tools/make_quick_start.py`、`verify.py --game`、`verify_fast.py` 的游戏相关检查依赖原实验所用的特定卡带、按键时序和本机生成的快照，不适用于任意卡带。更换卡带或重编译后请不要沿用旧快照。游戏命令不属于上面的处理器验收。

## 字符帧与串口记录

课程实验中，两次从复位开始执行同一程序，串口日志的大小却相差 12 字节。串口同时传输画面和计时文字，直接比较文件长度无法判断画面是否一致。

| 课程报告中的记录 | 原始日志（字节） | 计时文本中的秒数（字节） | 完整帧数 | 画面与换行（字节） |
| --- | ---: | ---: | ---: | ---: |
| 首次运行 | 175,358 | 108 | 22 | 170,280 |
| 再次运行 | 175,346 | 96 | 22 | 170,280 |

两份记录各有 44 处以秒为单位的计时值。去掉这些数字后，剩余日志完全一致。按帧提取后，22 帧画面逐字节一致。每帧有 60 行，每行 128 个单字节字符，统一在每行末尾保留一个换行符，共 `60 × (128 + 1) = 7,740` 字节。

[仿真板](sim/board.cpp)每收到一次对 `0x10000008` 的写入就将完成帧数加一。[运行统计示例](evidence/uart-play/minirv-22.json)来自另一次独立运行，`cycles` 统计处理器时钟周期，`frames` 统计完成的字符帧。计时文本随运行环境变化，`uart_bytes` 也会随之变化。

![课程实验第 17 帧的串口字符输出](evidence/uart-play/frame-17.png)

第 17 帧标题中字母 M 左上角的 `O` 位于第 20 行、第 26 列。按行列从 1 开始、字节偏移从 0 开始计算，它在该帧中的偏移为 `(20 − 1) × 129 + (26 − 1) = 2,476` 字节。可以在下面的比对代码中用 `first[16][2476:2477]` 读出该字符。

### 本地比对

完成上面的 MiniRV 仿真器和客体程序构建后，在本目录的 PowerShell 中执行以下命令。将 `example.nes` 换成已获授权、能连续输出 22 帧的本地测试镜像。两次运行保持镜像和输入条件一致。

```powershell
foreach ($n in 1, 2) {
    .\bin\npc-mini.exe --image bin/litenes-minirv.bin --rom "example.nes" --frames 22 --cycles 0 --uart-log "build/run-$n.serial" --quiet
}
```

在同一目录将以下代码保存为临时脚本并用 Python 运行。[帧解析器](tools/frames.py)按光标归位序列定位帧首，检查行宽、行数和字符集。它只在行间插入换行符，因此比对前要为最后一行补一个换行符。

```python
from pathlib import Path
import sys

sys.path.insert(0, "tools")
from frames import iter_frames

def read_frames(path):
    with Path(path).open("rb") as stream:
        return [frame + b"\n" for frame in iter_frames(stream)]

first = read_frames("build/run-1.serial")
second = read_frames("build/run-2.serial")
assert len(first) == len(second) == 22, "需要两份完整的 22 帧记录"
assert first == second, "字符画面存在差异"
print(len(first), sum(map(len, first)))  # 22 170280
```

换用其他测试程序时，按实际输出调整帧数。该检查只比较串口字符画面，处理器的寄存器写回和访存行为由前面的 RTL 测试单独验证。

## 来源与边界

本项目在 AI 辅助下实现了处理器、仿真板、AM 适配及验收脚本。参考课程 [D4 硬件实现](https://ysyx.oscc.cc/docs/2407/d/4.html) 与 [D5 外设](https://ysyx.oscc.cc/docs/2407/d/5.html)。测试平台为本地 Verilator 仿真，未完成板级时序或 FPGA 验收。

| 依赖 | 用途 | 版本 |
| --- | --- | --- |
| [AbstractMachine](https://github.com/NJU-ProjectN/abstract-machine/tree/9bc0a93c52c928a6de970f39a507be94cfb63a9f) | AM 接口、运算辅助代码与 MiniRV 指令展开宏 | `9bc0a93` |
| [AM Kernels](https://github.com/NJU-ProjectN/am-kernels/tree/9c433f7cf4b4e05d09543bf7e269b23502d1b2b6/tests/cpu-tests) | CPU 测试与可选 LiteNES 模拟器源文件 | `9c433f7` |
| [FCEUX-AM](https://github.com/NJU-ProjectN/fceux-am/tree/d5524ba624300869d6c793f01e6632e4dc3066ef) | 可选 RV32IM 客体模拟器 | `d5524ba` |

构建工具只在 `build/` 中准备第三方源码，相关许可及版权声明以上游为准。`bin/`、`build/`、`tests/images/` 和本地卡带数据均排除在版本控制之外。
