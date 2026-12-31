"""Check a real obstacle, ordinary timing and replay on two spike layouts."""

import argparse
import csv
from pathlib import Path
import re
import statistics
import subprocess
import tempfile


def check_level(solver, spikes):
    with tempfile.TemporaryDirectory(prefix="dapath-classic-") as temp:
        root = Path(temp)
        # Minimal objrects format. The cube starts on the floor at y=105.
        (root / "level.csv").write_text(
            "id,type,cx,cy,w,h,groups,uid,radius,rot\n"
            + "".join(
                f"8,2,{x},105,6,12,0,{uid},0,0\n"
                for uid, x in enumerate(spikes, 101)
            ),
            encoding="ascii",
        )
        (root / "idle.txt").touch()

        def run(*args, expected_code=0):
            process = subprocess.run(
                [solver, "level.csv", "--shadowstep=all", "--threads", "1",
                 "--cap", "128", *args],
                cwd=root, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                text=True, errors="replace", timeout=30,
            )
            if process.returncode != expected_code:
                raise RuntimeError(f"{args} failed on {spikes}\n{process.stdout}")
            return process.stdout

        # The CLI returns zero even on collision. Verify that the hazard is live.
        idle = run("--replay", "idle.txt")
        if "REPLAY: model DIED" not in idle or "obj=uid101 id8 " not in idle:
            raise AssertionError(f"Idle cube should hit the first spike at {spikes[0]}\n{idle}")

        def verify(name, *style):
            filename = name + ".txt"
            solve = run(*style, "--out", filename)
            plan = (root / filename).read_text(encoding="ascii")
            events = [(int(t), int(v)) for t, v in re.findall(
                r"^input=(\d+),([01])$", plan, re.MULTILINE)]
            if not events or events[0][1] != 1:
                raise AssertionError(f"No jump for {spikes}\n{plan}\n{solve}")

            # Only the emitted inputs carry over into the replay process.
            replay = run("--replay", filename)
            result = re.search(r"REPLAY: SURVIVED to t=\d+ x=([\d.]+) \(goal ([\d.]+)\)", replay)
            if not result or not float(result[1]) >= float(result[2]) > spikes[-1]:
                raise AssertionError(f"Plan failed to cross {spikes}\n{plan}\n{replay}")
            return events

        raw = verify("raw")

        # These layouts have no portals. A cube can clear both spikes,
        # but neither a ship exit nor a high lane is reachable here.
        if spikes == (180, 390):
            first = ["--mainroute", "80,92,-1,0,300"]
            verify("main", *first, "--mainroute", "310,322,0,0,300")
            for gate, style in (("310,322,1,0,300", []),
                                ("310,322,-1,900,1200", ["--natural"])):
                result = run(*style, *first, "--mainroute", gate, "--out", "blocked.txt",
                             expected_code=1)
                if not re.search(r"FAILED: frontier died at t=\d+ x=30[8-9]\.", result):
                    raise AssertionError(f"Search accepted an impossible route gate {gate}")
                assert not (root / "blocked.txt").exists()

        # The search tests the next x against the current y. Temporarily
        # exclude the original lane above the last spike, in every mode.
        x0, x1 = spikes[-1] - 2, spikes[-1] + 2

        def lane(name):
            with (root / f"{name}.txt.trace.csv").open(newline="") as f:
                rows = list(csv.DictReader(f))
            return [float(a["y"]) for a, b in zip(rows, rows[1:])
                    if x0 <= float(b["x"]) <= x1]

        original = lane("raw")
        low, high = min(original) - 3, max(original) + 3
        reroute = verify("reroute", "--deadband", f"{x0},{x1},-1,{low},{high}")
        changed = lane("reroute")
        if reroute == raw or not changed or any(low <= y <= high for y in changed):
            raise AssertionError(f"Reroute failed at x={spikes[-1]}: {original} -> {changed}")

        natural = verify("natural", "--natural", "--inputgrid", "10", "--capladder", "125")
        if len(natural) < 2 or any(b[0] - a[0] < 18 for a, b in zip(natural, natural[1:])):
            raise AssertionError(f"Short hold or gap on an open layout: {natural}")
        if natural[0][0] > raw[0][0] - 8:
            raise AssertionError(f"Expected more room before spike {spikes[0]}: {raw} vs {natural}")
        print(f"Cleared {spikes}, first jump {raw[0][0]} -> {natural[0][0]}")


def check_flight(solver):
    """Hold the approach constant while changing the amount of wave clearance."""
    with tempfile.TemporaryDirectory(prefix="dapath-flight-") as temp:
        root = Path(temp)
        counts = {}
        for width in (12, 32, 48, 200):
            level = ("id,type,cx,cy,w,h,groups,uid,radius,rot\n"
                     "13,5,180,120,34,86,0,101,0,0\n"
                     "660,26,700,230,34,380,0,102,0,0\n"
                     "12,6,1740,230,34,260,0,103,0,0\n")
            for j, side in enumerate((-1, 1)):
                y = 230 + side * (width / 2 + 270)
                level += f"1,0,1200,{y},580,540,0,{104 + j},0,0\n"
            (root / "course.csv").write_text(level, encoding="ascii")
            name = f"route-{width}.txt"
            base = [solver, "course.csv", "--shadowstep=all", "--threads", "1"]
            proc = subprocess.run(base + ["--cap", "125", "--natural", "--inputgrid", "10",
                                         "--deadband", "800,820,4,-1e9,1e9", "--out", name],
                                  cwd=root, text=True, capture_output=True, timeout=60)
            if proc.returncode or "PARTIAL" in proc.stdout:
                raise AssertionError(f"Cannot cross width {width}: {proc.stdout[-400:]}")
            with (root / (name + ".trace.csv")).open(newline="") as f:
                trace = list(csv.DictReader(f))
            ship = [s for s in trace if 210 < float(s["x"]) < 650 and s["mode"] == "1"]
            if len(ship) < 100 or sum(abs(float(s["vy"])) < .0001 for s in ship) > len(ship) / 8:
                raise AssertionError(f"Ship is coasting on a wall at width {width}")
            switches = [i for i, s in enumerate(trace) if 950 < float(s["x"]) < 1450
                        and s["mode"] == "4" and s["act"] != trace[i - 1]["act"]]
            counts[width] = len(switches)
            if width == 12 and not any(b - a < 10 for a, b in zip(switches, switches[1:])):
                raise AssertionError("Tight wave never released the coarse timing grid")
            replay = subprocess.run(base + ["--replay", name], cwd=root, text=True,
                                    capture_output=True, timeout=30)
            if "REPLAY: SURVIVED" not in replay.stdout + replay.stderr:
                raise AssertionError(f"Failed replay for channel width {width}")
        # The old search made 80 changes at 32 and 65 at 48. Merely
        # distinguishing a very tight channel from open sky missed that.
        if not 0 < counts[200] < counts[48] < counts[32] < counts[12]:
            raise AssertionError(f"Unnecessary wave reversals in open space: {counts}")
        if counts[32] > 48 or counts[48] > 32:
            raise AssertionError(f"Too many turns in a medium wave channel: {counts}")
        print(f"Wave reversals over the same distance by corridor width: {counts}")


def check_ship(solver):
    """Fly a ship through the same passage with three different clearances."""
    with tempfile.TemporaryDirectory(prefix="dapath-ship-") as temp:
        root = Path(temp)
        for width in (220, 52, 38):
            level = ("id,type,cx,cy,w,h,groups,uid,radius,rot\n"
                     "13,5,180,120,34,86,0,101,0,0\n"
                     "12,6,1800,230,34,510,0,102,0,0\n")
            # Short tiles keep both walls in the local collision query.
            top, bottom = 230 + width / 2, 230 - width / 2
            for i, x in enumerate(range(560, 1510, 50)):
                level += f"8,2,{x + 25},{(600 + top)/2},50,{600 - top},0,{103 + 2*i},0,0\n"
                level += f"8,2,{x + 25},{(bottom - 10)/2},50,{10 + bottom},0,{104 + 2*i},0,0\n"
            (root / "ship.csv").write_text(level, encoding="ascii")
            plan = f"ship-{width}.txt"
            base = [solver, "ship.csv", "--shadowstep=all", "--threads", "1"]
            args = ["--cap", "125", "--shipyq", "0.25", "--shipvq", "1",
                    "--natural", "--inputgrid", "10", "--out", plan]
            proc = subprocess.run(base + args, cwd=root, text=True, capture_output=True, timeout=75)
            if proc.returncode or "PARTIAL" in proc.stdout:
                raise AssertionError(f"Ship could not cross width {width}: {proc.stdout[-450:]}")
            with (root / (plan + ".trace.csv")).open(newline="") as f:
                rows = list(csv.DictReader(f))
            ship = [r for r in rows if r["mode"] == "1"]
            y = [float(r["y"]) for r in ship if 600 < float(r["x"]) < 1450]
            if len(y) < 500:
                raise AssertionError("The solver missed the ship portal")
            spans = [max(y[i:i+120]) - min(y[i:i+120]) for i in range(0, len(y)-119, 30)]
            span = statistics.median(spans)
            presses = sum(a["act"] == "0" and b["act"] == "1" and a["mode"] == "1"
                          for a, b in zip(rows, rows[1:]))
            if width == 220 and (presses > 8 or span < 35):
                raise AssertionError(f"Oversteering in open space: {presses} presses, span {span}")
            if presses > 30:
                raise AssertionError(f"Excessive tapping at width {width}: {presses} presses")
            replay = subprocess.run(base + ["--replay", plan], cwd=root, text=True,
                                    capture_output=True, timeout=30, check=True)
            if "REPLAY: SURVIVED" not in replay.stdout + replay.stderr:
                raise AssertionError(f"Independent ship replay failed at width {width}")
            print(f"Ship width {width}: {presses} presses, median half-second span {span:.1f}")


def check_portals(solver):
    # Both portals have room to pass them in the wrong mode. The search
    # used to fly straight past the cube transition in this layout.
    with tempfile.TemporaryDirectory(prefix="dapath-portals-") as temp:
        root = Path(temp)
        (root / "route.csv").write_text(
            "id,type,cx,cy,w,h,groups,uid,radius,rot\n"
            "13,5,465,195,34,86,0,12,0,0\n"
            "12,6,1305,165,34,86,0,14,0,0\n"
            "8,2,1785,105,6,12,0,16,0,0\n"
            "8,2,2265,105,6,12,0,17,0,0\n",
            encoding="ascii",
        )
        base = [solver, "route.csv", "--shadowstep=all", "--threads", "1", "--cap", "256"]
        result = subprocess.run(base + ["--mainroute", "513,525,1,-1000,1000",
            "--mainroute", "1353,1365,0,-1000,1000", "--out", "plan.txt"],
            cwd=root, text=True, capture_output=True, timeout=60, check=True)
        if "PARTIAL:" in result.stdout:
            raise AssertionError(result.stdout[-500:])
        with (root / "plan.txt.trace.csv").open(newline="") as f:
            rows = list(csv.DictReader(f))
        for x, mode in [(513, "1"), (1353, "0")]:
            row = next(row for row in rows if float(row["x"]) >= x)
            if row["mode"] != mode:
                raise AssertionError(f"Skipped a portal at {x}: {row}")
        replay = subprocess.run(base + ["--replay", "plan.txt"], cwd=root,
                                text=True, capture_output=True, timeout=30, check=True)
        if "REPLAY: SURVIVED" not in replay.stdout + replay.stderr:
            raise AssertionError("The route through both portals failed replay")
        print("Verified ship and cube transitions")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("leveldp", type=Path)
    solver = parser.parse_args().leveldp.resolve(strict=True)
    check_level(solver, (180, 390))
    check_level(solver, (90, 120, 240))
    check_portals(solver)
    check_flight(solver)
    check_ship(solver)
