# Android 原生核心验证

没有 UE 安卓包时，仍可在 ARM64 手机上独立测试水面算法。两项测试直接编译 [TideKernel.h](../TideLite/Source/TideLite/Public/TideKernel.h)，不加载 UE。它们能检查高度变化和 CPU 时间，无法测出游戏帧率、GPU 耗时、网格上传或实际画面。

## 只编译

在项目根目录用 Windows PowerShell 运行。需要 Python 3 和 Windows 版 Android NDK r27c。

```powershell
python -B Tools/AndroidCore.py
```

默认查找 `Build/Android/ndk/27.2.12479018`。安装在别处时追加 `--ndk "D:\Android\Sdk\ndk\27.2.12479018"`，指向包含 `source.properties` 的目录。

本次已用 NDK 27.2.12479018 的 Clang 18.0.3 在 Windows 上编译和链接两个程序，目标为 `aarch64-linux-android28`。两者的 `llvm-readelf` 检查均通过，类型为 ELF64 AArch64 PIE，加载器为 `/system/bin/linker64`，四个 LOAD 段均按 16 KiB 对齐，仅依赖 libc、libm 和 libdl。输出在 `Build/AndroidCore/`，包含两个程序、`build.json` 编译记录与两个 `.readelf.txt`。这一步没有调用 ADB，也未生成手机性能数据。

构建依据见 Android 官方文档的 [Clang 交叉编译](https://developer.android.com/ndk/guides/other_build_systems)、[静态链接 libc++](https://developer.android.com/ndk/guides/cpp-support) 与 [16 KiB 段对齐](https://developer.android.com/guide/practices/page-sizes)。

## 在手机上运行

连接一部已授权 USB 调试的 ARM64 安卓手机，系统须为 API 28 或更高。以下命令先重编译并核验，再推送和执行。ADB 在 PATH 内时可省略 `--adb`。检测到多个设备时需用 `--serial` 指定目标。

```powershell
python -B Tools/AndroidCore.py --run --adb "D:\Android\Sdk\platform-tools\adb.exe"
```

脚本复用 [AndroidRun.py](../Tools/AndroidRun.py) 的真机筛选规则，不安装应用。每次在 `/data/local/tmp` 下新建随机专属目录，结束时仅清理本次的两个文件及空目录。设备策略禁止执行、程序报错或输出不完整时返回非零。连接中断可能导致清理失败，确切路径保存在该次的 `run.json`。

结果按轮次存入 `Build/AndroidCore/run-*/`。先看 `run.json` 的 `complete` 和设备信息。温度来自电池，热状态取自系统，读不到时记为 null。

- `Verify.txt` 包含断言结果和三档 `p50_us`、`p95_us`。每档预热 200 次，记录 1,600 次，单位为单次算法更新的微秒数。
- `Competition.txt` 是三档单船与四船的对照。按船、海豚、木箱、泳者的顺序读取 `>=1mm%`。四个独立探测区同时达到 1 毫米高度差的更新占比见 `all4%`。这能验证信号是否保留，画面质量仍需在 UE 中查看。
