# MiniRV 与 RV32IM 的减法指令周期对比

[calc.S](calc.S) 在三种配置下计算 55 − 10，均将 45 写入 `x10`。运算区间从 `before_sub` 到 `after_sub`。完整程序还包含 3 条准备指令、1 条校验结果的 `ADDI` 和 1 条退出指令 `EBREAK`。

| 条件 | 实际执行 | 减法运算（时钟周期） | 完整程序（时钟周期） | 原始波形 |
| --- | --- | ---: | ---: | --- |
| 两个寄存器，MiniRV | 课程工具展开 `SUB` | 24 | 29 | [COURSE.vcd](samples/COURSE.vcd) |
| 两个寄存器，RV32IM | `sub x10,x11,x12` | 1 | 6 | [HARDWARE.vcd](samples/HARDWARE.vcd) |
| 编译时已知减数为 10，MiniRV | `addi x10,x11,-10` | 1 | 6 | [CONST.vcd](samples/CONST.vcd) |

## MiniRV 寄存器减法的 24 个时钟周期

MiniRV 只有八种基础指令。课程[汇编宏](https://github.com/NJU-ProjectN/abstract-machine/blob/9bc0a93c52c928a6de970f39a507be94cfb63a9f/tools/minirv/inst-replace.h)用 `A + (~B) + 1` 算出差。这里的 `not` 也是宏。

1. 先保存临时寄存器和减数，取查找表的基址，共 4 条。
2. 每个字节执行一次 `LBU → ADD → LBU → SB`，依次读出原字节、计算索引地址、读出反码并存回。4 个字节共 16 条。
3. 恢复临时寄存器，再装入拼好的 32 位反码，共 2 条。此时 `0x0000000A` 变成 `0xFFFFFFF5`，按有符号数读为 −11。
4. 最后两条 `ADD`、`ADDI` 依次得到 44、45。

打开第一份波形，找到 `a0`（即 `x10`），按十进制显示。265 ns 写入 44，275 ns 写入 45，285 ns 验证通过后清零。另两份波形在 45 ns 写入 45。

在[四位加减法器](../../nvboard-labs/rtl/lab03.sv)里，控制线 `sub` 同时接到 B 输入的异或门和加法器最低位进位。该数据通路在同一个时钟周期内完成按位取反和加一。[RV32IM 的 ALU](../../rv32-npc-mario/rtl/rv32_alu.sv) 用 `a - b` 描述减法，门级结构由综合工具决定。`SUB` 属于基本整数指令集，M 扩展提供乘除法。

## 本地复测

按 [CPU 构建说明](../../rv32-npc-mario/README.md) 配置工具链，在仓库根目录执行以下命令。前两条命令生成两个仿真器和课程宏所需的查找表。

```sh
python rv32-npc-mario/tools/build.py host --jobs 4
python rv32-npc-mario/tools/verify.py --rebuild --course
python examples/subtract/measure.py
```

[测量脚本](measure.py) 用符号地址差统计连续指令的数量，再核对仿真器周期数和退出码。生成的反汇编、统计和新波形在 `out/`，不会替换上表的记录。测得的周期数只对应这份程序、宏和仿真环境，不能直接推算整段程序的加速比。
