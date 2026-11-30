#!/usr/bin/env python3
"""Parse UART metric logs from LR3 (super loop), LR4 (FreeRTOS), and LR5 (QP/C).

Supports:
  - STAT name=<n> n=<c> min_us=<min> avg_us=<avg> max_us=<max>
  - JITTER task=<t> n=<c> min_us=<min> max_us=<max> missed=<m>
  - EVT t_us=<ts> name=<event>
  - LOAD pct=<p>
  - STACK used=<u> reserved=<r>  /  STACK task=<t> free_min_words=<w>
  - HEAP ...  /  QUEUE ...  /  POOL ...

Usage:
  python tools/parse_metrics.py docs/metrics/lr3_S3.log
"""

from pathlib import Path
import re
import statistics
import sys

STAT_RE   = re.compile(r"STAT name=(\S+) n=(\d+) min_us=(\d+) avg_us=(\d+) max_us=(\d+)")
JITTER_RE = re.compile(r"JITTER task=(\S+) n=(\d+) min_us=(-?\d+) max_us=(-?\d+) missed=(\d+)")
EVT_RE    = re.compile(r"EVT t_us=(\d+) name=(\S+)")
LOAD_RE   = re.compile(r"LOAD pct=(\d+)")


def latencies(events: list[tuple[int, str]], start: str, end: str) -> list[int]:
    out: list[int] = []
    t0 = None
    for t, name in events:
        if name == start:
            t0 = t
        elif name == end and t0 is not None:
            out.append(t - t0)
            t0 = None
    return out


def p99(vals: list[int]) -> float:
    if not vals:
        return 0.0
    s = sorted(vals)
    idx = min(len(s) - 1, int(0.99 * len(s)))
    return float(s[idx])


def main() -> int:
    if len(sys.argv) < 2:
        print("Usage: python tools/parse_metrics.py <log_file>")
        return 1
    p = Path(sys.argv[1])
    if not p.exists():
        print(f"File not found: {p}")
        return 1

    stats = []
    jitters = []
    events = []
    loads = []
    raw_extra = []

    for line in p.read_text(encoding="utf-8", errors="replace").splitlines():
        m = STAT_RE.search(line)
        if m:
            stats.append(m.groups())
            continue
        m = JITTER_RE.search(line)
        if m:
            jitters.append(m.groups())
            continue
        m = EVT_RE.search(line)
        if m:
            events.append((int(m.group(1)), m.group(2)))
            continue
        m = LOAD_RE.search(line)
        if m:
            loads.append(int(m.group(1)))
            continue
        if line.startswith(("STACK ", "HEAP ", "QUEUE ", "POOL ", "LOST ", "UART ", "BOOT ")):
            raw_extra.append(line)

    print(f"=== Metric Summary: {p.name} ===\n")
    if stats:
        print("| Metric | n | min (us) | avg (us) | max (us) |")
        print("|---|---:|---:|---:|---:|")
        for name, n, mn, av, mx in stats:
            print(f"| `{name}` | {n} | {mn} | {av} | {mx} |")
        print()

    if jitters:
        print("| Periodic task | n | jitter min (us) | jitter max (us) | missed |")
        print("|---|---:|---:|---:|---:|")
        for task, n, mn, mx, missed in jitters:
            print(f"| `{task}` | {n} | {mn} | {mx} | {missed} |")
        print()

    if loads:
        print(f"CPU load samples ({len(loads)}): min={min(loads)}% avg={statistics.mean(loads):.1f}% max={max(loads)}%\n")

    pairs = [
        ("btn_press", "btn_react"),
        ("flash_write_start", "flash_write_done"),
        ("oled_start", "oled_done"),
        ("bus_req", "bus_done"),
        ("cmd_rx", "cmd_tx"),
    ]
    for a, b in pairs:
        d = latencies(events, a, b)
        if d:
            print(f"EVT {a} -> {b}: n={len(d)} min={min(d)} med={statistics.median(d):.1f} p99={p99(d):.1f} max={max(d)} us")

    if raw_extra:
        print("\nAdditional system lines:")
        for line in raw_extra[-20:]:
            print(" ", line)
    return 0


if __name__ == "__main__":
    sys.exit(main())
