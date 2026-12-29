# TideLite · UE 交互海面

A mobile-oriented Unreal Engine 5.9 ocean plugin with configurable waves, boat wakes, dolphin breaches, floating crates and swimming strokes. Includes a WebAssembly demo and a separate Android GLES benchmark.

[核心算法](TideLite/Source/TideLite/Public/TideKernel.h) · [引擎测试](Docs/FieldTest.md) · [公开方案对比](Docs/RelatedWork.md) · [安卓测试程序源码](AndroidProbe)

![UE 5.9 Windows ES 3.1 移动预览](Docs/UE59/Frames/Tide_overview_0.png)

TideLite 用可调的解析波叠加出海面，再把物体行为转换为局部波浪事件。演示中，船尾留下两道向外分开的尾迹，海豚出水先下陷、落水再抬升，木箱随升沉带起弱波，泳者在身体两侧交替激起波环。

**如何在固定预算下保留微弱波纹**　事件池按行为种类预留少量位置，合成时优先为各类选一条能完整绘制的事件，再把剩余预算分给强度高的事件。快艇的左右两道尾迹一起保留或一起跳过。这个策略旨在减轻强尾迹对木箱和划水波纹的挤占。[多船对照实验](Docs/RelatedWork.md)记录了适用条件和代价。

## 快速开始

- **直接看效果**　下载并解压仓库，在浏览器打开本地 [TideLite-Demo.html](TideLite-Demo.html)，无需服务器。切换四个视角，选择静水并打开高度差。橙色表示抬升，青色表示下陷。
- **检查 UE 画面**　打开本地 [Docs/UE59/index.html](Docs/UE59/index.html)，拖动分界线比较同一机位、同一时刻开启和关闭反馈的 7 对原始截图。
- **运行 UE**　在 Windows 安装 UE 5.9、适用的 C++ 工具链和 Windows SDK。保留仓库目录结构，建议使用简短英文路径。用 PowerShell 7 在根目录执行下列两条命令。进入游戏时自动创建场景。

```powershell
pwsh -File Tools/TideLab.ps1 -Mode Build
pwsh -File Tools/TideLab.ps1 -Mode Preview
```

## 已验证的范围

运行环境为 UE 5.9.0 Windows 移动预览，D3D11 ES 3.1，1280 × 720。四组静水测试开启时均测到网格位移，关闭后全部归零。将游戏限制为 30 FPS，经济档水面维持约 20 Hz，单次游戏线程更新 P95 为 0.606 ms。详见[配置和原始记录](Docs/FieldTest.md)。

**Android 真机性能待验证。** [独立 GLES 测试程序](AndroidProbe)复用水面内核、轨迹与模型，提供交互对照和五阶段性能测试。它不包含 UE 运行时。本仓库提供源码和构建工具，不分发预编译的 DLL、SDK、NDK、签名密钥或 APK。

## 项目结构

- `TideLite/` 是 C++ 运行时源码插件，已用 UE 5.9 编译。生产用 `ATideLiteOcean` 和 `UTideLiteSourceComponent`。演示用 `ATideLiteShowcase` 自带四个低多边形示意模型与运动轨迹。旧版 UE 需要在目标版本中重建材质并重新验证。
- [TideKernel.h](TideLite/Source/TideLite/Public/TideKernel.h) 负责基础浪、交互发射、预算筛选、网格高度、法线、泡沫和查询。C++ 测试与浏览器共用这份源码。演示使用 WebAssembly、WebGL 和额外的细波光照、接触阴影，视觉效果与 UE 的简化材质有差别。
- `TideLab/` 是完整的 UE 5.9 C++ 测试工程，通过 `AdditionalPluginDirectories` 引用同级源码。保留目录层级。旧项目接入插件可以按照下文操作。
- `AndroidProbe/` 是 ARM64 安卓独立对照程序，使用与 UE 相同的波浪模拟、事件分配和示例模型。按「跑分」先做五次画面验证，再跑五个性能阶段。独立的 CPU 核心测试见 [AndroidCore](Docs/AndroidCore.md)。

## 在 UE 中先跑示例

1. 关闭编辑器。把整个 [TideLite](TideLite) 文件夹复制到项目的 `Plugins`，确保路径是 `项目/Plugins/TideLite/TideLite.uplugin`。使用能编译 C++ 的 UE 项目。纯蓝图项目可先添加一个空的 C++ 类。
2. 在项目的 `.uproject` 现有 `Plugins` 列表中启用 `{ "Name": "TideLite", "Enabled": true }`，或在插件面板中启用。生成项目文件，编译 Development Editor。插件声明依赖 Procedural Mesh Component，不需要 Epic Water 或 Niagara。
3. 编辑器启用 **Python Editor Script Plugin** 并重启。用「文件 → 执行 Python 脚本」运行 [create_mobile_material.py](Tools/create_mobile_material.py)。生成的材质和细纹数据位于项目的 `Content/TideLite`。只在创建资产时用到 Python。也可按[材质说明](Docs/Material.md)手工创建。
4. 在无地面遮挡的空关卡放一个 **Tide Lite Showcase**，位置 (0, 0, 0)，旋转归零、缩放为 1。把 `M_TideLite` 指定给 **Water Material**，把 `M_TideLiteProps` 指定给 **Prop Material**。不要在同一位置再放另一片海面。
5. 建议从 (0, 1200, 1700) cm 朝原点看，Pitch 约 −55°、Yaw −90°、水平视野约 62°。在编辑器选 **Simulate**，或给 Camera Actor 设置 Auto Activate for Player 0 再 Play。网格在 BeginPlay 创建，编辑时看不到运行时海面。保存关卡以保留材质引用。
6. 在 Details 看 `Active Events`、`Local Visits`、`Skipped Events`。把 Height Scale 调至 0，基础海浪消失后应仍有四类扰动。示例默认 Balanced，正式海面默认 Economy。模型只展示刚体轨迹，UE 示例中的海豚尾鳍和泳者四肢是固定姿势，浏览器另有肢体动画。

## 接入自己的船和角色

正式场景放一个 **Tide Lite Ocean**，赋予水面材质。其 Z 为平均海拔，XY 是静止参考点。只用 **Follow Target** 跟随玩家或船，避免移动、旋转或缩放海面 Actor。交互细节区随目标按整格移动。没有目标时以海面 Actor 为中心。

给每个物体添加一个 **Tide Lite Source Component**，设置 **Body**，把组件放在实际接触水面的位置。只有一片海时会在 BeginPlay 自动查找。多片海、后生成的海面或流式加载时，显式设置 Ocean 或调用 `Bind Ocean`。传送、切换角色或突变海况后可调用 `Reset History`。

| Body | 推荐位置和动作 | 反馈 |
|---|---|---|
| Boat | 船体中线与设计水线的交点，示例船长约 4.3 m | 水平速度超过 0.35 m/s 后按路程发射。成对斜向波瓣向两侧离开，转弯后旧轨迹保留，停船后衰减。 |
| Dolphin | 躯干中点，轨迹从水下穿过水面再落回 | 以局部基础浪为水线，采用 ±5.5 cm 迟滞。出水先下陷，落水先抬升。同速时落水更强，扩散更久。 |
| Crate | 箱体设计水线，保留真实漂移和浮沉 | 用相对水线的升沉速度与水平速度激起弱环。与水面完全同步且水平静止时不持续发波。 |
| Swimmer | 胸前水线 | 按游速交替触发两侧波环。精确绑定时关闭 Automatic Strokes，在左右手入水的 Anim Notify 中调用海面的 `Stroke At`，传入手掌 Socket 世界位置与强度。支持原地划水。 |

- `Strength` 为 0–3，`Size Scale` 为 0.5–2。后者改变接触范围、发射间距或波环初始半径，适合小船和角色。大型船舶需重新标定发射尺度。组件停用后不再注入新事件。
- `Ambient Height` 返回世界 Z，单位 cm，只含基础浪，可供游戏侧做简易浮动。木箱可用蓝图在 Tick 中将当前 Z 通过 FInterp To 追向该值加吃水偏移，插值速度从 3–5 开始调。仅在游戏允许直接修改物体位置时使用，物理刚体宜由独立浮力系统驱动。
- `Sample Surface` 在近场按实际三角形插值，含当次获准绘制的交互波，适合视觉对齐。超出近场返回 false 并给出解析基础浪高度。别把含自身涟漪的高度直接回写到发射器，容易自激。专用服务器跳过模拟与绘制，不能用此插件作联机权威物理。
- 本插件根据物体运动改变水面，也提供高度查询。完整浮力、船舶操纵、游泳动画及碰撞由游戏提供。

## 海况调节

`Waves` 最多取前 8 层。每层可设振幅和波长（cm）、传播方向和初相（°）、相速倍率。振幅是相对平均水位的单边高度。单一正弦波从谷到峰为两倍振幅，多层瞬时波高由相位决定。默认四层为 16、8、4.2、2.2 cm，波长分别为 12、6.6、3.8、2.4 m。

| 演示海况 | Height Scale | Wavelength Scale | Direction Offset | 主浪振幅 |
|---|---:|---:|---:|---:|
| 静水 | 0 | 1 | 0° | 0 cm |
| 微浪 | 0.75 | 1 | 0° | 12 cm |
| 涌浪 | 2.5 | 1.75 | −43° | 40 cm |
| 风浪 | 3.375 | 0.75 | +51° | 54 cm |

`Time Scale` 只控制基础浪相位推进。最短有效波长限制在 4 个近场网格间距，避免明显欠采样。极短陡浪不会翻卷。运行时可用蓝图平滑调整振幅，直接大幅改变方向或波长会造成相位跳变。

## 适用边界

适合以玩家为中心的近海互动和俯视、第三人称游戏。每片海只有一个高细节区域，远海用同一网格向外拉伸并渐平，有实际边界。近场之外不呈现互动。波浪线性叠加，没有岸线反射、遮挡、绕射、守恒流体、浪花粒子或水下渲染。强海况下物体可能被波峰遮住。演员数量仍会影响采样时间，事件预算只限制局部写入。

主要移动端风险是引擎每次提交整片动态网格、全屏像素成本及较低更新频率造成的顿挫。先按[验证记录](Docs/Validation.md)做实机 A/B，再决定是否提高档位。

## 许可

本项目的原创代码、文档和示例采用 [MIT + NO CLAUDE 1.0](LICENSE)（`LicenseRef-MITNC-1.0`）。再分发时请保留版权声明和许可全文，遵守第 2 条对 Anthropic 等主体的限制。Unreal Engine、引擎资源和第三方内容仍受各自的许可条款约束。
