# TideLite 海水材质

TideLab 预置了三份 UE 5.9 材质和一张数据纹理。默认的 `M_TideLiteSurf` 通过一张 256 × 256 的循环数据纹理加强波面明暗和泡沫破碎感。红色通道调节波光，绿色通道乘在已有泡沫上。脚本在编辑器内生成数据，运行时材质图只显式采样一次。静水测试将几何基础浪调至零，仍保留微表面细纹。想省去这次采样，可在 TideLab 启动参数加 `-TideSimple`，或给海面指定下文的 `M_TideLite`。

UE 5.9 编辑器 RHI 报告的完整着色器统计见[构建日志](UE59/build.log)。简化版的像素着色器为 108 条指令，增强版为 119 条。材质图的显式采样数和完整着色器统计不同。实际成本需要在目标手机上测量。

## 在 UE 编辑器中生成

1. 启用 **Python Editor Script Plugin**，按提示重启编辑器。打开项目，等资源扫描完成并退出播放模式。[Epic 的编辑器脚本说明](https://dev.epicgames.com/documentation/en-us/unreal-engine/scripting-the-unreal-editor-using-python)介绍了脚本入口。
2. 用 **文件 → 执行 Python 脚本**（File → Execute Python Script）选择 [create_mobile_material.py](../Tools/create_mobile_material.py)。脚本只在编辑器运行，生成并保存 `/Game/TideLite/M_TideLite` 和 `/Game/TideLite/M_TideLiteProps`。逐个跳过已存在的同名资产。若创建中途报错，检查输出日志和新资产，换一个资产名再试可保留旧版本。
3. 等着色器编译完成，打开材质检查错误。把 `M_TideLite` 赋给海面的 Water Material。使用示例时还要把 `M_TideLiteProps` 赋给 Prop Material。后者是把 Vertex Color 的 RGB 直接接到 Emissive Color 的不透明 Unlit 材质。保存关卡，使打包时有明确的资产引用。移动端运行时无需 Python。

脚本沿用传统 Surface / Unlit 根节点。UE 5.9 新建项目通常启用 Substrate，仍可沿用此图。引擎会在编译时转换，无需永久转换资产或改动渲染路径。参考 [Epic 的 Substrate 迁移说明](https://dev.epicgames.com/documentation/unreal-engine/overview-of-substrate-materials-in-unreal-engine)。从旧项目升级时请保留原有项目设置。

## 命令行生成与验证

在 PowerShell 中，把下列示例的引擎目录改为实际值，从 TideLite 交付包根目录运行。自有工程请另行替换 `$project`。项目需已启用 Python 插件，编辑器模块已能加载。

```powershell
$editor = 'C:\Program Files\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$project = (Resolve-Path -LiteralPath '.\TideLab\TideLab.uproject').Path
$script = (Resolve-Path -LiteralPath '.\Tools\create_mobile_material.py').Path
& $editor $project -run=pythonscript "-script=$script" -AllowCommandletRendering -unattended -nosplash -nosound
```

- 在 UE 5.9 中，[Recompile Material](https://dev.epicgames.com/documentation/en-us/unreal-engine/BlueprintAPI/MaterialEditing/RecompileMaterial) 会等待当前着色器编译完成，返回错误列表。命令行要保留 `-AllowCommandletRendering`，不能与 `-NullRHI` 一起使用。新建资产返回编译错误或自发光连接丢失时，脚本会在保存前报错。
- 查看项目 `Saved/Logs`。每个新建材质都应有 `TideLite editor RHI` 和 `TideLite saved` 两条记录。若看到 `left existing asset unchanged`，该次执行跳过了同名资产，也没有重新验证它。日志列出当前编辑器渲染后端的代表性顶点与像素着色器指令、纹理采样数。某些后端不提供指令统计，返回 0 不代表该着色器无开销。
- [UE 5.5](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/MaterialEditingLibrary?application_version=5.5) 和 [UE 5.6](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/MaterialEditingLibrary?application_version=5.6) 的 `recompile_material` 返回空值。此时脚本仅提示检查编译结果，请在材质编辑器确认。
- 上述记录无法确认 Android 平台的指令数或 GPU 耗时。先检查目标平台着色器编译及 Cook 日志，再把材质随关卡打包到具体设备上测试。

## 手动搭建与调色

新建 **Surface / Opaque / Unlit** 材质，关闭 Two Sided，从上方观察海面。下表均为线性 RGB。前五项是颜色，最后一项是从水面指向太阳的非零世界空间向量。可在材质实例中修改。

| 向量参数 | 默认值 | 用途 |
|---|---|---|
| Trough | 0.004, 0.035, 0.085 | 波谷 |
| Crest | 0.013, 0.255, 0.284 | 波峰 |
| Sky | 0.25, 0.55, 0.73 | 掠射角天空色 |
| SunTint | 0.83, 0.77, 0.62 | 高光颜色和强度 |
| Foam | 0.75, 0.91, 0.94 | 泡沫 |
| SunDirectionWS | 0.78, 0.21, 0.59 | 太阳方向，独立于关卡灯光 |

按下式连接标准节点即可。每次平方都用 Multiply 的两个输入接同一根线。波面网格已经提供法线和位移，Normal 和 World Position Offset 留空。只接 Emissive Color。

```text
water    = Lerp(Trough, Crest, VertexColor.A)
rim      = OneMinus(Saturate(DotProduct(PixelNormalWS, CameraVectorWS)))
sea      = Lerp(water, Sky, rim * rim)
align    = DotProduct(ReflectionVectorWS, Normalize(SunDirectionWS))
glint    = Saturate((align - 0.92) * 12.5)
glint2   = glint * glint
surface  = sea + SunTint * (glint2 * glint2)
Emissive = Lerp(surface, Foam, VertexColor.B)
```

材质仅使用[顶点色](https://dev.epicgames.com/documentation/en-us/unreal-engine/constant-material-expressions-in-unreal-engine?application_version=5.6#vertexcolor)的 A、B 两个标量和[世界空间向量](https://dev.epicgames.com/documentation/en-us/unreal-engine/vector-material-expressions-in-unreal-engine?application_version=5.6)。顶点色各通道按线性数据传入，避免 sRGB 转换。普通预览球若没有顶点色且默认读取白色，预览会全部显示泡沫色。请在真实海面网格上复核。

## 移动端取舍

简化版材质图没有显式纹理采样、折射、场景颜色或深度读取。水面不透明，从水下看不到正面，不能透视水下物体。天空和太阳都是颜色近似，不会自动反射船只或投射实时阴影。昼夜变化时可通过动态材质实例更新参数。

先在材质编辑器的 **Platform Stats** 检查目标平台编译结果，再在真机对比相同机位的 GPU 耗时。若全屏水面受像素开销限制，可把最后一个 Lerp 的首个输入从 `surface` 改为 `sea`，去掉高光计算。更低档可接 `water`，仅保留波峰渐变和交互泡沫。
