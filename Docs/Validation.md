# 实现与验证记录

## 水面如何更新

[TideKernel.h](../TideLite/Source/TideLite/Public/TideKernel.h) 使用米和秒。[UE 适配层](../TideLite/Source/TideLite/Private/TideLiteOcean.cpp) 在世界厘米坐标与海面局部米坐标间转换。整个过程在游戏线程完成，网格更新频率独立于目标游戏帧率。若一帧超时，仅按实际经过时间推进一次。连续两次采样间隔超过 0.3 秒时重置动作追踪，避免低帧率或传送产生横跨屏幕的假尾迹。极短的接触仍可能漏采。

**基础海况**　每层求 `A sin(kx·x + ky·y + φ)`，波数模为 `2π/λ`，相位以深水重力波角频率 `√(9.81·2π/λ)` 乘速度倍率推进。利用和角公式分别计算行列的正余弦，单层三角函数调用量随边长线性增长，顶点组合仍是平方量级。外圈每侧加 8 行非均匀间隔的顶点，按采样间距衰减短波。

**局部交互**　每条事件只记录类型、锚点、朝向、幅度、年龄、寿命、传播速度和初始半径。年龄为 `t` 的事件按 `(1−t/寿命)²` 衰减。波环半径随时间线性增加，令 `q` 为到波峰的有符号距离除以波带半宽，使用紧支撑核 `(1−q²)²(1−5q²)`，在 `|q|≥1` 时截断。船迹用横向距离的绝对值生成对称波瓣，叠加纵向窗，旧事件锚在经过时的水面。交互在近场边缘的 3 格内渐隐，避免与远海断开。

**预算分两步执行**

1. 事件池满时，默认三档都给每类最多两个受保护的存量位置。类别缺席时其他类别可占满池。有新类别需要位置时，先淘汰超过保留量的类别中剩余幅度最小的记录。其他插入要胜过可淘汰的旧记录。保护单位是类别，同一类别内部仍会竞争。
2. 合成前，先求每个事件与细网格相交的整数包围框，按剩余绝对振幅排序。首轮争取每类先画一条放得下的完整记录，次轮按强度填剩余预算。两侧船迹属于同一记录，预算不足时整体跳过。以包围框访问数计费，包含环内空白和重叠。取舍随时间可能导致波环提前消失或闪动，尤其是多船密集转弯时。

**显示**　用邻点高度差构造法线。顶点色 RG 存法线 XY 重映射，B 存泡沫，A 存波峰亮度。材质用网格法线、顶点色、观察方向和太阳方向近似水色与高光。水面仅一段三角网格，索引在开始时创建。后续 [UpdateMeshSection](https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Plugins/ProceduralMeshComponent/UProceduralMeshComponent/UpdateMeshSection) 仍要交给引擎整片动态顶点数据。不开水体碰撞、透明折射、场景颜色采样或额外波场渲染目标。Epic 将 [Procedural Mesh Component](https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Plugins/ProceduralMeshComponent/UProceduralMeshComponent) 标作实验性功能，跨 UE 版本需要编译复核。

## 三档预算

| 档位 | 近场边长 / 间距 | 总顶点 | 水面三角形 | 目标更新 | 事件上限 | 每次局部访问上限 | 核心顶点数组 |
|---|---:|---:|---:|---:|---:|---:|---:|
| Economy | 25.6 / 0.40 m | 6,561 | 12,800 | 20 Hz | 16 | 2,400 | 128.1 KiB |
| Balanced | 30.72 / 0.32 m | 12,769 | 25,088 | 25 Hz | 28 | 6,200 | 249.4 KiB |
| Detail | 32 / 0.25 m | 21,025 | 41,472 | 30 Hz | 48 | 14,500 | 410.6 KiB |

按每个顶点 5 个 float 计算。另有 3,940 字节的 Ocean 状态及每发射器的跟踪数据。UE 的位置、切线、UV、颜色、索引、副本和 GPU 缓冲另计。以 Economy 为例，若位置、法线、UV 分别占 24、24、16 字节，颜色占 4 字节，则仅这四个 UE 数组每次就有约 436 KiB，20 次/秒约 8.5 MiB/s，尚未包括切线和额外复制。这是数据规模估算，不能当作实测总线流量。

每次更新开销约为 `O(B·V + S·B + E² + L)`，B 为波层数，V 为总顶点数，S 为跟踪组件数，E 为事件容量，L 为局部访问上限。另有每次发射最坏 `O(E)` 的入池判断。船在单次采样最多补 8 个最新位置。演员数量不设硬上限，远离玩家时可停用组件。核心不会逐帧申请堆内存，UE 的组件和渲染线程仍可分配。

## Windows 原生测试

机器为 Intel Core Ultra 9 275HX，Windows x64。Zig 0.13.0 的 C++ 前端，C++17，`-O3 -fno-exceptions -fno-rtti`。以下为本机一次运行。每档预热 200 次，随后用单调时钟记录 1,600 次。每次含 4 个物体轨迹、基础浪、事件处理、顶点高度、法线和泡沫。计时不涵盖 UE、游戏其他系统、内存上传或 GPU。没有使用这组结果推算手机 FPS。

| 档位 | 中位耗时 | P95 耗时 | 平均局部访问 | 峰值 |
|---|---:|---:|---:|---:|
| Economy | 0.0379 ms | 0.0436 ms | 1,983.3 | 2,400 |
| Balanced | 0.0784 ms | 0.0895 ms | 5,442.1 | 6,200 |
| Detail | 0.1168 ms | 0.1466 ms | 9,595.1 | 13,870 |

[原始输出](verify.txt) · [Verify.cpp](../Tests/Verify.cpp)。断言覆盖静止、迟滞、离水、停船消退、快船补点、传送、不同采样频率的事件间距、双侧对称、入水强于出水、左右划水、网格查询、相机移动、预算、法线与泡沫范围。断言总数包含大量逐顶点检查，不代表独立场景数。

## 分类保护的对照

[实验代码](../Tests/Competition.cpp) · [详细口径](RelatedWork.md) · [原始输出](competition.txt)

同一批候选事件、同一容量和访问上限。两组仅切换本原型的 `protect`。每组预热 3.2 秒，统计 16 秒，场内各类一直有有效候选。表中覆盖率指**四类独立探测区同时存在至少 1 mm 高度变化的更新占比**，只衡量信号保留。没有对其他开源插件做跨引擎跑分。

| 档位 | 船数 | 仅按强度 | 分类保护 | 平均局部访问，强度 → 保护 |
|---|---:|---:|---:|---:|
| Economy | 1 | 83.1% | 95.3% | 1,817.3 → 1,845.1 |
| Economy | 4 | 0.0% | 95.3% | 1,205.0 → 1,311.8 |
| Balanced | 1 | 95.0% | 95.0% | 5,990.1 → 5,990.3 |
| Balanced | 4 | 1.5% | 95.0% | 4,034.1 → 3,955.5 |
| Detail | 1 | 95.8% | 95.8% | 10,705.3 → 10,705.3 |
| Detail | 4 | 70.0% | 95.8% | 14,172.2 → 13,982.8 |

低档四船时，按船、海豚、箱、人分别统计，强度组为 100%、35.3%、0%、39.7%，保护组为 100%、95.3%、100%、100%。四类同时出现的改善主要来自保护木箱等弱事件，平均局部访问增加 8.9%。中高档单船几乎没有差别。信号在某个顶点达到 1 mm 不代表人眼一定可见。测试没有度量保留更多类别导致的单艘船尾迹长度损失、视觉闪动或真实场景遮挡。

## 复现

在项目根目录运行。原生测试只需 C++17。下例用 Zig 0.13，也可替换为 clang++ 或 g++。Windows 使用 PowerShell。

```powershell
New-Item -ItemType Directory -Path Build -Force
zig c++ -std=c++17 -O3 -fno-exceptions -fno-rtti -ITideLite/Source/TideLite/Public Tests/Verify.cpp -o Build/Verify.exe
zig c++ -std=c++17 -O3 -fno-exceptions -fno-rtti -ITideLite/Source/TideLite/Public Tests/Competition.cpp -o Build/Competition.exe
.\Build\Verify.exe
.\Build\Competition.exe
```

浏览器演示已内嵌 WebAssembly，不需要安装工具即可打开。若修改核心或模型，可用 Python 3、Node.js 和 Zig 重建。

```powershell
node Tools/bake_models.js --check
python Tools/build_preview.py
node Tests/Preview.js
```

模型变化后先去掉 `--check` 生成新的 UE 网格数据。演示测试直接读取离线文件里的 WebAssembly，三档均已验证四类都有非零响应、事件到期清空、查询与网格一致及访问不超限。浏览器已检查全景、四个跟随视角、窄屏布局、全关反馈和高度差显示。诊断视图会额外计算基础浪作相减，UE 运行时不执行这一步。

另用 Zig 验证过 ARM64 Linux 目标文件。0.2 版已通过 Android NDK r27c 交叉编译、UE 5.9 Windows 模块和材质编译。详见[引擎实测与真机复测](FieldTest.md)。尚无安卓真机或 iOS 性能数据。

## 真机验收建议

1. 在项目实际渲染路径上先用 Economy。固定相机、屏幕分辨率、亮度、设备供电条件和同一批输入。依次记录无水面、仅基础浪、单船四类交互、四船四类交互四组。区分示例模型开销和海面本身。
2. Development 包查看 `stat unit`、`stat unitgraph`、`stat RHI`，支持时用 `stat GPU`。Unreal Insights 搜索 `TideLite_Update`、`TideLite_Compose`、`TideLite_Mesh`。后者只覆盖游戏线程准备和提交，渲染线程与 GPU 另查。参考 [Epic 移动渲染优化](https://dev.epicgames.com/documentation/en-us/unreal-engine/optimization-and-development-best-practices-for-mobile-projects-in-unreal-engine?application_version=5.6)。
3. 每组先预热，再采集稳定时段，持续运行至少十分钟检查温升降频。记录机型、系统、图形 API、分辨率、P50/P95 帧时间、游戏线程、渲染线程、GPU、内存和闪动。30 FPS 的整帧预算约 33.3 ms，60 FPS 约 16.7 ms，需给其他系统留足余量。
4. 若网格提交占用过高，优先降低更新频率、减少近场格数或评估自定义顶点缓冲。若全屏像素着色占用过高，按[材质说明](Material.md)去高光并检查平台统计。若弱波被覆盖，先比较同机位下静水与真实海况，再调组件强度。不同平台选择需实测，参见 [Epic 移动端性能分档](https://dev.epicgames.com/documentation/en-us/unreal-engine/performance-guidelines-for-mobile-devices-in-unreal-engine)。
