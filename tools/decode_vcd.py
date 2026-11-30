#!/usr/bin/env python3
"""Parse a Wokwi VCD capture and compute basic bus/PWM/GPIO timing statistics.

Usage:
    python tools/decode_vcd.py docs/captures/wokwi.vcd
"""

from pathlib import Path
import re
import statistics
import sys


def parse_vcd(path: Path) -> tuple[float, dict[str, list[tuple[float, int]]]]:
    timescale_s = 1e-9
    id_to_name: dict[str, str] = {}
    events: dict[str, list[tuple[float, int]]] = {}
    cur_t = 0.0

    unit_scale = {"s": 1.0, "ms": 1e-3, "us": 1e-6, "ns": 1e-9, "ps": 1e-12}
    lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
    i = 0
    while i < len(lines):
        line = lines[i].strip()
        if line.startswith("$timescale"):
            block = line
            while "$end" not in block and i + 1 < len(lines):
                i += 1
                block += " " + lines[i].strip()
            m = re.search(r"(\d+)\s*(ps|ns|us|ms|s)", block)
            if m:
                timescale_s = int(m.group(1)) * unit_scale[m.group(2)]
        elif line.startswith("$var"):
            parts = line.split()
            if len(parts) >= 5:
                sig_id, sig_name = parts[3], parts[4]
                id_to_name[sig_id] = sig_name
                events.setdefault(sig_name, [])
        elif line.startswith("#"):
            cur_t = int(line[1:]) * timescale_s
        elif len(line) >= 2 and line[0] in ("0", "1"):
            val = int(line[0])
            sig_id = line[1:].strip()
            if sig_id in id_to_name:
                events[id_to_name[sig_id]].append((cur_t, val))
        i += 1
    return timescale_s, events


def analyze_channel(name: str, evs: list[tuple[float, int]]) -> None:
    if len(evs) < 2:
        print(f"  {name:12s}: {len(evs)} transitions (idle)")
        return

    high_pulses_us = []
    periods_us = []
    last_rise = None
    for t, v in evs:
        if v == 1:
            if last_rise is not None:
                periods_us.append((t - last_rise) * 1e6)
            last_rise = t
        elif v == 0 and last_rise is not None:
            high_pulses_us.append((t - last_rise) * 1e6)

    msg = f"  {name:12s}: transitions={len(evs)}"
    if periods_us:
        med_p = statistics.median(periods_us)
        freq = 1e6 / med_p if med_p > 0 else 0.0
        msg += f" | period_med={med_p:.2f} us (~{freq:.1f} Hz)"
    if high_pulses_us:
        msg += (
            f" | high_min={min(high_pulses_us):.2f} us"
            f" high_max={max(high_pulses_us):.2f} us"
        )
    print(msg)


def main() -> int:
    if len(sys.argv) < 2:
        print("Usage: python tools/decode_vcd.py <file.vcd>")
        return 1
    p = Path(sys.argv[1])
    if not p.exists():
        print(f"File not found: {p}")
        return 1
    ts, events = parse_vcd(p)
    print(f"VCD file: {p} (timescale={ts:.1e} s, channels={len(events)})")
    for name, evs in events.items():
        analyze_channel(name, evs)
    return 0


if __name__ == "__main__":
    sys.exit(main())
