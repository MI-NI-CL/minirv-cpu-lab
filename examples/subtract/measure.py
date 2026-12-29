"""Measure the same subtraction in two RTL cores, with a constant control."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys

HERE = Path(__file__).resolve().parent
CORE = Path(os.environ.get("MINIRV_ROOT", HERE.parents[1] / "rv32-npc-mario")).resolve()
OUT = HERE / "out"
TABLES = CORE / "build/mini-guest/lowering"
sys.path.insert(0, str(CORE / "tools"))
from build import gcc_tool  # share the RISC-V toolchain selection with the CPU build


def run(*args):
    return subprocess.run(args, cwd=OUT, check=True, stdout=subprocess.PIPE).stdout


def measure(tag, core, arch, abi):
    elf, image, stats = (tag + ext for ext in (".elf", ".bin", ".json"))
    cpu = CORE / "bin" / (core + (".exe" if os.name == "nt" else ""))
    run(gcc_tool("gcc"), "-D" + tag, "-I", TABLES, "-march=" + arch, "-mabi=" + abi,
        "-mno-relax", "-nostdlib", "-T", CORE / "guest/link.ld", "-o", elf, HERE / "calc.S")
    run(gcc_tool("objcopy"), "-O", "binary", elf, image)
    listing = run(gcc_tool("objdump"), "-d", "-M", "no-aliases,numeric", elf)
    (OUT / (tag + ".asm")).write_bytes(listing)
    symbols = run(gcc_tool("nm"), elf).decode("utf-8", "replace")
    labels = {fields[2]: int(fields[0], 16) for line in symbols.splitlines()
              if len(fields := line.split()) == 3 and fields[2] in ("before_sub", "after_sub")}
    words = (labels["after_sub"] - labels["before_sub"]) // 4
    run(cpu, "--image", image, "--vcd", tag + ".vcd", "--trace-cycles", "64",
        "--cycles", "64", "--stats", stats)
    r = json.loads((OUT / stats).read_text(encoding="utf-8"))
    # Three setup instructions + the final comparison and EBREAK are outside the span.
    elapsed = r["cycles"] - 5
    if (r["a0"] != 0 or r["reason"] != "ebreak" or elapsed != words
            or r["dedicated_minirv"] != (core == "npc-mini")):
        raise RuntimeError(f"{tag}: unexpected result, see {stats}")
    print(f"{tag:8} instructions={words:2}  cycles={elapsed:2}  55 - 10 = 45")


if __name__ == "__main__":
    if not (TABLES / "lut.bin").is_file():
        sys.exit("Run tools/build.py host and tools/verify.py --rebuild --course in rv32-npc-mario first.")
    OUT.mkdir(exist_ok=True)
    shutil.copyfile(TABLES / "lut.bin", OUT / "lut.bin")
    measure("COURSE", "npc-mini", "rv32e", "ilp32e")
    measure("HARDWARE", "npc", "rv32im", "ilp32")
    measure("CONST", "npc-mini", "rv32e", "ilp32e")
