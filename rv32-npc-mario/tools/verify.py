"""Verify the same RTL executable used by the interactive demo."""

import argparse
import concurrent.futures
import hashlib
import json
import struct
import sys
import subprocess
from pathlib import Path

from build import BIN, BUILD, GUEST, ROOT, WINDOWS, compile_flags, compile_object, gcc_tool, link, make_runtime, run, upstream
from frames import RGB_HEIGHT, RGB_WIDTH, iter_frames, iter_rgb_frames

TESTS = ROOT / "tests"
IMAGES = TESTS / "images"
UPSTREAM_TESTS = """
add-longlong add bit bubble-sort crc32 div dummy fact fib goldbach hello-str if-else
leap-year load-store matrix-mul max mersenne min3 mov-c movsx mul-longlong narcissistic
pascal prime quick-sort recursion select-sort shift string sub-longlong sum switch
to-lower-case unalign wanshu wrong
""".split()
TRAPS = {
    "illegal": ([0xffffffff], 2, False),
    "bad-fetch": ([0x00000067], 1, False),  # jalr x0, 0(x0), then fetch from address 0
    "bad-load": ([0x00002503], 5, False),
    "bad-store": ([0x00002023], 7, False),
    "unaligned-load": ([0x800002b7, 0x0012a503], 4, False),
    "unaligned-store": ([0x800002b7, 0x0002a0a3], 6, False),
    "unaligned-jump": ([0x0020006f], 0, False),
    "ecall": ([0x00000073], 11, False),
    "mini-reject-x16": ([0x00000813], 2, True),
    "mini-reject-sub": ([0x40000533], 2, True),
}


def build_tests():
    AM = upstream("am")
    kernels = upstream("am-kernels") / "tests/cpu-tests"
    out = BUILD / "tests"
    out.mkdir(parents=True, exist_ok=True)
    IMAGES.mkdir(exist_ok=True)
    runtime = make_runtime(AM, out / "runtime")

    def compile_am_test(entry):
        name, source = entry
        obj = out / f"{name}.o"
        elf = out / f"{name}.elf"
        flags = [*compile_flags(AM), "-I", kernels / "include", "-std=gnu11"]
        compile_object(source, obj, flags, log=out / f"{name}.log")
        link([*runtime, obj], elf, IMAGES / f"{name}.bin")

    sources = [(f"cpu-{name}", kernels / "tests" / f"{name}.c") for name in UPSTREAM_TESTS]
    sources.append(("io", TESTS / "io.c"))
    with concurrent.futures.ThreadPoolExecutor(max_workers=5) as executor:
        list(executor.map(compile_am_test, sources))

    build_local_tests()


def build_local_tests():
    """Build the local assembly and trap cases without any network or AM files."""
    out = BUILD / "tests"
    out.mkdir(parents=True, exist_ok=True)
    IMAGES.mkdir(exist_ok=True)
    for name, arch, abi in (("rv32im", "rv32im", "ilp32"), ("minirv", "rv32e", "ilp32e")):
        elf = out / f"{name}.elf"
        run([gcc_tool("gcc"), f"-march={arch}", f"-mabi={abi}", "-nostdlib", "-mno-relax",
             "-T", GUEST / "link.ld", TESTS / f"{name}.S", "-o", elf])
        run([gcc_tool("objcopy"), "-O", "binary", elf, IMAGES / f"{name}.bin"])

    for name, (words, _, _) in TRAPS.items():
        (IMAGES / f"{name}.bin").write_bytes(struct.pack(f"<{len(words)}I", *words))

    # A branch with an odd halfword target does not trap when the condition is false.
    (IMAGES / "untaken-branch.bin").write_bytes(struct.pack("<II", 0x00001163, 0x00100073))


def simulate(image, out, tag, *args, timeout=120):
    binary = "npc-mini" if "--mini" in args else "npc"
    npc = BIN / (binary + (".exe" if WINDOWS else ""))
    stats_path = out / f"{tag}.json"
    command = [npc, "--image", image, "--quiet", "--stats", stats_path, *args]
    if stats_path.exists():
        stats_path.unlink()
    result = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=timeout)
    if not stats_path.is_file():
        raise RuntimeError(f"No stats for {tag}: {result.stderr.strip()}")
    return result.returncode, json.loads(stats_path.read_text()), result.stderr.strip()


def check_cpu(out, *, smoke=False):
    cases = [(f"cpu-{name}", 3, int(name == "wrong"), False) for name in UPSTREAM_TESTS]
    cases.extend([(name, 3, 0, name == "minirv") for name in ("rv32im", "minirv", "io", "untaken-branch")])
    cases.extend((name, cause, 0, mini) for name, (_, cause, mini) in TRAPS.items())
    if smoke:
        cases = [case for case in cases if case[0] != "io" and not case[0].startswith("cpu-")]
    io_log = out / "io.serial"
    results = []
    failures = []
    for name, cause, exit_status, mini in cases:
        opts = ["--mini"] if mini else []
        if name == "io":
            opts += ["--uart-log", io_log, "--cycles-per-us", "1"]
        if name == "minirv":
            opts += ["--vcd", out / "minirv.vcd", "--trace-cycles", "64"]
        code, data, summary = simulate(IMAGES / f"{name}.bin", out, name, "--cycles", "10000000", *opts)
        expected_code = int(cause != 3 or exit_status != 0)
        if (code != expected_code or data["cause"] != cause or data["dedicated_minirv"] != mini or
                (cause == 3 and data["a0"] != exit_status)):
            failures.append(name)
            print(f"FAIL {name}: {summary}")
        else:
            print(f"PASS {name} ({data['retired']} retired)")
        results.append({"case": name, "expected_cause": cause, "expected_a0": exit_status if cause == 3 else None,
                        **data})
    expected_serial = b"NPC UART + timer OK (055)\n"
    if not smoke and (io_log.read_bytes() != expected_serial or
                      next(r["clock_reads"] for r in results if r["case"] == "io") < 6):
        failures.append("UART/timer")
    if failures:
        raise AssertionError("Mismatched CPU cases: " + ", ".join(failures))
    return results


def check_course(out):
    """Execute AM test programs lowered by the course's MiniRV assembler macros."""
    counters = []
    uart = out / "mini-am-io.serial"
    failures = []
    for workload in [*UPSTREAM_TESTS, "io"]:
        name = "mini-am-" + workload
        options = ["--uart-log", uart, "--cycles-per-us", "1"] if workload == "io" else []
        result, data, summary = simulate(IMAGES / f"{name}.bin", out, name, "--mini",
                                         "--cycles", "100000000", *options)
        expected = int(workload == "wrong")
        if (result != expected or not data["dedicated_minirv"] or data["cause"] != 3 or
                data["a0"] != expected):
            failures.append(workload)
            print(f"FAIL dedicated MiniRV {workload}: {summary}", flush=True)
        else:
            print(f"PASS dedicated MiniRV {workload} ({data['retired']} retired)", flush=True)
        counters.append({"case": workload, "expected_a0": expected, **data})
    if (uart.read_bytes() != b"NPC UART + timer OK (055)\n" or counters[-1]["clock_reads"] < 6):
        failures.append("MiniRV UART/timer")
    if failures:
        raise AssertionError("MiniRV course cases that differed: " + ", ".join(failures))
    return counters


def check_game(out):
    count = 285
    start = "48 i down\n48 i up\n"
    scripts = {
        "idle": start,
        "move": start + "222 d down\n275 d up\n",
        "jump": start + "222 d down\n240 j down\n240 j up\n275 d up\n",
    }

    def replay(item):
        name, script = item
        keys = out / f"game-{name}.keys"
        uart = out / f"game-{name}.serial"
        keys.write_text(script, encoding="ascii")
        code, stats, summary = simulate(BIN / "fceux-rv32im.bin", out, f"game-{name}",
                                        "--rom", BIN / "mario.nes", "--frames", str(count),
                                        "--cycles", "700000000", "--cycles-per-us", "8",
                                        "--keys", keys, "--uart-log", uart)
        with uart.open("rb") as stream:
            frames = list(iter_frames(stream))
        expected_keys = len(script.splitlines())
        if (code != 0 or stats["frames"] != count or len(frames) != count or
                stats["key_events"] != expected_keys or not stats["clock_reads"]):
            raise AssertionError(f"Incomplete {name} replay: {summary}")
        print(f"PASS Mario {name}: {len(frames)} UART frames, {expected_keys} key events", flush=True)
        return name, (frames, stats)

    with concurrent.futures.ThreadPoolExecutor(max_workers=3) as executor:
        results = dict(executor.map(replay, scripts.items()))
    idle, move, jump = [results[name][0] for name in scripts]
    if idle[:222] != move[:222] or move[:240] != jump[:240]:
        raise AssertionError("Replays diverged before the changed controller input")
    move_frame = next((i + 1 for i in range(222, 240) if idle[i] != move[i]), None)
    jump_frame = next((i + 1 for i in range(240, 275) if move[i] != jump[i]), None)
    if not move_frame or not jump_frame:
        raise AssertionError(f"Controller did not change the stage as expected (move={move_frame}, jump={jump_frame})")
    print(f"PASS first UART frame changed by right: {move_frame}, by jump: {jump_frame}")
    return {"replays": {name: stats for name, (_, stats) in results.items()},
            "first_changed_by_right": move_frame, "first_changed_by_jump": jump_frame,
            "title_frame_sha256": hashlib.sha256(jump[47]).hexdigest(),
            "play_frame_sha256": hashlib.sha256(jump[jump_frame - 1]).hexdigest()}


def check_graphics(out):
    count = 72
    tap_at = 48
    npc = BIN / ("npc.exe" if WINDOWS else "npc")
    keys = out / "color-tap.keys"
    keys.write_text(f"{tap_at} i down\n{tap_at} i up\n", encoding="ascii")

    def capture(name, key_script):
        report_path = out / f"color-{name}.json"
        command = [npc, "--image", BIN / "fceux-rv32im.bin", "--rom", BIN / "mario.nes",
                   "--video", "-", "--frames", str(count), "--cycles", "250000000",
                   "--cycles-per-us", "8", "--stats", report_path]
        if key_script:
            command += ["--keys", key_script]
        digests = []
        palette_count = 0
        with subprocess.Popen(command, cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.PIPE) as process:
            for frame in iter_rgb_frames(process.stdout):
                digests.append(hashlib.sha256(frame).hexdigest())
                if len(digests) == tap_at:
                    palette_count = len(set(zip(frame[::3], frame[1::3], frame[2::3])))
            summary = process.stderr.read().decode(errors="replace")
            if process.wait() != 0:
                raise AssertionError(f"RGB output failed: {summary}")
        data = json.loads(report_path.read_text())
        if (len(digests) != count or data["video_frames"] != count or palette_count < 4 or
                data["pixel_writes"] != count * RGB_WIDTH * RGB_HEIGHT):
            raise AssertionError(f"Incomplete color frames: {summary}")
        return digests, palette_count, data

    with concurrent.futures.ThreadPoolExecutor(max_workers=2) as executor:
        idle_future = executor.submit(capture, "idle", None)
        tap_future = executor.submit(capture, "tap", keys)
        idle, _, _ = idle_future.result()
        tap, title_colors, stats = tap_future.result()
    if tap[:tap_at] != idle[:tap_at] or tap[tap_at:] == idle[tap_at:] or stats["key_events"] != 2:
        raise AssertionError("A short Start tap did not change the RGB output")
    changed = next(i + 1 for i in range(tap_at, count) if tap[i] != idle[i])
    print(f"PASS RGB {RGB_WIDTH}x{RGB_HEIGHT}: short Start tap, first changed frame {changed}", flush=True)
    return {"width": RGB_WIDTH, "height": RGB_HEIGHT, "title_colors": title_colors,
            "first_changed_by_short_start": changed, **stats}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--smoke", action="store_true", help="Build and run the 13 local checks offline")
    parser.add_argument("--rebuild", action="store_true", help="Recompile test images with GCC")
    parser.add_argument("--course", action="store_true", help="Run the lowered AM programs on the standalone MiniRV core")
    parser.add_argument("--game", action="store_true", help="Also replay the full Mario controller tests")
    parser.add_argument("--graphics", action="store_true", help="Verify color output and a short Start tap")
    parser.add_argument("--out", type=Path, default=BUILD / "verify")
    args = parser.parse_args()
    if args.smoke:
        if args.course or args.game or args.graphics or args.rebuild:
            parser.error("--smoke is a standalone check")
        build_local_tests()
    elif args.rebuild:
        build_tests()
        if args.course:
            run([sys.executable, ROOT / "tools/build_minirv.py"])
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    cpu = check_cpu(out, smoke=args.smoke)
    report = {"passed_cpu_cases": len(cpu), "cpu": cpu}
    if args.course:
        minirv = check_course(out)
        report["minirv_course"] = {"passed": len(minirv), "cases": minirv}
    if args.game:
        report["mario"] = check_game(out)
    if args.graphics:
        report["graphics"] = check_graphics(out)
    (out / "result.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"Passed {len(cpu)} RTL checks. Results: {out / 'result.json'}")


if __name__ == "__main__":
    main()
