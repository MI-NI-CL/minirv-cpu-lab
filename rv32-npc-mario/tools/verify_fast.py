"""Compare the playable interpreter with RTL using the same guest and checkpoint."""

import argparse
import hashlib
import json
import subprocess
import time
from pathlib import Path

from build import BIN, BUILD, ROOT, WINDOWS
from frames import iter_frames
from io import BytesIO
from verify import IMAGES, TRAPS, UPSTREAM_TESTS

STATE_FIELDS = ("reason", "pc", "instruction", "a0", "cause", "cycles", "retired",
                "uart_bytes", "clock_reads", "key_events", "pixel_writes", "frames")
EXE = ".exe" if WINDOWS else ""
EXECUTORS = {"rtl": BIN / f"npc{EXE}", "interpreter": BIN / f"npc-fast{EXE}"}


def execute(backend, case, directory, args, *, capture=True):
    path = directory / f"{backend}-{case}.json"
    path.unlink(missing_ok=True)
    start = time.perf_counter()
    proc = subprocess.run([EXECUTORS[backend], "--stats", path, *args], cwd=ROOT,
                          stdout=subprocess.PIPE if capture else subprocess.DEVNULL,
                          stderr=subprocess.PIPE, timeout=45)
    elapsed = time.perf_counter() - start
    if proc.returncode not in (0, 1) or not path.is_file():
        raise RuntimeError(f"{backend} {case}: {proc.stderr.decode(errors='replace')}")
    return proc, json.loads(path.read_text(encoding="utf-8")), elapsed


def state(data):
    return tuple(data[key] for key in STATE_FIELDS)


def compare_programs(directory):
    cases = [f"cpu-{name}" for name in UPSTREAM_TESTS]
    cases += ["rv32im", "io", "untaken-branch"]
    cases += [name for name, (_, _, mini) in TRAPS.items() if not mini]
    for case in cases:
        results = []
        for backend in EXECUTORS:
            args = ["--image", IMAGES / f"{case}.bin", "--cycles", "10000000", "--cycles-per-us", "1"]
            proc, data, _ = execute(backend, case, directory, args)
            results.append((proc.returncode, proc.stdout, state(data)))
        if results[0] != results[1]:
            raise AssertionError(f"RV32IM mismatch in {case}: {results}")
    return cases


def game_args(count):
    return ["--image", BIN / "fceux-rv32im.bin", "--rom", BIN / "mario.nes",
            "--resume", BIN / "world-1-1-uart.npcs", "--frames", str(count),
            "--cycles", "1000000000"]


def compare_game(directory):
    keys = directory / "replay.keys"
    keys.write_text("2 d down\n10 j down\n13 j up\n23 d up\n", encoding="ascii")
    count = 70
    args = [*game_args(count), "--cycles-per-us", "8", "--keys", keys]
    rendered = {}
    for backend in EXECUTORS:
        proc, data, _ = execute(backend, "replay", directory, args)
        if (proc.returncode != 0 or sum(1 for _ in iter_frames(BytesIO(proc.stdout))) != count
                or data["pixel_writes"] or data["video_frames"] or data["uart_bytes"] != len(proc.stdout)
                or data["key_events"] != 4):
            raise AssertionError(f"Incomplete {backend} replay: {data}")
        rendered[backend] = (proc.stdout, state(data))
    renders, registers = rendered["rtl"]
    if rendered["interpreter"] != (renders, registers):
        raise AssertionError("UART output or retired state differs from RTL")
    return {"frames": count, "key_events": 4, "uart_sha256": hashlib.sha256(renders).hexdigest()}


def measure_speed(directory):
    results = {}
    for backend in EXECUTORS:
        proc, data, seconds = execute(backend, "speed", directory, game_args(120), capture=False)
        if proc.returncode != 0 or data["frames"] != 120 or data["video_frames"] or data["pixel_writes"]:
            raise AssertionError(f"Incomplete {backend} benchmark: {data}")
        results[backend] = {"frames": data["frames"], "seconds": seconds,
                            "frames_per_second": data["frames"] / seconds,
                            "retired": data["retired"]}
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--programs-only", action="store_true", help="Only compare the 47 programs, no ROM required")
    parser.add_argument("--out", type=Path, default=BUILD / "verify-fast-uart")
    args = parser.parse_args()
    directory = args.out.resolve()
    directory.mkdir(parents=True, exist_ok=True)
    cases = compare_programs(directory)
    print(f"PASS {len(cases)} RV32IM program comparisons", flush=True)
    if args.programs_only:
        return
    replay = compare_game(directory)
    print(f"PASS {replay['frames']} matching UART frames and {replay['key_events']} key events", flush=True)
    speed = measure_speed(directory)
    print(" / ".join(f"{name}: {data['frames_per_second']:.1f} FPS" for name, data in speed.items()), flush=True)
    report = {"rv32im_cases": len(cases), "programs": cases, "replay": replay, "speed": speed}
    (directory / "result.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
