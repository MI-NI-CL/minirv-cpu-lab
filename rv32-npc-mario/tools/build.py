"""Build the RTL simulator and the freestanding RV32IM FCEUX-AM image."""

import argparse
import concurrent.futures
import os
import hashlib
import json
import urllib.request
import shutil
import subprocess
import sys
import textwrap
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"
BIN = ROOT / "bin"
GUEST = ROOT / "guest"
WINDOWS = os.name == "nt"
RTL = [
    f"rtl/rv32_{unit}.sv" for unit in ("pkg", "decode", "alu", "lsu", "regfile", "core")
]
MINI_RTL = ["rtl/rv32_regfile.sv", "rtl/minirv_core.sv"]
UPSTREAM = {
    "am": ("abstract-machine", "ics2026", "9bc0a93c52c928a6de970f39a507be94cfb63a9f"),
    "am-kernels": ("am-kernels", "ics2026", "9c433f7cf4b4e05d09543bf7e269b23502d1b2b6"),
    "fceux-am": ("fceux-am", "ics2021", "d5524ba624300869d6c793f01e6632e4dc3066ef"),
}
RV_FLAGS = ["-march=rv32im", "-mabi=ilp32", "-mstrict-align", "-msmall-data-limit=0"]


def run(arguments, **kwargs):
    return subprocess.run([str(arg) for arg in arguments], cwd=ROOT, check=True, **kwargs)


def course_files(name):
    """Fetch only the listed source files, never a complete ROM-containing tree."""
    lock = json.loads((ROOT / "tools/sources.lock.json").read_text(encoding="utf-8"))
    project = "am-kernels" if name == "litenes" else name
    repository, _, revision = UPSTREAM[project]
    dest = BUILD / project

    def checked_file(item):
        relative, expected = item
        path = dest / relative
        if path.is_file():
            data = path.read_bytes()
        else:
            url = f"https://raw.githubusercontent.com/NJU-ProjectN/{repository}/{revision}/{relative}"
            with urllib.request.urlopen(url, timeout=30) as response:
                data = response.read()
        data = data.replace(b"\r\n", b"\n")
        if hashlib.sha256(data).hexdigest() != expected:
            raise ValueError(f"Source mismatch: {path}. Check the pinned revision {revision}.")
        if not path.is_file():
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)

    with concurrent.futures.ThreadPoolExecutor(max_workers=5) as pool:
        list(pool.map(checked_file, lock[name].items()))
    return dest


def upstream(name):
    if name in ("am", "am-kernels", "litenes"):
        return course_files(name)
    repository, branch, revision = UPSTREAM[name]
    dest = BUILD / name
    url = f"https://github.com/NJU-ProjectN/{repository}.git"
    if not dest.exists():
        run(["git", "clone", "--depth", "1", "--branch", branch, url, dest])
    actual = run(["git", "-C", dest, "rev-parse", "HEAD"], capture_output=True, text=True).stdout.strip()
    if actual != revision:
        run(["git", "-C", dest, "fetch", "--depth", "1", url, revision])
        run(["git", "-C", dest, "checkout", "--detach", revision])
    return dest


def build_host(jobs, *, fast=False):
    env = os.environ.copy()
    link_flags = "-flto -static -municode" if WINDOWS else "-flto"
    verilator = env.get("VERILATOR", "verilator")
    msys = Path(env.get("NPC_MSYS2", "C:/msys64"))
    portable = BUILD / "host/ucrt64"
    if WINDOWS and (portable / "bin/verilator_bin.exe").is_file():
        verilator = str(portable / "bin/verilator_bin.exe")
        env["VERILATOR_ROOT"] = (portable / "share/verilator").as_posix()
        env["PATH"] = os.pathsep.join(map(str, [
            msys / "ucrt64/bin", msys / "usr/bin", BUILD / "host/make/usr/bin", env["PATH"]
        ]))
    env["PYTHON3"] = sys.executable.replace("\\", "/")
    if fast:
        cores = [("rv32_core", RTL, "vfast", "npc-fast", " -DNPC_FAST_CORE")]
    else:
        cores = [("rv32_core", RTL, "vobj", "npc", ""),
                 ("minirv_core", MINI_RTL, "vmini", "npc-mini", " -DNPC_MINI_CORE")]
    cpp = ["sim/main.cpp", "sim/board.cpp"] + (["sim/fast_rv32.cpp"] if fast else [])
    for top, source, obj_dir, name, define in cores:
        executable = name + (".exe" if WINDOWS else "")
        base = [verilator, "-Wall", "--timescale", "1ns/1ns", "--top-module", top]
        run([*base, "--lint-only", *source], env=env)
        run([*base, "--cc", "--exe", "--build", "--trace-vcd", "--trace-structs", "--savable",
             "-j", jobs, "--Mdir", f"build/{obj_dir}", "-o", executable,
             "-CFLAGS", f"-std=c++17 -DVL_TIME_CONTEXT -flto{define}",
             "-LDFLAGS", link_flags, "-MAKEFLAGS", "OPT_FAST=-O3 OPT_SLOW=-O3 OPT_GLOBAL=-O3",
             *source, *cpp], env=env)
        shutil.copy2(BUILD / obj_dir / executable, BIN / executable)


def gcc_tool(tool):
    prefix = os.environ.get("RISCV_PREFIX")
    if prefix:
        return f"{prefix}{tool}"
    portable = BUILD / "xpack-riscv-none-elf-gcc-15.2.0-1/bin"
    executable = f"riscv-none-elf-{tool}{'.exe' if WINDOWS else ''}"
    if (portable / executable).is_file():
        return portable / executable
    for candidate in (f"riscv-none-elf-{tool}", f"riscv64-unknown-elf-{tool}"):
        if found := shutil.which(candidate):
            return found
    raise FileNotFoundError(f"RISC-V tool missing: {executable}. Set RISCV_PREFIX or run setup-windows.ps1.")


def compile_flags(am):
    return [
        *RV_FLAGS, "-O2", "-g", "-ffreestanding", "-fno-pic", "-fno-strict-aliasing",
        "-fno-asynchronous-unwind-tables", "-fno-unwind-tables", "-ffunction-sections",
        "-fdata-sections", "-I", GUEST, "-I", am / "am/include", "-I", am / "klib/include",
        '-DARCH_H="arch/riscv.h"', "-D__ISA_RISCV32__", "-D__PLATFORM_NPC__",
    ]


def compile_object(source, output, flags, log=None):
    output.parent.mkdir(parents=True, exist_ok=True)
    arguments = [gcc_tool("gcc"), *flags, "-c", source, "-o", output]
    if log is None:
        run(arguments)
        return
    with log.open("wb") as stream:
        try:
            run(arguments, stdout=stream, stderr=subprocess.STDOUT)
        except subprocess.CalledProcessError as error:
            raise RuntimeError(f"Compile failed for {source.name}\n{log.read_text(errors='replace')}") from error


def link(objects, elf, binary, linker=GUEST / "link.ld", libraries=(), flags=()):
    run([gcc_tool("gcc"), *RV_FLAGS, "-nostartfiles", "-specs=nosys.specs",
         *flags, "-Wl,--gc-sections", "-T", linker, "-o", elf, *objects, *libraries])
    run([gcc_tool("objcopy"), "-O", "binary", elf, binary])


def make_runtime(am, out):
    flags = [*compile_flags(am), "-std=gnu11"]
    objects = []
    for name in ("start.S", "am_platform.c", "newlib_syscalls.c"):
        source = GUEST / name
        output = out / (source.stem + ".o")
        compile_object(source, output, flags)
        objects.append(output)
    return objects


def replace_once(path, old, new):
    source = path.read_text(encoding="utf-8")
    if source.count(old) != 1:
        raise ValueError(f"Pinned upstream patch no longer matches {path}")
    path.write_text(source.replace(old, new), encoding="utf-8", newline="\n")


def build_guest(jobs):
    am = upstream("am")
    upstream_src = upstream("fceux-am") / "src"
    out = BUILD / "guest"
    stage = out / "fceux-src"
    shutil.copytree(upstream_src, stage, dirs_exist_ok=True)
    replace_once(stage / "config.h", "# define NR_FRAMESKIP 2", "# define NR_FRAMESKIP 0")
    replace_once(stage / "config.h", "# define FUNC_IDX_MAX16", "# define FUNC_IDX_MAX256")
    video_source = stage / "drivers/sdl/sdl-video.cpp"
    replace_once(video_source, '#include "sdl-video.h"',
                 '#include "sdl-video.h"\n#include "npc_board.h"')
    source = video_source.read_text(encoding="utf-8")
    before, modes = source.split("#ifdef HAS_GUI\n", 1)
    graphics, rest = modes.split("#else\n", 1)
    characters, after = rest.split("#endif\n", 1)
    graphics = graphics.replace("io_read(AM_GPU_CONFIG).width", "gpu.width").replace(
        "io_read(AM_GPU_CONFIG).height", "gpu.height"
    )
    video_source.write_text(
        before + "  const AM_GPU_CONFIG_T gpu = io_read(AM_GPU_CONFIG);\n  if (gpu.present) {\n" +
        textwrap.indent(graphics, "  ") + "  } else {\n" + textwrap.indent(characters, "  ") +
        "    *(volatile uint32_t *)NPC_FRAME_SYNC = 1;\n  }\n" + after,
        encoding="utf-8", newline="\n",
    )

    flags = [*compile_flags(am), "-O3", "-flto", "-DPSS_STYLE=1", "-DFRAMESKIP", "-D__NO_FILE_SYSTEM__"]
    cpp_flags = ["-std=gnu++17", "-fno-exceptions", "-fno-rtti", "-fno-threadsafe-statics",
                 "-fno-use-cxa-atexit", "-fpermissive"]
    objects = make_runtime(am, out / "runtime")
    units = sorted(source for source in stage.rglob("*") if source.suffix in {".cpp", ".c"})
    print(f"Compiling {len(units)} FCEUX-AM translation units with RV32IM GCC", flush=True)

    def build_unit(source):
        target = out / "obj" / source.relative_to(stage).with_suffix(source.suffix + ".o")
        lang_flags = cpp_flags if source.suffix == ".cpp" else ["-std=gnu11"]
        compile_object(source, target, [*flags, *lang_flags], target.with_suffix(".log"))
        return target

    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as executor:
        objects.extend(executor.map(build_unit, units))
    link(objects, out / "fceux-rv32im.elf", BIN / "fceux-rv32im.bin", libraries=["-lm"], flags=[f"-flto={jobs}"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", choices=("all", "host", "guest", "fast"), nargs="?", default="host")
    parser.add_argument("--jobs", type=int, default=min(os.cpu_count() or 2, 6))
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error("--jobs must be positive")
    for directory in (BUILD, BIN):
        directory.mkdir(exist_ok=True)
    if args.target in ("all", "host"):
        build_host(args.jobs)
    if args.target in ("all", "fast"):
        build_host(args.jobs, fast=True)
    if args.target in ("all", "guest"):
        build_guest(args.jobs)


if __name__ == "__main__":
    main()
