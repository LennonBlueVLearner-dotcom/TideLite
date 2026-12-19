"""Build and inspect TideLite's native Android tests. ADB is used only with --run."""
import argparse
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import re
import secrets
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "Build" / "AndroidCore"
DEFAULT_NDK = ROOT / "Build" / "Android" / "ndk" / "27.2.12479018"
TESTS = ("Verify", "Competition")
FLAGS = ["--target=aarch64-linux-android28", "-std=c++17", "-O3", "-fno-exceptions", "-fno-rtti",
         "-static-libstdc++", "-Wall", "-Wextra", "-Werror", "-Wl,-z,max-page-size=16384",
         "-Wl,-z,common-page-size=16384", "-ITideLite/Source/TideLite/Public"]


def save_json(path, data):
    path.write_text(json.dumps(data, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")


def inspect_elf(text):
    checks = [r"Class:\s+ELF64", r"Machine:\s+AArch64", r"Type:\s+DYN",
              r"\(FLAGS_1\).*\bPIE\b", r"interpreter: /system/bin/linker64\]",
              r"NT_ANDROID_TYPE_IDENT\s+description data: 1c 00 00 00\b"]
    for pattern in checks:
        if not re.search(pattern, text):
            raise ValueError("ELF 检查失败，缺少 " + pattern)
    libs = re.findall(r"Shared library: \[([^\]]+)\]", text)
    if "libc.so" not in libs or set(libs) - {"libm.so", "libdl.so", "libc.so"}:
        raise ValueError(f"意外的动态依赖 {libs}")
    aligns = [int(line.split()[-1], 16) for line in text.splitlines() if line.lstrip().startswith("LOAD ")]
    if not aligns or min(aligns) < 16384:
        raise ValueError("ELF LOAD 段对齐小于 16 KiB。")
    return {"needed": libs, "load_align": aligns, "api": 28, "arch": "AArch64", "pie": True}


def build(ndk):
    tools = ndk.resolve() / "toolchains/llvm/prebuilt/windows-x86_64/bin"
    compiler, reader = tools / "clang++.exe", tools / "llvm-readelf.exe"
    if not compiler.is_file() or not reader.is_file():
        raise ValueError("缺少 Windows NDK 工具，请用 --ndk 指定包含 source.properties 的 NDK 根目录。")
    OUT.mkdir(exist_ok=True, parents=True)
    manifest = {"ndk": (ndk / "source.properties").read_text(encoding="utf-8").splitlines(),
                "compiler": subprocess.check_output([compiler, "--version"], encoding="utf-8").splitlines()[0],
                "flags": FLAGS, "elf": {}}
    for name in TESTS:
        path = OUT / name
        subprocess.run([compiler, *FLAGS, f"Tests/{name}.cpp", "-o", path], cwd=ROOT, check=True)
        header = subprocess.check_output([reader, "-W", "-h", "-l", "-d", "-n", path], encoding="utf-8")
        (OUT / (name+".readelf.txt")).write_text(header, encoding="utf-8")
        details = inspect_elf(header)
        details.update(bytes=path.stat().st_size, sha256=hashlib.sha256(path.read_bytes()).hexdigest())
        manifest["elf"][name] = details
        print(f"{name}: Android API 28 ELF64 AArch64 PIE, LOAD >= 16 KiB, {details['bytes']} bytes")
    save_json(OUT / "build.json", manifest)
    return manifest


def run_phone(args, manifest):
    from AndroidRun import adb, choose_device, check_phone, thermal
    serial = choose_device(adb([args.adb, "devices"]), args.serial)
    cmd = [args.adb, "-s", serial]

    def shell(command, optional=False):
        return adb([*cmd, "shell", command], optional)

    keys = ("ro.product.brand", "ro.product.model", "ro.product.cpu.abi", "ro.build.version.release",
            "ro.build.version.sdk", "ro.soc.model", "ro.soc.manufacturer", "ro.board.platform",
            "ro.kernel.qemu", "ro.boot.qemu", "ro.hardware", "ro.product.device")
    props = {k: shell("getprop " + k) for k in keys}
    props["kernel_arch"] = shell("uname -m")
    check_phone(props)
    if int(props["ro.build.version.sdk"]) < 28:
        raise ValueError("手机的 Android API 低于 28。")
    token = secrets.token_hex(12)
    remote = "/data/local/tmp/tidelite-" + token
    local = OUT / ("run-" + token)
    local.mkdir()
    print("Output:", local)
    record = {"utc": datetime.now(timezone.utc).isoformat(), "device": props, "build": manifest,
              "before": thermal(shell), "passed": [], "complete": False, "remote": remote}
    shell("mkdir -m 700 " + remote)
    try:
        for name in TESTS:
            target = remote + "/" + name
            adb([*cmd, "push", str(OUT / name), target])
            shell("chmod 700 " + target)
            result = subprocess.run([*cmd, "shell", target], capture_output=True, timeout=120,
                                    encoding="utf-8", errors="replace")
            (local / (name+".txt")).write_text(result.stdout + result.stderr, encoding="utf-8")
            print(result.stdout, flush=True)
            if result.returncode or not complete_output(name, result.stdout):
                raise ValueError(f"{name} 执行失败或输出不全，请查看原始记录。")
            record["passed"].append(name)
        record["complete"] = True
    finally:
        save_json(local / "run.json", record)
        try:
            # Only the two known filenames and our empty directory, never recursive.
            shell(f"rm -f {remote}/Verify {remote}/Competition && rmdir {remote}")
            record["cleaned"] = True
            record["after"] = thermal(shell)
        finally:
            save_json(local / "run.json", record)


def complete_output(name, text):
    if name == "Verify":
        return text.startswith("PASS ") and re.findall(r"^tier=(\d+) .* p95_us=", text, re.M) == ["0","1","2"]
    return (re.findall(r"^P([0-2]) boats=(\d+)", text, re.M) ==
            [(tier, boats) for tier in "012" for boats in "14"] and
            text.count("all4%") == 12 and text.count("protected ") == 6 and text.count("strength ") == 6)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--ndk", type=Path, default=DEFAULT_NDK)
    ap.add_argument("--run", action="store_true", help="编译后在一部已授权的 ARM64 安卓手机上执行")
    ap.add_argument("--adb", default="adb")
    ap.add_argument("--serial")
    args = ap.parse_args()
    manifest = build(args.ndk)
    if args.run:
        run_phone(args, manifest)
    else:
        print("Build and ELF inspection only. No device execution.")


if __name__ == "__main__":
    sys.dont_write_bytecode = True
    try:
        main()
    except (ValueError, OSError, subprocess.SubprocessError) as error:
        sys.exit(str(error))
