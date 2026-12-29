"""Capture World 1-1 from a cold RTL run and verify that it resumes live."""

import hashlib
import json
import subprocess
import time

from build import BIN, BUILD, ROOT, WINDOWS
from frames import iter_frames

STAGE_FRAME = 224
START_AT = 48
OUT = BUILD / "quick-start-uart"


def run_uart(name, frames, *options):
    executable = BIN / ("npc.exe" if WINDOWS else "npc")
    stats_file = OUT / f"{name}.json"
    command = [executable, "--image", BIN / "fceux-rv32im.bin", "--rom", BIN / "mario.nes",
               "--frames", str(frames), "--cycles", "900000000",
               "--cycles-per-us", "8", "--stats", stats_file, *options]
    digests, first, last = [], None, None
    start = time.perf_counter()
    with subprocess.Popen(command, cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.PIPE) as process:
        for frame in iter_frames(process.stdout):
            if first is None:
                first = round(time.perf_counter() - start, 3)
            digests.append(hashlib.sha256(frame).hexdigest())
            last = frame
        status = process.stderr.read().decode(errors="replace").strip()
        if process.wait() != 0 or len(digests) != frames:
            raise RuntimeError(f"{name} failed: {status}")
    return digests, last, first, json.loads(stats_file.read_text())


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    start_keys = OUT / "start.keys"
    start_keys.write_text(f"{START_AT} i down\n{START_AT} i up\n", encoding="ascii")
    checkpoint = OUT / "world-1-1-uart.npcs"
    _, stage, _, cold = run_uart("cold", STAGE_FRAME, "--keys", start_keys, "--save-state", checkpoint)
    if not stage or cold["pixel_writes"] or cold["video_frames"] or len(stage.splitlines()) != 60 or stage.count(b"#") < 40 or cold["key_events"] != 2:
        raise RuntimeError("Cold run did not reach the expected level")

    input_keys = OUT / "movement.keys"
    input_keys.write_text("2 d down\n10 j down\n10 j up\n17 d up\n", encoding="ascii")
    idle, _, latency, resume = run_uart("resume-idle", 24, "--resume", checkpoint)
    movement, _, _, controlled = run_uart("resume-controls", 24, "--resume", checkpoint, "--keys", input_keys)
    if idle[:2] != movement[:2] or idle[2:] == movement[2:] or controlled["key_events"] != 4:
        raise RuntimeError("Resumed level did not respond to movement and jump")

    first_difference = next(n for n, (a, b) in enumerate(zip(idle, movement), 1) if a != b)
    checkpoint.replace(BIN / "world-1-1-uart.npcs")
    (OUT / "result.json").write_text(json.dumps({
        "checkpoint_frame": STAGE_FRAME, "first_resumed_frame_seconds": latency,
        "first_input_difference_frame": first_difference,
        "cold": cold, "resume": resume, "controlled_resume": controlled,
    }, indent=2) + "\n", encoding="utf-8")
    print(f"World 1-1 checkpoint: first live frame in {latency}s; movement changed frame {first_difference}")


if __name__ == "__main__":
    main()
