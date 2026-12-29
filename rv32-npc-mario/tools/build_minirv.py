"""Build AM tests for the course's eight-instruction MiniRV target."""

import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import json
import os
import re
import shutil
import subprocess
from pathlib import Path

from build import BIN, BUILD, GUEST, ROOT, gcc_tool, replace_once, run, upstream

TEST_OUT = ROOT / "tests/images"
OUT = BUILD / "mini-guest"
ARCH = ["-march=rv32e_zicsr", "-mabi=ilp32e", "-mstrict-align", "-mno-relax",
        "-mno-explicit-relocs", "-msmall-data-limit=0"]
SYMBOL = r"([A-Za-z_.$][\w.$]*(?:\s*[-+]\s*[\w.$]+)?)"
LOAD = re.compile(rf"(?m)^\s*(lw|lb|lbu|lh|lhu)\s+(\w+),\s*{SYMBOL}[ \t]*$")
STORE = re.compile(rf"(?m)^\s*(sw|sb|sh)\s+(\w+),\s*{SYMBOL},\s*(\w+)[ \t]*$")
ENCODINGS = {"add", "addi", "lui", "lw", "lbu", "sw", "sb", "jalr", "ebreak"}
INSTRUCTION = re.compile(r"^\s*[0-9a-f]+:\s+([0-9a-f]{8})\s+(\S+)", re.MULTILINE)


def prepare_lut(am):
    staged = OUT / "lowering"
    staged.mkdir(parents=True, exist_ok=True)
    official = am / "tools/minirv"
    shutil.copy2(official / "inst-replace.h", staged / "inst-replace.h")
    source = (official / "gen-lut.c").read_text(encoding="utf-8").replace(
        'fopen(LUT_BIN, "w")', 'fopen(LUT_BIN, "wb")'
    )
    generator = staged / "gen-lut.c"
    generator.write_text(source, encoding="utf-8")
    binary = staged / "gen-lut.exe"
    host_gcc = shutil.which("gcc")
    if not host_gcc and os.name == "nt":
        native_bin = Path(os.environ.get("NPC_MSYS2", "C:/msys64")) / "ucrt64/bin"
        os.environ["PATH"] = str(native_bin) + os.pathsep + os.environ["PATH"]
        host_gcc = shutil.which("gcc")
    if not host_gcc:
        raise FileNotFoundError("A native gcc is needed to generate the course lookup tables")
    run([host_gcc, "-O2", generator, "-o", binary])
    subprocess.run([binary], cwd=staged, check=True)
    if (staged / "lut.bin").stat().st_size != 294912:
        raise RuntimeError("Unexpected size for the course lookup tables")
    return staged


class MiniCompiler:
    def __init__(self, am):
        self.am = am
        self.tables = prepare_lut(am)
        self.common = [
            *ARCH, "-O2", "-ffreestanding", "-fno-builtin", "-fno-pic", "-fno-strict-aliasing",
            "-fno-asynchronous-unwind-tables", "-fno-tree-loop-distribute-patterns",
            "-ffunction-sections", "-fdata-sections", "-DNPC_MINI_GUEST", "-D__PLATFORM_NPC__",
            "-I", GUEST, "-I", am / "am/include", "-I", am / "klib/include", '-DARCH_H="arch/riscv.h"',
        ]

    def compile(self, source, name, include=()):
        dest = OUT / "obj"
        dest.mkdir(exist_ok=True)
        asm = dest / f"{name}.S"
        obj = dest / f"{name}.o"
        flags = [*self.common, "-I", source.parent, *include]
        if source.suffix == ".S":
            code = source.read_text(encoding="utf-8")
        else:
            run([gcc_tool("gcc"), *flags, "-std=gnu11", "-S", source, "-o", asm])
            code = asm.read_text(encoding="utf-8")
        # Match the label-based load/store rewrites in AM's minirv-common.sh.
        code = LOAD.sub(r"\n\tla \2, \3\n\t\1 \2, 0(\2)", code)
        code = STORE.sub(r"\n\tla \4, \3\n\t\1 \2, 0(\4)", code)
        asm.write_text('#include "inst-replace.h"\n' + code, encoding="utf-8", newline="\n")
        lut = self.tables / "lut.bin"
        run([gcc_tool("gcc"), *flags, "-I", self.tables, f'-D_LUT_BIN_PATH="{lut.as_posix()}"',
             "-Wno-trigraphs", "-c", asm, "-o", obj])
        return obj

    def image(self, name, objects, image):
        elf = OUT / f"{name}.elf"
        run([gcc_tool("gcc"), *ARCH, "-nostdlib", "-Wl,--gc-sections,--no-relax",
             "-T", GUEST / "link.ld", "-o", elf, *objects])
        run([gcc_tool("objcopy"), "-O", "binary", elf, image])
        disassembly = run([gcc_tool("objdump"), "-d", "-M", "no-aliases", elf],
                          capture_output=True, text=True).stdout
        counts = Counter()
        for raw, op in INSTRUCTION.findall(disassembly):
            if op not in ENCODINGS:
                raise RuntimeError(f"{name} contains non-MiniRV instruction {raw} {op}")
            word = int(raw, 16)
            if (op in ("add", "addi", "lui", "lw", "lbu", "jalr") and word & (1 << 11) or
                    op in ("add", "addi", "lw", "lbu", "sw", "sb", "jalr") and word & (1 << 19) or
                    op in ("add", "sw", "sb") and word & (1 << 24)):
                raise RuntimeError(f"{name} uses a register outside x0-x15: {raw} {op}")
            counts[op] += 1
        if not counts:
            raise RuntimeError(f"No instructions found in {name}")
        print(f"{name}: audited {sum(counts.values()):,} instructions", flush=True)
        return dict(sorted(counts.items()))


def compile_runtime(compiler):
    libgcc = compiler.am / "am/src/riscv/npc/libgcc"
    sources = [GUEST / name for name in ("start.S", "am_platform.c", "mini_klib.c", "mini_int64.c")]
    sources += [libgcc / name for name in ("div.S", "muldi3.S", "ashldi3.c")]
    return [compiler.compile(source, source.stem) for source in sources]


def build_litenes(compiler, runtime, kernels):
    stage = OUT / "litenes-src"
    stage.mkdir(parents=True, exist_ok=True)
    paths = json.loads((ROOT / "tools/sources.lock.json").read_text(encoding="utf-8"))["litenes"]
    for path in paths:
        shutil.copy2(kernels / path, stage / Path(path).name)
    replace_once(stage / "main.c", "extern char rom_mario_nes[];", '#include "npc_board.h"')
    replace_once(stage / "main.c", "  fce_load_rom((void *)rom_mario_nes);",
                 "  if (fce_load_rom((char *)(NPC_CART_BASE + 4)) != 0) halt(1);")
    replace_once(stage / "fce.c", '#include <klib.h>', '#include <klib.h>\n#include "npc_board.h"')
    replace_once(stage / "fce.c", "  int xpad = (cfg.width  - SCR_W) / 2;", """  if (!cfg.present) {
    putstr("\\033[0;0H");
    for (int y = 0; y < SCR_H; y += 4) {
      for (int x = 0; x < SCR_W; x += 2) {
        uint32_t rgb = canvas[y * SCR_W + x];
        unsigned light = ((rgb >> 21) & 7) + ((rgb >> 13) & 7) + ((rgb >> 5) & 7);
        putch("o. *O0@#"[light >> 2]);
      }
      putch('\\n');
    }
    *(volatile uint32_t *)NPC_FRAME_SYNC = 1;
    for (int i = 0; i < SCR_W * SCR_H; ++i) canvas[i] = bgc;
    return;
  }
  int xpad = (cfg.width  - SCR_W) / 2;""")
    sources = sorted(stage / Path(path).name for path in paths if path.endswith(".c"))
    with ThreadPoolExecutor(max_workers=4) as pool:
        objects = list(pool.map(lambda source: compiler.compile(source, "litenes-" + source.stem), sources))
    return compiler.image("litenes-minirv", [*runtime, *objects], BIN / "litenes-minirv.bin")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", action="store_true", help="Also compile the course LiteNES workload")
    args = parser.parse_args()
    for path in (OUT, BIN, TEST_OUT):
        path.mkdir(parents=True, exist_ok=True)
    compiler = MiniCompiler(upstream("am"))
    kernels = upstream("am-kernels")
    runtime = compile_runtime(compiler)
    tests = kernels / "tests/cpu-tests"
    sources = sorted(tests.glob("tests/*.c")) + [ROOT / "tests/io.c"]

    def build_case(source):
        name = "mini-am-" + source.stem
        obj = compiler.compile(source, name, ["-I", tests / "include"])
        return source.stem, compiler.image(name, [*runtime, obj], TEST_OUT / f"{name}.bin")

    with ThreadPoolExecutor(max_workers=5) as pool:
        audit = dict(pool.map(build_case, sources))
    if args.game:
        audit["litenes"] = build_litenes(compiler, runtime, upstream("litenes"))
    (OUT / "instruction-audit.json").write_text(json.dumps(audit, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
