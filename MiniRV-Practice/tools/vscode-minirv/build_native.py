"""Build the optional Windows x64 VS Code binding against the course RTL objects."""
import os
from pathlib import Path
import subprocess
import tempfile

EXT = Path(__file__).resolve().parent
CORE = Path(os.environ.get("MINIRV_ROOT", EXT.parents[2] / "rv32-npc-mario")).resolve()
BUILD = CORE / "build"
VMINI = BUILD / "vmini"
MSYS = Path(os.getenv("NPC_MSYS2", "C:/msys64")) / "ucrt64"
CXX = os.getenv("CXX", str(MSYS / "bin/g++.exe"))


def verilator_include():
    candidates = [BUILD / "host/ucrt64/share/verilator", MSYS / "share/verilator"]
    if os.getenv("VERILATOR_ROOT"):
        candidates.insert(0, Path(os.environ["VERILATOR_ROOT"]))
    for root in candidates:
        if (root / "include/verilated.h").is_file():
            return root / "include"
    raise FileNotFoundError("Set VERILATOR_ROOT to the host Verilator share/verilator directory.")


def simulation_loop():
    # The VS Code process owns SIGINT, stdin and stderr. Reuse the same CPU
    # loop without the executable entry point, signal hook or log printer.
    source = (CORE / "sim/main.cpp").read_text(encoding="utf-8")
    entry = "\n#ifdef _WIN32\nint wmain("
    hook = "std::signal(SIGINT, interrupt);"
    log = '    std::fprintf(stderr, "NPC %s'
    stats = "    write_stats(opts, board.counters"
    if any(source.count(anchor) != 1 for anchor in (entry, hook, log, stats)):
        raise ValueError("The expected simulation loop changed. Review sim/main.cpp before rebuilding.")
    source = source[:source.index(entry)].replace(hook, "interrupted = 0;")
    return source[:source.index(log)] + source[source.index(stats):]


def main():
    if os.name != "nt":
        raise SystemExit("The native VS Code binding targets Windows. Use tools/practice.py on other systems.")
    if not (VMINI / "Vminirv_core.h").is_file():
        raise FileNotFoundError("Build the host first: python tools/build.py host in rv32-npc-mario.")
    inc = verilator_include()
    model = VMINI / "Vminirv_core__ALL.o"
    if not model.is_file():
        model = VMINI / "Vminirv_core__ALL.a"
    objects = [VMINI / "board.o", model, VMINI / "verilated.o", VMINI / "verilated_threads.o",
               VMINI / "verilated_save.o", VMINI / "verilated_vcd_c.o"]
    for file in objects:
        if not file.is_file():
            raise FileNotFoundError(file)
    env = os.environ.copy()
    env["PATH"] = str(MSYS / "bin") + os.pathsep + env["PATH"]
    with tempfile.TemporaryDirectory() as tmp:
        (Path(tmp) / "course_loop.inc").write_text(simulation_loop(), encoding="utf-8")
        args = [CXX, "-std=c++17", "-shared", "-static", "-O2", "-flto=4",
                "-DVL_TIME_CONTEXT", "-DNPC_MINI_CORE", "-DVM_TRACE=1", "-DVM_TRACE_VCD=1",
                "-DVM_COVERAGE=0", "-DVM_SC=0", "-DVM_TIMING=0", "-I", CORE / "sim",
                "-I", VMINI, "-I", inc, "-I", inc / "vltstd", "-I", tmp, EXT / "bridge.cpp",
                *objects, "-o", EXT / "minirv.node"]
        subprocess.run(args, cwd=tmp, env=env, check=True)


if __name__ == "__main__":
    main()
