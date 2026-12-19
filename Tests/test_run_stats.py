"""Cross-check -TideCSV raw samples against UE summary logs (no dependencies).

python Tests/test_run_stats.py
python Tests/test_run_stats.py run.log TideLab/Saved/Profiling/TideLite
"""
import csv
import json
import math
from pathlib import Path
import sys
import unittest


KINDS = ("boat", "dolphin", "crate", "swimmer")


def check(summary, rows):
    """Compute independent nearest-rank percentiles. CSV rounds times to microsecond fractions."""
    def verify(key, expected, tolerance=0.0):
        actual = summary[key]
        if expected is None or isinstance(expected, list):
            equal = actual == expected
        else:
            equal = (isinstance(actual, (int, float)) and math.isfinite(actual)
                     and abs(actual - expected) <= tolerance)
        if not equal:
            raise ValueError(f"{key} expected {expected}, got {actual}")

    if not rows:
        raise ValueError("No measured frames")
    measured, game, costs = [], [], []
    counts = [0] * len(KINDS)
    hits = [0] * len(KINDS)
    together = peak = skipped = 0
    for index, row in enumerate(rows, 1):
        ms, game_ms = float(row["frame_ms"]), float(row["game_ms"])
        if int(row["frame"]) != index or not (ms > 0 and math.isfinite(ms) and math.isfinite(game_ms)):
            raise ValueError(f"Invalid frame {index}")
        measured.append(ms)
        game.append(game_ms)
        visits, skips = int(row["visits"]), int(row["skipped"])
        events = [int(row[k]) for k in KINDS]
        if not row["update_us"]:
            if visits or skips or any(events):
                raise ValueError(f"Stale update counts on frame {index}")
            continue
        cost = float(row["update_us"])
        if not (math.isfinite(cost) and cost >= 0 and 0 <= visits <= summary["visit_limit"]
                and min(skips, *events) >= 0):
            raise ValueError(f"Invalid update on frame {index}")
        costs.append(cost)
        peak = max(peak, visits)
        skipped += skips
        together += all(events)
        for k, count in enumerate(events):
            counts[k] += count
            hits[k] += count > 0

    seconds = math.fsum(measured) / 1000
    time_epsilon = 5.1e-7 + 5.1e-10 * len(rows)
    rate_epsilon = .00051 + (len(rows) / seconds) ** 2 * 5.1e-10
    verify("frames", len(rows))
    verify("updates", len(costs))
    verify("seconds", seconds, time_epsilon)
    verify("game_seconds", math.fsum(game) / 1000, time_epsilon)
    verify("fps", len(rows) / seconds, rate_epsilon)
    verify("update_hz", len(costs) / seconds, rate_epsilon)
    measured.sort()
    costs.sort()
    for p in (50, 95, 99):
        rank = math.ceil(len(rows) * p / 100)
        verify(f"frame_p{p}_ms", measured[rank - 1], .000051)
    verify("frame_max_ms", measured[-1], .000051)
    for p in (50, 95):
        rank = math.ceil(len(costs) * p / 100)
        verify(f"update_p{p}_us", costs[rank - 1] if costs else None, .00001)
    verify("peak_visits", peak)
    verify("skipped", skipped)
    verify("drawn", counts)
    verify("hit_updates", hits)
    verify("all4_updates", together)


def check_files(log, directory):
    data = log.read_bytes()
    encoding = "utf-16" if data.startswith((b"\xff\xfe", b"\xfe\xff")) else "utf-8-sig"
    pending = None
    total = 0
    for line in data.decode(encoding, errors="replace").splitlines():
        if "TIDELITE_CSV_FAILED " in line:
            raise ValueError(line)
        if "TIDELITE_CSV " in line:
            if pending is not None:
                raise ValueError(f"Missing summary for {pending}")
            basename = line.split("TIDELITE_CSV ", 1)[1].strip().replace("\\", "/").split("/")[-1]
            if not basename.startswith("Tide_") or not basename.endswith(".csv"):
                raise ValueError("Unexpected sample filename")
            pending = directory / basename
        elif "TIDELITE_RESULT " in line:
            if pending is None:
                raise ValueError("Summary with no raw samples. Run UE with -TideCSV.")
            summary = json.loads(line.split("TIDELITE_RESULT ", 1)[1])
            with pending.open(encoding="utf-8-sig", newline="") as stream:
                check(summary, list(csv.DictReader(stream)))
            print(f"PASS {summary['label']} ({summary['frames']} frames, {summary['updates']} updates)")
            total += 1
            pending = None
    if pending is not None or total == 0:
        raise ValueError("Missing or incomplete CSV/summary pair")


class StatsChecks(unittest.TestCase):
    def setUp(self):
        self.rows = [dict(frame=i, frame_ms=ms, game_ms=12.5, update_us="",
                          visits=0, skipped=0, boat=0, dolphin=0, crate=0, swimmer=0)
                     for i, ms in enumerate((30, 10, 40, 20), 1)]
        self.summary = dict(seconds=.1, game_seconds=.05, frames=4, fps=40,
                            frame_p50_ms=20, frame_p95_ms=40, frame_p99_ms=40, frame_max_ms=40,
                            updates=0, update_hz=0, update_p50_us=None, update_p95_us=None,
                            visit_limit=10, peak_visits=0, skipped=0, drawn=[0] * 4,
                            hit_updates=[0] * 4, all4_updates=0)

    def test_idle(self):
        check(self.summary, self.rows)
        self.rows[2]["boat"] = 1
        with self.assertRaises(ValueError):
            check(self.summary, self.rows)

    def test_mixed(self):
        self.rows[0].update(update_us="9.000", visits=8, boat=4, dolphin=1, crate=2, swimmer=1)
        self.rows[2].update(update_us="3.000", visits=6, skipped=1, swimmer=2)
        self.summary.update(updates=2, update_hz=20, update_p50_us=3, update_p95_us=9,
                            peak_visits=8, skipped=1, drawn=[4, 1, 2, 3],
                            hit_updates=[1, 1, 1, 2], all4_updates=1)
        check(self.summary, self.rows)
        self.summary["all4_updates"] = 2
        with self.assertRaises(ValueError):
            check(self.summary, self.rows)


if __name__ == "__main__":
    if len(sys.argv) == 3:
        check_files(Path(sys.argv[1]), Path(sys.argv[2]))
    else:
        unittest.main()
