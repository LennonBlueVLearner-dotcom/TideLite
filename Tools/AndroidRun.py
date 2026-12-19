"""Capture one installed TideLite Lab Development run, or analyse a saved UE log.

python Tools/AndroidRun.py --adb adb --out Build/Phone01
python Tools/AndroidRun.py --probe --adb adb --out Build/Probe01
python Tools/AndroidRun.py --log path/to/project.log --out Build/Replay01

Uses the app's PID and the device's launch timestamp. Never clears logcat.
"""
import argparse
from datetime import datetime, timezone
import json
import math
from pathlib import Path
import queue
import re
import shlex
import subprocess
import sys
import threading
import time


PACKAGE = "org.tidelite.lab"
STAGES = ["baseline", "ambient", "economy", "balanced", "detail"]
MARKER = re.compile(r"\bTIDELITE_(START|CHECK|RESULT|DONE)\b")


def choose_device(listing, serial=None):
    pairs = [line.split()[:2] for line in listing.splitlines()
             if len(line.split()) > 1 and not line.startswith(("List of devices", "*"))]
    if serial:
        pairs = [pair for pair in pairs if pair[0] == serial]
    if not pairs:
        raise ValueError("未检测到目标设备。请连接手机并开启 USB 调试。")
    if len(pairs) != 1:
        raise ValueError("检测到多个设备。请用 --serial 指定一部已授权的手机。")
    name, state = pairs[0]
    if state != "device":
        raise ValueError(f"设备状态为 {state}，请检查连接并在手机上授权 USB 调试。")
    if name.lower().startswith(("emulator-", "127.", "localhost:", "[::1]:", "0.0.0.0:")):
        raise ValueError("模拟器或本地回环地址不能用于真机采集。")
    return name


def check_phone(props):
    # Reject typical virtual hardware. These checks cannot authenticate hardware.
    clues = " ".join(props.values()).lower()
    if (props["ro.kernel.qemu"] == "1" or props["ro.boot.qemu"] == "1" or
            re.search(r"goldfish|ranchu|sdk_gphone|vbox|genymotion|ldplayer|bluestacks|"
                      r"cuttlefish|android sdk built for|mumu|google/emu|noxplayer", clues)):
        raise ValueError("设备属性显示为模拟器，停止真机采集。")
    if (props["ro.product.cpu.abi"] != "arm64-v8a" or not props["ro.product.model"]
            or props["kernel_arch"] not in ("aarch64", "arm64")):
        raise ValueError("无法确认 ARM64 手机型号或架构。")


def adb(args, optional=False):
    try:
        result = subprocess.run(args, capture_output=True, text=True, encoding="utf-8",
                                errors="replace", timeout=20)
    except subprocess.TimeoutExpired:
        if optional:
            return ""
        raise ValueError("ADB 命令超时。") from None
    if result.returncode:
        if optional:
            return ""
        raise ValueError("ADB 命令失败，请检查连接、授权和平台工具版本。")
    return result.stdout.strip()


def thermal(shell):
    battery = shell("dumpsys battery | grep -i 'temperature:'", optional=True)
    status = shell("dumpsys thermalservice | grep -i 'Thermal Status:'", optional=True)
    t = re.search(r"temperature:\s*(-?\d+)", battery, re.I)
    s = re.search(r"thermal status:\s*(\d+)", status, re.I)
    return {"battery_c": int(t[1]) / 10 if t else None, "thermal_status": int(s[1]) if s else None}


def capture(args, report, lines):
    probe = getattr(args, "probe", False)
    package = "org.tidelite.probe" if probe else PACKAGE
    report["package"] = package
    serial = choose_device(adb([args.adb, "devices"]), args.serial)
    cmd = [args.adb, "-s", serial, "shell"]

    def shell(command, optional=False):
        return adb(cmd + [command], optional)

    keys = ("ro.product.brand", "ro.product.model", "ro.product.cpu.abi", "ro.build.version.release",
            "ro.build.version.sdk", "ro.soc.model", "ro.soc.manufacturer", "ro.board.platform",
            "ro.kernel.qemu", "ro.boot.qemu", "ro.hardware", "ro.product.device")
    props = {key: shell("getprop " + key) for key in keys}
    props["kernel_arch"] = shell("uname -m")
    check_phone(props)
    report["device"] = {**props, "screen": shell("wm size", optional=True),
                        "gles": shell("dumpsys SurfaceFlinger | grep -i 'GLES:' | head -1", optional=True)}
    resolved = shell("cmd package resolve-activity --brief -a android.intent.action.MAIN "
                     "-c android.intent.category.LAUNCHER " + package)
    component = next((s.strip() for s in resolved.splitlines()
                      if re.fullmatch(re.escape(package) + r"/[\w.$]+", s.strip())), None)
    if not component:
        raise ValueError(f"未找到 {package} 的启动入口。请检查测试包是否已安装。")
    report["before"] = thermal(shell)
    shell("am force-stop " + package)
    if shell("pidof " + package, optional=True):
        raise ValueError("旧进程仍在运行，已停止采集。")
    start = shell("date +%s.%N")
    if not re.fullmatch(r"\d{9,}\.\d{3,9}", start):
        raise ValueError("手机未提供有效的启动时间戳，无法隔离旧日志。")
    report["device_epoch"] = start
    end = time.monotonic() + args.timeout
    shell("am start -a android.intent.action.MAIN -c android.intent.category.LAUNCHER -n "
          + shlex.quote(component) + (" --ez bench true" if probe else ""))
    pid = ""
    while time.monotonic() < end:
        pid = shell("pidof " + package, optional=True)
        if re.fullmatch(r"[1-9]\d*", pid):
            break
        time.sleep(.3)
    else:
        raise ValueError("未找到唯一的应用进程。")
    report["pid"] = int(pid)
    # Filter on the device before transport. A reader thread permits timeout
    # even if the app emits no markers. Stop only the log reader on exit.
    stream = queue.Queue()
    log = f"logcat -b main -v raw --pid={pid} -T {start} -e TIDELITE_"
    with subprocess.Popen(cmd + [log], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                          text=True, encoding="utf-8", errors="replace") as proc:
        def pump():
            try:
                for line in proc.stdout:
                    stream.put(line)
            finally:
                stream.put(None)

        threading.Thread(target=pump, daemon=True).start()
        try:
            with (args.out / "tide.log").open("x", encoding="utf-8") as f:
                while time.monotonic() < end:
                    try:
                        line = stream.get(timeout=max(.01, end-time.monotonic()))
                    except queue.Empty:
                        break
                    if line is None:
                        raise ValueError("logcat 提前断开，检查手机端 logcat 是否支持 --pid、-T 和 -e。")
                    if "TIDELITE_ABORT" in line or "TIDELITE_FAILED" in line:
                        raise ValueError("应用中止了测试，检查是否切至后台或资源缺失。")
                    marker = MARKER.search(line)
                    if not marker:
                        continue
                    line = line[marker.start():].strip()
                    print(line, flush=True)
                    lines.append(line)
                    f.write(line + "\n")
                    f.flush()
                    if marker[1] == "DONE":
                        return
                raise ValueError("采集超时，已保留收到的阶段数据。")
        finally:
            proc.terminate()
            report["after"] = thermal(shell)


def validate(row):
    if not isinstance(row, dict) or row.get("label") not in STAGES:
        raise ValueError("未知阶段")
    for name in ("seconds", "frames", "fps", "frame_p50_ms", "frame_p95_ms", "frame_p99_ms",
                 "updates", "update_hz", "update_p95_us", "peak_visits", "visit_limit", "skipped",
                 "all4_updates"):
        n = row[name]
        if n is None and name == "update_p95_us" and row["updates"] == 0:
            continue
        if type(n) not in (int, float) or not math.isfinite(n) or n < 0:
            raise ValueError(name)
    if min(row["frames"], row["fps"], row["seconds"]) <= 0:
        raise ValueError("无有效帧")
    hits = row["hit_updates"]
    if len(hits) != 4 or any(type(n) is not int or not row["all4_updates"] <= n <= row["updates"] for n in hits):
        raise ValueError("交互计数无效")
    if row["peak_visits"] > row["visit_limit"] or row["updates"] > row["frames"]:
        raise ValueError("计数超限")


def parse(lines):
    """Select the latest marked run, never filling gaps with an earlier run."""
    rows, errors, started, done = [], [], False, False
    for line in lines:
        m = MARKER.search(line)
        if not m:
            continue
        if m[1] == "START":
            rows, errors, started, done = [], [], True, False
        elif done:
            continue
        elif m[1] == "DONE":
            done = True
        elif m[1] == "RESULT":
            try:
                row = json.loads(line[m.end():].strip())
                validate(row)
                rows.append(row)
            except (KeyError, ValueError, TypeError, OverflowError):
                errors.append("发现格式错误或数值无效的阶段记录。")
    if not started or not done:
        errors.append("缺少完整的 START / DONE 标记。")
    if [row["label"] for row in rows] != STAGES:
        errors.append("阶段缺失、重复或顺序异常。")
    return rows, errors


def read_checks(lines):
    checks = []
    for s in lines:
        if "TIDELITE_START" in s:
            checks = []
        if "TIDELITE_CHECK " not in s:
            continue
        row = json.loads(s.split("TIDELITE_CHECK ",1)[1].strip())
        if (not isinstance(row, dict) or row.get("ok") is not True or
                not 0 < row["pixels"] <= row["total"] or not row["min_mm"] < 0 < row["max_mm"]):
            raise ValueError("反馈开关对照未通过")
        checks.append(row)
    if [x.get("case") for x in checks] != ["boat","exit","entry","crate","swimmer"]:
        raise ValueError("五组画面对照不齐全")
    return checks


def markdown(r):
    state = "完整" if r["complete"] else "未完成"
    source = "ADB 采集" if r["source"] == "adb" else "离线解析，设备来源未核实"
    probe = "AndroidGLES" in r.get("run", "") or r.get("package") == "org.tidelite.probe"
    kind = ("Android 原生 GLES 对照程序，不含 UE" if probe else
            "UE Windows 移动预览" if "WindowsEditor" in r.get("run", "") else "UE 测试场景")
    out = ["# TideLite 性能记录", "", f"{kind} · {source} · {state}", "", *r["errors"]]
    if r.get("run"):
        out += ["", "`" + r["run"].replace("`", "") + "`"]
    if "device" in r:
        d = r["device"]
        soc = d["ro.soc.model"] or d["ro.board.platform"] or "未知 SoC"
        out.extend(["", f'{d["ro.product.brand"]} {d["ro.product.model"]} · {soc} · '
                    f'Android {d["ro.build.version.release"]} · {d["ro.product.cpu.abi"]}',
                    "", d["screen"].replace("\n", " / "), "", d["gles"]])
        for key, label in (("before", "开始"), ("after", "结束")):
            v = r.get(key, {})
            b = v.get("battery_c")
            s = v.get("thermal_status")
            out.append(f'\n{label}时电池温度 {str(b)+" °C" if b is not None else "未知"}，'
                       f'系统热状态代码 {s if s is not None else "未知"}。')
    if r.get("checks"):
        out += ["", "|静水对照|变化像素 / 总像素|最低 / 最高 mm|", "|---|---:|---:|"]
        out += ["|{case}|{pixels} / {total}|{min_mm} / {max_mm}|".format(**x) for x in r["checks"]]
    out += ["", "|阶段|秒|帧率|P50 / P95 / P99 帧间隔 ms|水面 Hz|更新 P95 μs|访问峰值 / 上限|跳过|船 / 豚 / 箱 / 人|四类同时|",
            "|---|---:|---:|---:|---:|---:|---:|---:|---|---:|"]
    for row in r["results"]:
        hits = " / ".join(map(str, row["hit_updates"]))
        p = row["update_p95_us"]
        out.append(("|{label}|{seconds:.1f}|{fps:.1f}|{frame_p50_ms:.2f} / {frame_p95_ms:.2f} / "
                    "{frame_p99_ms:.2f}|{update_hz:.1f}|{cpu}|{peak_visits} / {visit_limit}|{skipped}|"
                    "{hits}|{all4_updates} / {updates}|").format_map(
                        dict(row, cpu="—" if p is None else f"{p:.1f}", hits=hits)))
    timing = ("帧间隔取 GLES 渲染回调起点之差，更新计时含模型、网格、上传提交及高度统计。" if probe else
              "帧间隔取 UE 游戏线程 Tick 起点之差，更新计时含模型、网格及组件提交。")
    out += ["", timing+"以上均未测量屏幕呈现或 GPU 耗时。",
            "四类计数指获准写网格的更新次数。动作有间歇，计数不等同于可见性、波形质量或用户体验。"]
    return "\n".join(out) + "\n"


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--adb", default="adb")
    ap.add_argument("--probe", action="store_true", help="启动独立 GLES 对照 APK，默认启动 UE 包")
    ap.add_argument("--serial")
    ap.add_argument("--timeout", type=int, default=420)
    ap.add_argument("--log", type=Path, help="仅离线分析已有 UE 或 ADB 日志")
    ap.add_argument("--out", type=Path, required=True, help="新建或空的输出目录")
    args = ap.parse_args()
    args.out.mkdir(exist_ok=True, parents=True)
    if any(args.out.iterdir()) or args.timeout <= 0:
        ap.error("输出目录必须为空且超时秒数必须大于 0。")
    report = {"source": "offline" if args.log else "adb", "utc": datetime.now(timezone.utc).isoformat(),
              "errors": [], "results": []}
    lines = []
    try:
        if args.log:
            raw = args.log.read_bytes()
            codec = "utf-16" if raw.startswith((b"\xff\xfe", b"\xfe\xff")) else "utf-8-sig"
            lines = raw.decode(codec, errors="replace").splitlines()
        else:
            capture(args, report, lines)
    except (OSError, ValueError, KeyboardInterrupt) as err:
        report["errors"].append(str(err) or "采集中断。")
    report["run"] = next((s.split("TIDELITE_START",1)[1].strip() for s in reversed(lines)
                          if "TIDELITE_START" in s), "")
    report["results"], problems = parse(lines)
    if "AndroidGLES" in report["run"] or (args.probe and lines):
        try:
            report["checks"] = read_checks(lines)
        except (KeyError, TypeError, ValueError) as err:
            problems.append("安卓独立渲染验证异常，" + str(err))
    report["errors"] += problems
    report["complete"] = not report["errors"]
    (args.out / "report.json").write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")
    (args.out / "report.md").write_text(markdown(report), encoding="utf-8")
    for error in report["errors"]:
        print(error, file=sys.stderr)
    return 0 if report["complete"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
