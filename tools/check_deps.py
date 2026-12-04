#!/usr/bin/env python3
"""Formal architectural dependency & QP/C principle checker (LR2 sec. 4.5 & LR5 sec. 4.4).

Rules enforced:
1. firmware/Devices/** must NOT include HAL/CMSIS/Core/Platform-board/App/RTOS headers.
2. firmware/App/** (excluding bsp.c) must NOT include HAL/CMSIS/Core/Platform-board headers.
3. firmware/App/** (excluding bsp.c) must NOT call FreeRTOS sync/delay APIs or HAL_Delay (LR5 sec. 4.4).
"""

from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parent.parent
INCLUDE_RE = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]')
QP_FORBIDDEN_RE = re.compile(
    r'\b(xSemaphore|xQueue|vTaskDelay|TaskNotify|EventGroup|xTimer|HAL_Delay)\w*'
)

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
    "FreeRTOS",
    "task.h",
    "queue.h",
    "semphr.h",
)


def scan_dir(rel_dir: str, forbidden: tuple[str, ...], check_qp_rules: bool = False) -> list[str]:
    violations: list[str] = []
    base = ROOT / rel_dir
    if not base.exists():
        return violations
    for path in sorted(base.rglob("*")):
        if path.suffix not in (".c", ".h"):
            continue
        if path.name == "bsp.c":
            continue
        for lineno, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
            rel = path.relative_to(ROOT).as_posix()
            m = INCLUDE_RE.match(line)
            if m:
                inc = m.group(1)
                for bad in forbidden:
                    if bad in inc:
                        violations.append(f"{rel}:{lineno}: forbidden include '{inc}' (matches '{bad}')")
            if check_qp_rules and path.suffix == ".c":
                qm = QP_FORBIDDEN_RE.search(line)
                if qm:
                    violations.append(f"{rel}:{lineno}: forbidden blocking/RTOS API '{qm.group(0)}' in AO/App")
    return violations


def main() -> int:
    violations = []
    violations.extend(scan_dir("firmware/Devices", FORBIDDEN_IN_DEVICES, check_qp_rules=False))
    violations.extend(scan_dir("firmware/App", FORBIDDEN_IN_APP, check_qp_rules=True))

    if violations:
        print("DEPENDENCY & QP/C PRINCIPLE CHECK FAILED:")
        for v in violations:
            print("  -", v)
        return 1

    print("DEPENDENCY & QP/C PRINCIPLE CHECK PASSED: 0 forbidden HAL/FreeRTOS/blocking calls in Devices/ and App/.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
