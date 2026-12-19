"""Unit tests with synthetic logs and an in-memory adb double. No device used."""
import io
import json
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "Tools"))
import AndroidRun as run


def markers():
    yield "LogTemp: Display: TIDELITE_START"
    for i, stage in enumerate(run.STAGES):
        row = dict(label=stage, seconds=30., frames=1800, fps=60., frame_p50_ms=16.6,
                   frame_p95_ms=17., frame_p99_ms=18., updates=600 if i else 0,
                   update_hz=20 if i else 0, update_p95_us=234 if i else None,
                   visit_limit=2400, peak_visits=100 if i > 1 else 0, skipped=0,
                   hit_updates=[500, 100, 400, 500] if i > 1 else [0]*4,
                   all4_updates=75 if i > 1 else 0)
        yield "12-01 12:01:00.001 D/UE: LogTemp: Display: TIDELITE_RESULT " + json.dumps(row)
    yield "TIDELITE_DONE"


class TestRun(unittest.TestCase):
    def test_probe_pairs(self):
        examples = ["TIDELITE_CHECK " + json.dumps(dict(case=c, pixels=120, total=400,
                    min_mm=-3, max_mm=17, ok=True)) for c in ("boat","exit","entry","crate","swimmer")]
        self.assertEqual(len(run.read_checks(examples)),5)
        for bad in (examples[:-1],examples+["TIDELITE_START"],examples[::-1],
                    [s.replace("true","false") for s in examples],
                    [s.replace("120","0") for s in examples]):
            with self.assertRaises(ValueError):
                run.read_checks(bad)

    def test_device_selection(self):
        header = "List of devices attached\n"
        phones = header + "one\tdevice\ntwo\tdevice"
        for v in [header, phones, header+"one\tunauthorized", "one offline", "emulator-5554 device",
                  "127.0.0.1:5555 device"]:
            with self.subTest(v=v), self.assertRaises(ValueError):
                run.choose_device(v)
        self.assertEqual(run.choose_device(phones, "two"), "two")
        self.assertEqual(run.choose_device(header+"one device"), "one")
        with self.assertRaises(ValueError):
            run.choose_device("emulator-5554 device", "emulator-5554")

    def test_emulators(self):
        props = {"ro.kernel.qemu": "", "ro.boot.qemu": "", "ro.product.model": "TEST",
                 "ro.product.cpu.abi": "arm64-v8a", "kernel_arch": "aarch64"}
        run.check_phone(props)
        for field, value in [("ro.kernel.qemu", "1"), ("ro.hardware", "ranchu"), ("kernel_arch", "x86_64"),
                             ("ro.product.cpu.abi", "x86_64"), ("ro.product.model", "sdk_gphone64_arm64")]:
            with self.subTest(field=field), self.assertRaises(ValueError):
                run.check_phone({**props, field: value})

    def test_log_boundaries(self):
        data = list(markers())
        rows, errors = run.parse(data)
        self.assertFalse(errors)
        self.assertEqual([r["label"] for r in rows], run.STAGES)
        rows, errors = run.parse(data + data[:2])
        self.assertTrue(errors)
        self.assertEqual(len(rows), 1)
        for invalid in [data[1:], data[:-1], data[:2]+data[1:], data[:2]+data[3:],
                        data[:2]+["TIDELITE_RESULT not-json"]+data[2:],
                        [line.replace('"fps": 60.0', '"fps": NaN') for line in data]]:
            self.assertTrue(run.parse(invalid)[1])

    def test_offline(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)
            source = path / "ue.log"
            source.write_text("\n".join(markers()), encoding="utf-16")
            dest = path / "report"
            with patch.object(sys, "argv", ["AndroidRun", "--log", str(source), "--out", str(dest)]):
                with patch.object(run, "adb", side_effect=AssertionError):
                    self.assertEqual(run.main(), 0)
            actual = json.loads((dest / "report.json").read_text(encoding="utf-8"))
            self.assertEqual(actual["source"], "offline")
            self.assertTrue(actual["complete"])
            self.assertIn("设备来源未核实", (dest / "report.md").read_text(encoding="utf-8"))

    def test_capture_filters(self):
        commands = []
        def fake_adb(cmd, optional=False):
            c = cmd[-1]
            commands.append(c)
            if c == "devices":
                return "demo device"
            self.assertEqual(cmd[:4], ["adb", "-s", "demo", "shell"])
            if c.startswith("cmd package"):
                return run.PACKAGE + "/.MainActivity"
            if c.startswith("pidof"):
                return "12345" if any(x.startswith("am start ") for x in commands) else ""
            if c.startswith("date "):
                return "1234567890.123456789"
            if c.startswith("dumpsys battery"):
                return "temperature: 345"
            return {"getprop ro.product.model": "demo", "getprop ro.product.cpu.abi": "arm64-v8a",
                    "uname -m": "aarch64"}.get(c, "")

        with tempfile.TemporaryDirectory() as tmp, patch.object(run, "adb", fake_adb), \
                patch("subprocess.Popen") as popen, patch("sys.stdout", io.StringIO()):
            out = Path(tmp)
            stream = "ignore me\n" + "\n".join(markers()) + "\nother data"
            popen.return_value.__enter__.return_value.stdout = io.StringIO(stream)
            args = SimpleNamespace(adb="adb", serial=None, timeout=1, out=out)
            report, lines = {}, []
            run.capture(args, report, lines)
            logcmd = popen.call_args[0][0][-1]
            self.assertIn("--pid=12345", logcmd)
            self.assertIn("-T 1234567890.123456789", logcmd)
            self.assertIn("-e TIDELITE_", logcmd)
            self.assertNotIn("-c", logcmd)
            self.assertEqual(report["after"]["battery_c"], 34.5)
            self.assertFalse(run.parse(lines)[1])
            self.assertEqual((out / "tide.log").read_text(encoding="utf-8").splitlines(), lines)
            self.assertTrue(all(l.startswith("TIDELITE_") for l in lines))
            self.assertEqual([c for c in commands if "force-stop" in c], ["am force-stop " + run.PACKAGE])


if __name__ == "__main__":
    unittest.main()
