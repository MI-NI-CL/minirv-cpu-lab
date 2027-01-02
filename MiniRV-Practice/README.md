# MiniRV 单步观察与串口实验

[累加程序](../rv32-npc-mario/tests/minirv.S)用于观察寄存器写回和字节写掩码。[串口程序](send.S)将同一字节写到两个不同地址，用于验证仿真板的地址译码。两个实验均使用 MiniRV RTL 仿真，无需物理串口。

## 直接查看波形

已有的三份 VCD 来自 `npc-mini` 的 RTL 仿真。用 GTKWave 打开任一文件即可，无需编译。下表中的地址和数据使用十六进制，求和结果使用十进制。

| 文件 | 定位 | 读数 |
| --- | --- | --- |
| [sum.vcd](samples/sum.vcd) | 235 ns 上升沿 | x10 从 45 更新为 55 |
| [uart.vcd](samples/uart.vcd) | 35 ns 上升沿 | 地址 `10000000`，数据 `0000004F`，串口收到大写字母 O |
| [ram.vcd](samples/ram.vcd) | 35 ns 上升沿 | 地址 `80001000`，数据 `0000004F`，串口收到 0 字节 |

如果安装了 Python 3.10+ 和支持 Tcl 的 GTKWave，可在本目录下运行以下命令自动添加信号。将 `gtkwave` 放入 PATH，或将环境变量 `GTKWAVE` 设为可执行文件的绝对路径。

```sh
python tools/practice.py sum --sample
python tools/practice.py uart --sample
python tools/practice.py ram --sample
```

### 寄存器写回

![GTKWave 原始波形，235 ns 上升沿写回 55](sum.png)

在左侧选择 `TOP`，依次选中 `clk`、`a0[31:0]` 并点击 **Append**。展开 `TOP → minirv_core`，以相同方式添加 `operand1`、`operand2` 和 `sum`。选中数据行，右键选择 **Data Format → Decimal**，在波形区放大 224 到 246 ns。

| 信号 | 233 ns | 237 ns | 242 ns |
| --- | ---: | ---: | ---: |
| operand1 | 45 | 55 | 10 |
| operand2 | 10 | 10 | 0 |
| sum | 55 | 65 | 11 |
| a0（x10） | 45 | 55 | 55 |

235 ns 时，x10 采样上升沿前的 55。寄存器更新后，输入仍是旧指令，组合逻辑短暂算出 65。240 ns 时，仿真器送入给 x6 加 1 的新指令，结果变成 11，x10 保持 55。可对照 [求和程序](../rv32-npc-mario/tests/minirv.S) 和 [寄存器堆](../rv32-npc-mario/rtl/rv32_regfile.sv)。

### 字节写掩码

在 `sum.vcd` 中定位 250–300 ns，添加 `data_write`、`data_addr`、`data_wmask`、`data_wdata`、`data_read` 和 `data_rdata`。地址和数据用十六进制显示，掩码用二进制显示。

![依次执行 SW、SB、LBU 和 LW 的总线波形](byte-mask.png)

| 有效上升沿 | 指令 | 观察结果 |
| --- | --- | --- |
| 255 ns | `sw a0, 0(t0)` | 地址 `0x800000A0`，掩码 `1111`，写入整字 `0x00000037` |
| 275 ns | `sb a1, 1(t0)` | 地址 `0x800000A1`，掩码 `0010`，只修改第二个字节 |
| 285 ns | `lbu a2, 1(t0)` | 读取第二个字节，零扩展后得到 `0x000000FF` |
| 295 ns | `lw a0, 0(t0)` | 读回整字 `0x0000FF37`，最低字节仍为 `0x37` |

270 ns 时，`SB` 已将写数据左移 8 位，数据总线为 `0xFFFFFF00`。275 ns 提交时只有掩码对应的字节有效。280 ns 开始的读操作可在总线上观察到更新后的整字。[字节选择与数据对齐逻辑](../rv32-npc-mario/rtl/minirv_core.sv)

### 串口与内存地址译码

[send.S](send.S) 的前三条指令如下。

```asm
addi x10, x0, 'O'
lui  x15, 0x10000
sb   x10, 0(x15)
```

第一行把 O 的 ASCII 编码 79 存进 x10。第二行将立即数左移 12 位，得到串口地址 `0x10000000`。第三行将 x10 的低八位写到这个地址。将第二行的 `0x10000` 改为 `0x80001` 后，目的地址变成普通内存 `0x80001000`。末尾两条指令将返回值清零并通过 `ebreak` 结束仿真。

![SB 访问串口与内存的地址译码](store-byte.png)

在 `TOP` 里添加 `clk`、`data_write`、`data_addr`、`data_wdata`、`data_wmask`、`commit`，将掩码设置为二进制。两次在 35 ns 均有写使能和提交信号，字节掩码均为 `0001`。由 [仿真板](../rv32-npc-mario/sim/board.cpp) 根据地址分发写请求。

## 从源码重新运行

保留本目录和 [rv32-npc-mario](../rv32-npc-mario/) 的相邻关系，或设置 `MINIRV_ROOT` 指向 CPU 工程的绝对路径。先在 CPU 目录执行 `python tools/build.py host`。准备支持 RV32E 的 RISC-V GCC、objcopy、objdump。默认查找项目的 xPack 工具链或 PATH 下的 `riscv-none-elf-`、`riscv64-unknown-elf-` 工具，也可以设置 `RISCV_PREFIX` 指定前缀，包含末尾的连字符。

回到本目录，进行无图形界面的自检或发送一个字母。

```sh
python tools/practice.py check
python tools/practice.py send O
```

自检在独立 MiniRV 核上运行求和、串口发送和内存对照，成功时打印 `PASS`。新波形、反汇编、串口原始字节及运行统计写入 `out/`，不会覆盖 `samples/`。GTKWave 重新打开文件后才能看到最新结果。

在 Windows 上也可以双击下列入口。查看波形时需要安装 GTKWave。

| 入口 | 操作 |
| --- | --- |
| `01-看求和波形.cmd` | 重跑求和并定位到 235 ns 附近 |
| `02-串口发字母.cmd` | 直接回车使用 send.S 中的字符，输入字母可临时替换。发送后输入 1 换字母、2 对照内存、Q 退出，回车看波形 |
| `03-自己添加信号.cmd` | 重跑求和，打开空白信号列表供手动选择 |

## 可选的 VS Code 练习

[扩展源码](tools/vscode-minirv/) 面向 Windows x64、MSYS2 UCRT64 和桌面版 VS Code 1.90+。先按上文完成 CPU 主机构建。原生模块需要同一版 G++、`build/vmini` 下的模型对象以及 Verilator 头文件。非默认位置可设 `NPC_MSYS2` 为 MSYS2 安装根目录、`CXX` 为 G++ 可执行文件、`VERILATOR_ROOT` 为含 `include/verilated.h` 的目录。

在本目录的 PowerShell 中运行以下命令。

```powershell
python tools/vscode-minirv/build_native.py
code --new-window --extensionDevelopmentPath="$PWD/tools/vscode-minirv" "$PWD/VSCode"
```

在新的开发窗口打开 [hello.s](VSCode/hello.s)，点击左下角 **运行 MiniRV**。输出面板中的 **MiniRV 串口** 显示 O、1 字节、`0x4F` 和 5 个周期。双击字母 O，换成 B，再次运行会得到 `0x42`。

扩展只处理可信工作区中 `MiniRV-Practice/VSCode` 目录下的 `.s` 文件。小型汇编器只识别 `addi`、`lui` 和 `sb`，自动补上清零和退出两条指令。原生绑定复用同一仿真循环和 Verilator 模型，结果写入 `VSCode/out/`。普通命令行实验走 RISC-V GCC 工具链，无需安装扩展。
