# TideLite 0.2　引擎验证与安卓复测

[七组 UE 画面对照](UE59/index.html) · [Android 源码](../AndroidProbe) · [构建记录](UE59/build.log) · [ADB 检查](UE59/NoDevice.json)

**结论**　四种行为在 UE 5.9 的 Windows 移动预览中都改变了实际水面网格和画面。建议先以经济档做真机验证。安卓帧率、设备发热、显存和 GPU 耗时仍无实测数据，当前无法承诺具体手机能稳定运行在 30 或 60 FPS。

![UE 5.9 Windows 移动预览](UE59/Frames/Tide_overview_0.png)

## 四种交互怎样验证

相同的示例轨迹、相机和经济档网格，使用 `-benchmark -fps=60` 分两轮重放。一轮注入交互，一轮解绑水面源。每项近景把基础波振幅设为零，保留微表面纹理。每次水面提交后，检查 UE 程序网格组件保存的顶点位置。5 秒内每类采集 100 次更新。只要任一顶点离开零水位至少 1 毫米，就计作一次响应。四项关闭反馈时均为 0/100，开启后均未记录其他类别的写入。

| 行为 | 响应次数 | 5 秒内最低 / 最高 cm | 核查结果 |
|---|---:|---:|---|
| [快艇](UE59/Frames/Tide_boat_0.png) | 94 | −4.78 / +13.47 | 同一次更新内，船后 0.8–3.5 米、两侧距中线超过 0.25 米处均测到高于静水面 3 毫米的波峰 |
| [海豚出水](UE59/Frames/Tide_dolphin_0.png)、[入水](UE59/Frames/Tide_dolphin_1.png)、[扩散](UE59/Frames/Tide_dolphin_2.png) | 76 | −11.21 / +24.14 | 第一次出水约在 0.083 秒，局部下陷 11.21 厘米。入水约在 1.700 秒，局部抬升 24.14 厘米 |
| [漂浮木箱](UE59/Frames/Tide_crate_0.png) | 99 | −9.08 / +8.81 | 升沉和漂移引起短波，泡沫顶点值峰值 0.145，远景中较淡 |
| [泳者](UE59/Frames/Tide_swimmer_0.png) | 99 | −4.51 / +10.40 | 10 次自动划水、9 次换侧，每次都在相应波环附近测到正波峰 |

[开启日志](UE59/fixedOn.log) · [关闭日志](UE59/fixedOff.log) · [像素对照](UE59/pixels.csv) · [另一次按实际时间推进的日志](UE59/shots2.log)

海豚和泳者按事件的出生时间去重，在预计波环半径两侧约 0.22 米取样。上表用同一组截图对应的日志。实际时间推进时采样相位略有差异，例如第一次海豚出水下陷 12.13 厘米。图像对照统计同一像素任一 RGB 通道相差至少 8 级的数量。结果包含波面遮挡物体的变化，不能换算成波浪面积或物理精度。总览保留微浪，只截图，没有做全局静水判定。

示例用程序轨迹驱动低多边形模型。木箱没有求解刚体浮力，泳者按游速自动发射左右波环，四肢没有骨骼动画。真实角色可以关闭自动划水，改用动画通知触发 `Stroke At`。本测试验证水面对动作的响应，未验证物体受水流反向推动或水下可见性。

## UE 性能数据

UE 5.9.0 CL 61469031 Development Editor，Windows 11，Core Ultra 9 275HX，RTX 5080 Laptop，D3D11 ES3.1，着色器平台 `PCD3D_ES3_1`，1280 × 720、离屏、关闭垂直同步、Mobile HDR 关闭。按仅模型、基础海浪、经济、均衡、精细的顺序运行。第一轮不限帧，每组预热 5 秒再测 20 秒。后两轮将 UE 限制在 30 FPS，每组预热 3 秒再测 12 秒。采集期间不截图，也不扫描网格。

| 阶段 | 目标 Hz | 不限帧 P50 / P95 ms | 30 帧上限 P50 / P95 ms | 30 帧上限实测 Hz | 30 帧上限同时覆盖四类 / 总更新 |
|---|---:|---:|---:|---:|---:|
| 仅模型 | — | — | — | — | — |
| 经济档仅基础浪 | 20 | 0.268 / 0.388 | 0.411 / 0.473 | 20.0 | 0 / 241 |
| 经济档四类 | 20 | 0.287 / 0.376 | 0.515 / 0.606 | 20.0 | 193 / 240 |
| 均衡档四类 | 25 | 0.448 / 0.640 | 0.866 / 0.978 | 25.0 | 242 / 300 |
| 精细档四类 | 30 | 0.731 / 0.921 | 1.122 / 1.534 | 30.0 | 290 / 361 |

P50 和 P95 以**发生水面更新的单次耗时**为单位。游戏线程计时包含模型位姿、源追踪、波场、顶点转换和组件提交。未计入渲染线程完成时间和 GPU 执行时间。仅模型阶段保留同一组示例物体运动，不提交水面。FPS 由游戏线程 Tick 的间隔求出，离屏且有帧率限制，无法代表显示器呈现频率。

[不限帧记录](UE59/PreviewStats/report.md) · [限制 30 帧](UE59/CappedStats/report.md) · [限制 30 帧并改用简化材质](UE59/SimpleStats/report.md)

- 主表使用增强材质。简化材质在相同 30 帧上限下，三档单次更新 P95 为 0.662、0.881、1.337 ms。各组只运行一次，环境与时钟不同，CPU 时间不反映材质的 GPU 成本。没有据此认定哪份材质在手机上更快。
- 30 帧上限下经济档记录 360 次预算跳过，指未入选的事件在不同更新中累计被跳过的次数。局部访问峰值为 2,400，未突破上限。船、箱、泳者分别命中 240 次，海豚命中 193 次。海豚动作有间歇。计数只说明该类有事件参与合成。预算紧张时弱波可能提早消失。
- 15 个阶段均从原始 CSV 复算通过。原始数据与对应日志在三个统计目录，日志只保留环境、阶段和事件行，CSV 路径改为同目录文件名。UE 预览记录了引擎 BufferVisualization 调试材质编译回退。交付水面和模型均实际渲染，未见 TideLite 材质回退。旧的输入配置曾报告空玩家输入，加入 Enhanced Input 配置后复测该错误已消失。

## 安卓验证到哪一步

测试环境使用 Android SDK 36、Build Tools 36.0.0、Platform Tools 37.0.3、CMake 3.22.1、NDK r27c。已用官方工具登记授权的 Android SDK 许可。Epic 启动器多次提交并重启后依然没有出现 Android 模块下载任务。UBT 检查 `TideLab Android Development -architecture=arm64` 报错缺少 Android 目标文件。[Epic 安装说明](https://dev.epicgames.com/documentation/unreal-engine/install-unreal-engine?lang=en-US)将目标平台组件与 SDK 分开列出。**没有生成 UE 版 Android 包**。ADB 未列出授权手机，没有在设备上安装或运行应用。

### 构建独立测试程序并在手机上运行

1. [TideLite Probe](../AndroidProbe) 是独立的 ARM64 测试程序，包名 `org.tidelite.probe`，支持 Android API 28 起、OpenGL ES 3.0。与 UE 共用 C++ 水面内核、轨迹参数与模型。GLES 使用独立着色器和顶点缓冲，不包含 UE 运行时。通过了 [JNI、签名、清单、16 KiB 对齐与 ABI 检查](UE59/APK-verification.txt)，未声明 Android 权限。使用本地测试签名，重新构建会生成不同签名。
2. 在已授权的测试机上安装一次。横屏进入全景，选择快艇、海豚、木箱或泳者会切到静水近景。用「反馈开 / 关」重放同一条轨迹。可以切换三档密度和四种振幅。大浪会遮挡部分小物体。
3. 点「跑分」先进行 5 个画面对照，再自动执行 5 个阶段，每阶段预热 10 秒、计时 30 秒。保持应用在前台。结果直接显示在手机上。若使用下方的 ADB 采集命令，脚本会自动重启该包并触发同样的测试，无需再点按钮。
4. 测试先在最大 384 × 216 的 GL 视口内用同一轨迹比较关和开的颜色缓冲，检查关闭时零位移、开启时仅有当前类别并且有正负位移和像素变化。只读应用自己的画面。随后恢复全分辨率并预热。五次回读均在计时区间之外。
5. [在 Windows ANGLE 复验的记录](UE59/GLES/compare.txt)显示快艇、出水、入水、木箱、泳者各有 12,380、4,436、3,833、12,818、20,202 个像素达到差异阈值，每组共 82,944 像素。[独立渲染器画面](UE59/GLES/scene2.png)来自 Windows Intel Graphics、ANGLE ES 3.0 的离屏缓冲，使用同一 `render.cpp`，替换了平台桥接和计时。未运行 Android Activity、系统合成器或手机驱动。

以下示例以 Windows 为例。需要 Python 3、配置好 JAVA_HOME 的 JDK、设置 ANDROID_HOME 的 SDK 36、Build Tools 36.0.0 和 NDK r27c。在项目根目录执行命令，安装前先确认设备列表中只有目标设备，且状态为 `device`。如果只想在手机上手动查看，无须使用采集脚本。

```powershell
python -B Tools/BuildProbe.py --sdk $env:ANDROID_HOME
$adb = Join-Path $env:ANDROID_HOME "platform-tools/adb.exe"
& $adb devices -l
& $adb install .\Build\Probe\TideLite-Probe.apk
python -B Tools/AndroidRun.py --probe --adb $adb --out Build/PhoneRun01
```

采集只读取当前进程的标记日志，不清空 logcat。它会记录设备、屏幕、可获得的电池温度和系统热状态，并生成 `report.json`、`report.md` 和 `tide.log`。重复测试换用新的输出目录。多部手机时安装命令加 `-s 设备序列号`，采集命令加 `--serial 设备序列号`。电池温度不能直接当作芯片温度。独立程序按 GL 回调采样，更新包含 CPU 计算、顶点上传提交及高度极值统计，不包含绘制完成等待。

**建议的真机验收**　首次先核对五次开关对照，再看经济档更新是否接近 20 Hz、所有物体是否分别有命中。以相同分辨率和供电条件连续复测三次，观察末轮的帧间隔 P95/P99、温升及热状态。对 30 FPS 和 60 FPS 目标，分别参照整帧 33.3 和 16.7 ms 的预算。最终判断需在 UE 手机上补测渲染线程、GPU 帧时间和内存。独立程序只用于定位问题。

## 如何复现

保留 `TideLab` 与 `TideLite` 的同级目录。在 PowerShell 中运行。引擎若不在默认位置，加 `-Engine "D:\UE_5.9\Engine"`。从源码构建需要 UE 5.9 可用的 MSVC 和 Windows SDK。建议将压缩包解到简短英文路径，本机中文路径曾触发编译器响应文件编码错误，本次构建通过临时英文目录连接解决。

```powershell
pwsh -File Tools/TideLab.ps1 -Mode Build
pwsh -File Tools/TideLab.ps1 -Mode Preview
pwsh -File Tools/TideLab.ps1 -Mode Shots
pwsh -File Tools/TideLab.ps1 -Mode Bench
pwsh -File Tools/TideLab.ps1 -Mode Bench -Cap 30 -Warmup 3 -Seconds 12
pwsh -File Tools/TideLab.ps1 -Mode Bench -Cap 30 -Warmup 3 -Seconds 12 -Simple
```

Shots 写入 `TideLab/Saved/Screenshots/WindowsEditor`，重复执行会覆盖该目录的同名测试图。归档原图在 `Docs/UE59/Frames`。Bench 自动保存和复算本次 CSV。若没有 pwsh，可用 Windows PowerShell，路径及脚本编码需兼容 UTF-8。

```powershell
python -B Tests/check_interactions.py
.\Tests\CompareUE.ps1 -Directory Docs/UE59/Frames
python -B Tests/test_run_stats.py Docs/UE59/PreviewStats/bench.log Docs/UE59/PreviewStats
python -B Tests/test_run_stats.py Docs/UE59/CappedStats/bench30.log Docs/UE59/CappedStats
python -B Tests/test_run_stats.py Docs/UE59/SimpleStats/simple.log Docs/UE59/SimpleStats
python -B Tests/test_android_run.py
```

重新生成独立 APK 可用 `python -B Tools/BuildProbe.py`，需要 SDK、NDK 和 JDK。可用 `--sdk`、`--ndk`、`--jdk` 指向单独安装的工具。只测算法的两项 Android ELF 测试详见 [AndroidCore](AndroidCore.md)。

UE Android 模块补齐且目标 SDK、Java 和 Gradle 环境就绪后，可试 `pwsh -File Tools/TideLab.ps1 -Mode Android`。该打包分支因缺少模块尚未验证。UE 包名为 `org.tidelite.lab`，启动后自动跑五个阶段。安装 UE 包后用 `python -B Tools/AndroidRun.py --adb $adb --out Build/PhoneUE01`，不要带 `--probe`。
