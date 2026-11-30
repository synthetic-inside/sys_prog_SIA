#!/usr/bin/env python3
"""Formal architectural dependency rule checker (LR2 §4.5).

Rules enforced:
1. firmware/Devices/** must NOT include HAL/CMSIS/Core/Platform-board/App headers.
2. firmware/App/**     must NOT include HAL/CMSIS/Core/Platform-board headers.
   (Only bus_if.h from Platform/Inc is allowed as a pure C interface.)
"""

from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parent.parent
INCLUDE_RE = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]')

FORBIDDEN_IN_DEVICES = (
    "stm32",
    "main.h",
    "platform_board.h",
    "incident_logic.h",
    "self_test.h",
    "crc32.h",
    "FreeRTOS",
    "task.h",
    "queue.h",
    "semphr.h",
)

FORBIDDEN_IN_APP = (
    "stm32",
    "main.h",
    "platform_board.h",
)


def scan_dir(rel_dir: str, forbidden: tuple[str, ...]) -> list[str]:
    violations: list[str] = []
    base = ROOT / rel_dir
    if not base.exists():
        return violations
    for path in sorted(base.rglob("*")):
        if path.suffix not in (".c", ".h"):
            continue
        for lineno, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
            m = INCLUDE_RE.match(line)
            if not m:
                continue
            inc = m.group(1)
            for bad in forbidden:
                if bad in inc:
                    rel = path.relative_to(ROOT).as_posix()
                    violations.append(f"{rel}:{lineno}: forbidden include '{inc}' (matches '{bad}')")
    return violations


def main() -> int:
    violations = []
    violations.extend(scan_dir("firmware/Devices", FORBIDDEN_IN_DEVICES))
    violations.extend(scan_dir("firmware/App", FORBIDDEN_IN_APP))

    if violations:
        print("DEPENDENCY CHECK FAILED:")
        for v in violations:
            print("  -", v)
        return 1

    print("DEPENDENCY CHECK PASSED: Devices/ and App/ have zero forbidden HAL/Core dependencies.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
