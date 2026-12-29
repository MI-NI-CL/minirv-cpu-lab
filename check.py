"""Offline checks of saved circuit measurements and RTL traces. Python 3.9+."""
import csv
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent
SAMPLES = ROOT / "MiniRV-Practice/samples"


def check(condition, message):
    if not condition:
        raise ValueError(message)


def edges(path):
    """Read rising edges in the small binary/scalar Verilator VCDs shipped here.

    The pre-edge value drives the write port. The post-edge value is the new
    register state. Keep codes, not just names: Verilator aliases some signals.
    """
    names, values = {}, {}
    time = None
    before = {}
    for line in [*path.read_text(encoding="ascii").splitlines(), "#end"]:
        line = line.strip()
        if line.startswith("$var "):
            _, _, _, symbol, name, *_ = line.split()
            names.setdefault(name, symbol)
        elif line.startswith("#"):
            current = {key: values.get(symbol) for key, symbol in names.items()}
            if before.get("clk") == 0 and current["clk"] == 1 and before["reset"] == 0:
                yield time, before, current
            before = current
            time = line[1:]
        elif line.startswith("b"):
            bits, symbol = line[1:].split()
            values[symbol] = int(bits, 2) if set(bits) <= {"0", "1"} else None
        elif line[:1] in ("0", "1", "x", "z"):
            values[line[1:]] = int(line[0]) if line[0] in "01" else None


def circuits():
    with (ROOT / "circuits/逐拍验证.csv").open(encoding="utf-8-sig", newline="") as f:
        rows = list(csv.DictReader(f))
    check(len(rows) == 53, "missing circuit samples")
    for i, r in enumerate(rows, 2):
        n = min(int(r["本轮上升沿数"]), 10)
        expected = n, n * (n + 1) // 2, int(n < 10), int(n == 10)
        check(tuple(int(r[k]) for k in ("NQ", "SQ", "RUN", "DONE")) == expected,
              f"circuit state mismatch on CSV line {i}")
    print(f"[OK] Logisim    {len(rows)} samples, N=10 holds S=55")


def labs():
    log = (ROOT / "nvboard-labs/evidence/rtl.txt").read_text(encoding="utf-8")
    totals = {}
    for lab, count in re.findall(r"\[PASS\] lab(\d+) .*?\((\d+) vectors\)", log):
        totals[lab] = totals.get(lab, 0) + int(count)
    check(totals == {"01": 1024, "02": 512, "03": 2048, "06": 12549, "07": 3515}
          and "[FAIL]" not in log, "check NVBoard RTL log")
    print(f"[OK] NVBoard    {len(totals)} labs, {sum(totals.values()):,} recorded vectors")


def cpu():
    data = json.loads((ROOT / "rv32-npc-mario/evidence/acceptance.json").read_text("utf-8"))
    cases = data["minirv_course"]["cases"]
    check(len({r["case"] for r in cases}) == len(cases) == 37, "missing MiniRV cases")
    for r in cases:
        check(r["dedicated_minirv"] and r["reason"] == "ebreak"
              and r["expected_a0"] == r["a0"] == int(r["case"] == "wrong"), r["case"])
    check(any(r["case"] == "io" and r["uart_bytes"] and r["clock_reads"] for r in cases),
          "missing UART/timer activity")
    print("[OK] MiniRV     36 program results + 1 UART/timer result")


def waveforms():
    trace = list(edges(SAMPLES / "sum.vcd"))
    writes = [(int(t), a["a0"], b["a0"]) for t, a, b in trace
              if a["instruction"] == 0x00650533 and a["commit_rd_enable"] and a["commit_rd"] == 10]
    check([v for _, _, v in writes] == [n * (n + 1) // 2 for n in range(1, 11)]
          and writes[-1] == (235, 45, 55), "ADD writeback mismatch")
    print("[OK] ADD        235 ns: x10 changed from 45 to 55")
    for name, addr in (("uart", 0x10000000), ("ram", 0x80001000)):
        writes = [(int(t), a["data_addr"], a["data_wdata"], a["data_wmask"])
                  for t, a, _ in edges(SAMPLES / (name + ".vcd")) if a["data_write"] and a["commit"]]
        check(writes == [(35, addr, 0x4F, 1)], f"{name}: SB transaction mismatch")
        print(f"[OK] {name.upper():10} 35 ns: wrote 0x4F to 0x{addr:08X}, mask 0001")


def subtract():
    timings = []
    for tag, cycles in (("COURSE", 24), ("HARDWARE", 1), ("CONST", 1)):
        trace = list(edges(ROOT / f"examples/subtract/samples/{tag}.vcd"))
        check(len(trace) == cycles + 5 and all(a["commit"] for _, a, _ in trace[:-1])
              and trace[-2][1]["a0"] == 45 and trace[-1][1]["a0"] == 0
              and trace[-1][1]["instruction"] == 0x00100073, f"{tag}: subtraction mismatch")
        timings.append(str(len(trace) - 5))
    print("[OK] 55 - 10    " + "/".join(timings) + " cycles (course / RV32IM / constant)")


if __name__ == "__main__":
    print("Checking archived evidence only. No build or simulation is started.")
    for test in (circuits, labs, cpu, waveforms, subtract):
        test()
