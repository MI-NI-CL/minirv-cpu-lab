"""Compile the small MiniRV examples, simulate the RTL or view captured traces."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess as sp
import sys
import time

HERE = Path(__file__).resolve().parent
LAB = HERE.parent
CORE = Path(os.getenv("MINIRV_ROOT", LAB.parent / "rv32-npc-mario")).resolve()
OUT = LAB / "out"
EXE = ".exe" if os.name == "nt" else ""
RTL = CORE / "bin" / ("npc-mini" + EXE)
HIDDEN = getattr(sp, "CREATE_NO_WINDOW", 0)


def gcc_tool(tool):
    # Match the CPU project's RISCV_PREFIX convention, including the trailing '-'.
    prefix = os.environ.get("RISCV_PREFIX")
    if prefix:
        return prefix + tool
    local = CORE / "build" / "xpack-riscv-none-elf-gcc-15.2.0-1" / "bin"
    exe = local / ("riscv-none-elf-" + tool + EXE)
    if exe.is_file():
        return exe
    for base in ("riscv-none-elf-", "riscv64-unknown-elf-"):
        found = shutil.which(base + tool)
        if found:
            return found
    raise FileNotFoundError("未找到 RISC-V " + tool + "。请设置 RISCV_PREFIX，参见 README。")


def run(args, echo=False):
    p = sp.run(args, cwd=OUT, stdin=sp.DEVNULL, stdout=None if echo else sp.PIPE,
               stderr=sp.PIPE, creationflags=0 if echo else HIDDEN)
    if p.returncode:
        raise RuntimeError(p.stderr.decode("utf8", "replace") or str(args))
    return p


def assemble(stem, asm):
    OUT.mkdir(exist_ok=True)
    elf = stem + ".elf"
    image = stem + ".bin"
    run([gcc_tool("gcc"), "-march=rv32e", "-mabi=ilp32e", "-mno-relax",
         "-nostdlib", "-T", CORE / "guest/link.ld", "-o", elf, asm])
    run([gcc_tool("objcopy"), "-O", "binary", elf, image])
    dis = run([gcc_tool("objdump"), "-d", "-M", "no-aliases,numeric", elf])
    (OUT / (stem + ".asm")).write_bytes(dis.stdout)
    return image


def simulate(stem, image, echo=False):
    if not RTL.is_file():
        raise FileNotFoundError(f"缺少 {RTL}。请先在 CPU 目录执行 python tools/build.py host。")
    args = [RTL, "--mini", "--image", image, "--cycles", "128", "--vcd", stem + ".vcd",
            "--trace-cycles", "64", "--stats", stem + ".json", "--uart-log", stem + ".serial"]
    p = run(args, echo)
    info = json.loads((OUT / (stem + ".json")).read_text("utf8"))
    if not info["dedicated_minirv"] or info["reason"] != "ebreak" or info["a0"] != 0:
        raise RuntimeError(f"CPU 状态异常，检查 out/{stem}.json")
    data = (OUT / (stem + ".serial")).read_bytes()
    if len(data) != info["uart_bytes"] or (not echo and p.stdout != data):
        raise RuntimeError(f"串口记录不一致，检查 out/{stem}.serial")
    return data


def simulate_sum():
    image = assemble("sum", CORE / "tests/minirv.S")
    return simulate("sum", image)


def compile_and_send(letter="", ram=False, interactive=False):
    src = (LAB / "send.S").read_text("utf-8-sig")
    if letter and not re.fullmatch("[A-Za-z]", letter):
        raise ValueError("请输入一个英文字母。")
    if letter:
        src, n = re.subn(r"(?m)^(\s*addi\s+x10,\s*x0,\s*)'[A-Za-z]'",
                         lambda m: m[1] + repr(letter), src, count=1)
        if not n:
            raise ValueError("要按文件里的原始指令运行，请直接按回车。")
    if ram:
        src, n = re.subn(r"(?m)^(\s*lui\s+x15,\s*)0x10000\b", r"\g<1>0x80001", src, count=1)
        if not n:
            raise ValueError("请检查 send.S 中 x15 的地址。")
    OUT.mkdir(exist_ok=True)
    stem = "ram" if ram else "uart"
    asm = stem + ".S"
    (OUT / asm).write_text(src, "utf8")
    image = assemble(stem, asm)
    if interactive:
        print("\n本次执行的汇编指令")
        print("\n".join(line for line in src.splitlines() if line.startswith("    ")
                        and not line.lstrip().startswith(".")))
        print("\nMiniRV 串口输出 → ", end="", flush=True)
    data = simulate(stem, image, interactive)
    if interactive:
        print("\n串口实际收到", len(data), "字节。", end="")
        if data:
            print("十六进制为", " ".join(f"0x{b:02X}" for b in data))
        else:
            print("这次写入的是普通内存。" if ram else "")
        print(f"波形文件 out/{stem}.vcd")
    return data


def wave(kind, *, sample=False, prepared=False):
    view = "sum" if kind == "blank" else kind
    if sample:
        vcd = LAB / "samples" / (view + ".vcd")
    else:
        if not prepared:
            if view == "sum":
                simulate_sum()
            else:
                compile_and_send(ram=view == "ram")
        vcd = OUT / (view + ".vcd")
    if not vcd.is_file():
        raise FileNotFoundError(vcd)
    gtk = os.getenv("GTKWAVE") or shutil.which("gtkwave")
    if not gtk:
        raise FileNotFoundError(f"请设置 GTKWAVE 指向 GTKWave 可执行文件，或手动打开 {vcd}")
    OUT.mkdir(exist_ok=True)
    cmd = [gtk, "-r", HERE / "gtkwaverc"]
    if kind != "blank":
        cmd += ["-S", HERE / (view + ".tcl")]
    cmd.append(vcd)
    env = os.environ.copy()
    env["PATH"] = str(Path(gtk).parent) + os.pathsep + env.get("PATH", "")
    with (OUT / (kind + "-gtk.log")).open("wb") as log:
        p = sp.Popen(cmd, cwd=OUT, env=env, stdin=sp.DEVNULL, stdout=log,
                     stderr=sp.STDOUT, creationflags=HIDDEN)
    time.sleep(.65)
    if p.poll() is not None and p.returncode:
        raise RuntimeError(f"GTKWave 启动失败，请查看 out/{kind}-gtk.log")
    return p.pid


def prompt():
    print("MiniRV 单字节串口实验")
    print("直接按回车运行 send.S，或输入一个英文字母。")
    while True:
        letter = input("\n发送 > ").strip()
        if letter and not re.fullmatch("[A-Za-z]", letter):
            print("请只输入一个英文字母。")
            continue
        compile_and_send(letter, interactive=True)
        while True:
            op = input("\n回车看串口波形，1 换字母，2 对比普通内存，Q 退出 > ").strip().lower()
            if op == "q":
                return
            if op == "1":
                break
            if op == "2":
                compile_and_send(letter, ram=True, interactive=True)
                if input("回车查看内存波形，或输入 1 再次发送 > ").strip() == "1":
                    break
                wave("ram", prepared=True)
            if not op:
                wave("uart", prepared=True)
                return


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("mode", nargs="?", default="send", choices=("sum", "blank", "send", "uart", "ram", "check"))
    cli.add_argument("letter", nargs="?", help="send 模式可指定一个英文字母")
    cli.add_argument("--sample", action="store_true", help="仅查看已保存的波形")
    args = cli.parse_args()
    if args.letter and args.mode != "send":
        cli.error("只有 send 支持 letter")
    if args.sample and args.mode in ("send", "check"):
        cli.error("只有 sum、blank、uart、ram 支持 --sample")
    if args.mode == "check":
        if simulate_sum() or compile_and_send("O") != b"O" or compile_and_send("O", ram=True):
            raise RuntimeError("求和、串口或普通内存对照结果异常。")
        print("PASS   sum=55   UART=O (0x4F)   RAM: 0 UART bytes")
    elif args.mode == "send":
        if args.letter:
            compile_and_send(args.letter, interactive=True)
        else:
            prompt()
    else:
        print("GTKWave PID", wave(args.mode, sample=args.sample))


if __name__ == "__main__":
    try:
        main()
    except (OSError, RuntimeError, ValueError) as ex:
        print("未能完成实验：", ex, file=sys.stderr)
        sys.exit(1)
