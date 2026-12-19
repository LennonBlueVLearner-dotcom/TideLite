"""Build and verify the offline ARM64 GLES probe on Windows, without Gradle or ADB.

python -B Tools/BuildProbe.py [--sdk SDK_ROOT] [--ndk NDK_ROOT] [--jdk JDK_ROOT]
Each build uses a fresh local test key. Use the same signed APK for repeated runs.
"""
import argparse
import hashlib
import os
from pathlib import Path
import re
import secrets
import subprocess
import tempfile
import zipfile


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "AndroidProbe"
OUTPUT = ROOT / "Build" / "Probe"
SDK = ROOT / "Build" / "Android"
NAME = "TideLite-Probe.apk"
LIB = "libtideprobe.so"
ABI_PATH = "lib/arm64-v8a/" + LIB


def command(*args, capture=False, env=None):
    # Older Windows SDK executables may not accept non-ASCII absolute paths.
    argv = [v.relative_to(ROOT) if isinstance(v, Path) and v.is_relative_to(ROOT) else v
            for v in args]
    result = subprocess.run(argv, cwd=ROOT, env=env, check=True, text=True,
                            encoding="utf-8", errors="replace",
                            stdout=subprocess.PIPE if capture else None)
    return result.stdout


def check_native(reader, library, temp):
    elf = command(reader, "-W", "-h", "-l", "-d", "--dyn-syms", library, capture=True)
    segments = [line for line in elf.splitlines() if line.lstrip().startswith("LOAD ")]
    if ("AArch64" not in elf or "ELF64" not in elf or "libc++_shared.so" in elf or
            not segments or min(int(s.split()[-1], 16) for s in segments) < 16384):
        raise ValueError("Unexpected ELF ABI, runtime linkage or LOAD alignment")
    headers = "\n".join(p.read_text(encoding="utf-8") for p in temp.glob("*.h"))
    required = set(re.findall(r"JNICALL\s+(Java_\w+)", headers))
    exported = set(re.findall(r"\bJava_\w+", elf))
    if "JNI_OnLoad" not in elf and (not required or required - exported):
        raise ValueError(f"Missing Java native methods: {sorted(required - exported)}")
    return f"ELF64 AArch64, LOAD alignment >= 16384, JNI declarations: {len(required)}\n"


def sign(java, keytool, signer, temp, aligned, signed):
    # The password exists only in the two signing subprocesses' environments.
    # TemporaryDirectory removes the local PKCS12 key before publishing the APK.
    key = temp / "local-test.p12"
    env = dict(os.environ, TIDE_TMP_PASS=secrets.token_hex(24))
    command(keytool, "-J-Duser.language=en", "-genkeypair", "-noprompt", "-keystore", key, "-storetype", "PKCS12",
            "-alias", "probe", "-keyalg", "RSA", "-keysize", "2048", "-validity", "365",
            "-dname", "CN=TideLite Probe Local Test", "-storepass:env", "TIDE_TMP_PASS",
            "-keypass:env", "TIDE_TMP_PASS", env=env)
    command(java, "--enable-native-access=ALL-UNNAMED", "-jar", signer, "sign", "--ks", key, "--ks-type", "PKCS12",
            "--ks-key-alias", "probe", "--ks-pass", "env:TIDE_TMP_PASS",
            "--key-pass", "env:TIDE_TMP_PASS", "--v4-signing-enabled", "false",
            "--out", signed, aligned, env=env)
    key.unlink()


def build(sdk, ndk, jdk, source=SOURCE, output=OUTPUT):
    tools = sdk / "build-tools/36.0.0"
    android = sdk / "platforms/android-36/android.jar"
    native = ndk / "toolchains/llvm/prebuilt/windows-x86_64/bin"
    compiler, reader = native / "clang++.exe", native / "llvm-readelf.exe"
    aapt, align = tools / "aapt2.exe", tools / "zipalign.exe"
    signer, d8 = tools / "lib/apksigner.jar", tools / "lib/d8.jar"
    java, javac, keytool = (jdk / "bin" / name for name in ("java.exe", "javac.exe", "keytool.exe"))
    manifest = SOURCE / "AndroidManifest.xml"
    activity, renderer = source / "MainActivity.java", source / "render.cpp"
    stubs = tools / "core-lambda-stubs.jar"
    for f in (android, compiler, reader, aapt, align, signer, d8, java, javac, keytool, stubs,
              manifest, activity, renderer):
        if not f.is_file():
            raise FileNotFoundError(f)

    output.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory(prefix="work-", dir=output) as work:
        temp = Path(work)
        unsigned, aligned, signed = (temp / n for n in ("unsigned.apk", "aligned.apk", NAME))
        library = temp / LIB
        command(compiler, "--target=aarch64-linux-android28", "-std=c++17", "-O3", "-fPIC",
                "-shared", "-static-libstdc++", "-Wall", "-Wextra", "-Wl,--no-undefined",
                "-Wl,-z,max-page-size=16384", "-Wl,-z,common-page-size=16384", "-Wl,-soname," + LIB,
                "-ITideLite/Source/TideLite/Public", "-ITideLite/Source/TideLite/Private",
                renderer, "-lGLESv3", "-llog", "-landroid", "-lm", "-s", "-o", library)
        command(javac, "-encoding", "UTF-8", "-source", "8", "-target", "8", "-Xlint:-options",
                "-bootclasspath", os.pathsep.join((str(stubs), str(android))),
                "-d", temp, "-h", temp, activity)
        report = check_native(reader, library, temp)
        command(java, "-cp", d8, "com.android.tools.r8.D8", "--release", "--lib", android,
                "--min-api", "28", "--output", temp, *sorted(temp.rglob("*.class")))
        command(aapt, "link", "-o", unsigned, "-I", android, "--manifest", manifest)
        with zipfile.ZipFile(unsigned, "a") as package:
            package.write(temp / "classes.dex", "classes.dex", zipfile.ZIP_STORED)
            package.write(library, ABI_PATH, zipfile.ZIP_STORED)
        command(align, "-P", "16", "4", unsigned, aligned)
        sign(java, keytool, signer, temp, aligned, signed)
        report += command(java, "--enable-native-access=ALL-UNNAMED", "-jar", signer, "verify",
                          "--verbose", "--print-certs", signed, capture=True)
        report += command(align, "-c", "-P", "16", "-v", "4", signed, capture=True)
        badging = command(aapt, "dump", "badging", signed, capture=True)
        if not all(text in badging for text in (
                "package: name='org.tidelite.probe'", "minSdkVersion:'28'", "targetSdkVersion:'36'",
                "uses-gl-es: '0x30000'", "application: label='TideLite Probe'",
                "launchable-activity: name='org.tidelite.probe.MainActivity'", "native-code: 'arm64-v8a'")):
            raise ValueError("Unexpected manifest or ABI\n" + badging)
        if "uses-permission" in badging:
            raise ValueError("Probe must not request Android permissions")
        with zipfile.ZipFile(signed) as package:
            if package.testzip() or package.getinfo(ABI_PATH).compress_type != zipfile.ZIP_STORED:
                raise ValueError("Bad APK contents")
        digest = hashlib.sha256(signed.read_bytes()).hexdigest()
        report += badging + f"SHA256 {digest}  {NAME}\n"
        signed.replace(output / NAME)
        (output / "verification.txt").write_text(report, encoding="utf-8")
    print(f"{output / NAME}\nSHA256 {digest}\nAPK signature, ABI, JNI, permissions and alignment verified.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sdk", type=Path, default=SDK)
    parser.add_argument("--ndk", type=Path)
    parser.add_argument("--jdk", type=Path, default=os.environ.get("JAVA_HOME"))
    args = parser.parse_args()
    if not args.jdk:
        parser.error("Set JAVA_HOME or pass --jdk")
    build(args.sdk.resolve(), (args.ndk or args.sdk / "ndk/27.2.12479018").resolve(), args.jdk.resolve())
