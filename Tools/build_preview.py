"""Build the standalone offline preview. Requires zig 0.13.x on PATH or --zig PATH."""
import argparse
import base64
import pathlib
import subprocess

parser = argparse.ArgumentParser()
parser.add_argument("--zig", default="zig")
parser.add_argument("--pack-only", action="store_true")
args = parser.parse_args()
root = pathlib.Path(__file__).resolve().parents[1]
src = root / "Tools" / "preview"
build = root / "Build"
build.mkdir(exist_ok=True)
wasm = build / "ocean.wasm"
names = "__wasm_call_ctors resetSea tickSea source renderSea vertices coordinates heightAt baseAt metric residual".split()

if not args.pack_only:
    subprocess.run([args.zig, "cc", "-x", "c++", "-std=c++17", "-O3", "-fno-exceptions",
                    "-fno-rtti", "-target", "wasm32-freestanding", "-nostdlib", "-mbulk-memory",
                    "-I", "TideLite/Source/TideLite/Public", "-c", "Tools/preview/bridge.cpp",
                    "-o", "Build/ocean.o"], cwd=root, check=True)
    subprocess.run([args.zig, "wasm-ld", "Build/ocean.o", "--strip-all",
                    "--no-entry", "--allow-undefined", "--export-memory",
                    *(f"--export={name}" for name in names), "-o", "Build/ocean.wasm"],
                   cwd=root, check=True)
html = (src / "index.html").read_text(encoding="utf-8")
for name in ("models.js", "preview.js"):
    html = html.replace("/* " + name + " */", (src / name).read_text(encoding="utf-8"))
html = html.replace("__WASM__", base64.b64encode(wasm.read_bytes()).decode("ascii"))
(root / "TideLite-Demo.html").write_text(html, encoding="utf-8")
