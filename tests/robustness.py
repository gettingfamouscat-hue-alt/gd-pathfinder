"""Probe a saved classic solution's cube timings with the standalone model.

Run on single-player static layouts. Shift each complete cube press and release
as a pair. A later death can reflect accumulated drift, so these numbers test
the fixed remainder of the replay, not whether another route is possible.
"""

import argparse
import csv
import re
import subprocess
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("leveldp", type=Path)
    parser.add_argument("session", type=Path, help="Folder containing the level dump and DP trace")
    parser.add_argument("plan", type=Path, help="Verified input=... text plan")
    parser.add_argument("--ticks", default=1, type=int)
    parser.add_argument("--workers", default=3, type=int)
    parser.add_argument("--press-only", action="store_true",
                        help="Keep releases fixed, including holds across a portal")
    args = parser.parse_args()
    if args.ticks <= 0:
        parser.error("Choose a positive displacement")
    root = args.session.resolve(strict=True)
    with (root / "dp_plan.txt.trace.csv").open(newline="") as f:
        modes = {int(r["tick"]): r["mode"] for r in csv.DictReader(f)}
    events = [(int(t), int(v)) for t, v in re.findall(
        r"^input=(\d+),([01])$", args.plan.read_text(), re.MULTILINE)]
    if not events or any(v != 1 - i % 2 for i, (_, v) in enumerate(events)):
        parser.error("Expected a single player's alternating button edges")
    cubes = [i for i in range(0, len(events) - 1, 2) if modes.get(events[i][0], "0") == "0"]
    cmd = [args.leveldp.resolve(strict=True), root / "objrects.txt", "--threads", "1", "--shadowstep=all"]
    for opt in ("levelsettings", "levelflags", "triggers", "objgroups", "obb", "areas"):
        path = root / (opt + ".txt")
        if path.exists():
            cmd.extend(["--" + opt, path])

    def check(index, shift):
        with tempfile.TemporaryDirectory(prefix="dapath-probe-") as folder:
            path = Path(folder) / "probe.txt"
            end = index if args.press_only else index + 1
            moved = [(t + shift if index <= i <= end else t, v)
                     for i, (t, v) in enumerate(events)]
            if moved[0][0] < 0 or any(b[0] <= a[0] for a, b in zip(moved, moved[1:])):
                return False
            path.write_text("".join(f"input={t},{v}\n" for t, v in moved))
            run = subprocess.run([*cmd, "--replay", path], cwd=folder, check=True,
                                 capture_output=True, text=True, errors="replace", timeout=60)
            if "REPLAY: SURVIVED" in run.stdout:
                return True
            if "REPLAY: model DIED" in run.stdout:
                return False
            raise RuntimeError(run.stdout[-500:])

    if not check(-1, 0):
        raise SystemExit("Model cannot reproduce this plan. Skipping sensitivity test.")
    with ThreadPoolExecutor(max_workers=args.workers) as pool:
        outcomes = list(pool.map(lambda i: (check(i, -args.ticks), check(i, args.ticks)), cubes))
    changed = "presses" if args.press_only else "holds"
    print(f"Cube {changed} checked: {len(outcomes)} at +/-{args.ticks} tick(s)")
    print("Both shifts survived:", sum(a and b for a, b in outcomes))
    print("Neither shift survived:", [events[i][0] for i, (a, b) in zip(cubes, outcomes) if not (a or b)])
    print("One side survived:", sum(a != b for a, b in outcomes))


if __name__ == "__main__":
    main()
