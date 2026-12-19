# 公开方案对照与创新边界

多艘快艇连续产生尾迹，海豚恰好入水，旁边的木箱和泳者只激起微弱涟漪。**在固定计算预算下，怎样让玩家仍能看清这四种动作引起的水面变化？**

## 已有方案做到了什么

| 参考实现 | 可以核对的做法 | 对本原型的启发 |
| --- | --- | --- |
| UE [MobWater](https://github.com/Vaei/MobWater) · [MIT](https://github.com/Vaei/MobWater/blob/main/LICENSE) | 作者将其定位为移动前向渲染插件，仓库标明尚未正式发布。其[交互文档](https://github.com/Vaei/MobWater/blob/main/docs/ripples.html#L19-L29)描述了跟随相机的两张 256×256 渲染目标，按 60 Hz 推进波动方程，每步优先接收最强的 8 次扰动。 | 强度排序简单，若同一步已有 8 个更强的输入，微弱划水就可能被忽略。这里改用按行为类别分配的事件池和局部网格更新。 |
| Unity [Crest 4](https://github.com/wave-harmonic/crest) · [MIT](https://github.com/wave-harmonic/crest/blob/master/LICENSE) | [波浪文档](https://github.com/wave-harmonic/crest/blob/master/docs/user/waves.rst)介绍 FFT、Gerstner 波、多分辨率动态波和构造船迹的局部波粒子。[球形交互组件](https://github.com/wave-harmonic/crest/blob/master/crest/Assets/Crest/Crest/Scripts/Interaction/SphereWaterInteraction.cs#L120-L159)会计算相对流速并单独缩放垂直运动。 | 海况和局部交互分层已有先例。本原型根据不同动作选择扰动形状，并将船迹左右两侧作为一次调度的整体。 |
| WebGL [liquid-ripple](https://github.com/AsimRauf/liquid-ripple#how-it-works) · [MIT](https://github.com/AsimRauf/liquid-ripple/blob/main/LICENSE) | 默认用 24 个槽位循环记录落点和时间。[片元着色器](https://github.com/AsimRauf/liquid-ripple/blob/main/src/shaders.ts#L40-L75)将背景涌浪与衰减波环叠加，通过三次高度采样估算法线。 | 固定容量与按年龄展开的解析环是已知做法。本原型还限制每次更新时各事件局部覆盖的顶点访问总数。 |

另有两项公开资料值得区分。Yuksel 等人在 [Wave Particles（SIGGRAPH 2007）](https://www.cemyuksel.com/research/waveparticles/) 中已展示船只和浮箱与波浪的双向作用。[ZLZ 的交互文档](https://zlz-studio.github.io/env/water/water-interaction/#limits)则描述了每物体最多 8 个波纹、全场景最多 16 个且近处优先的筛选方法。这里引用的是论文和产品说明，未将它们当作开源代码。

## 本原型的工程差异

1. **让一次动作作为整体参与筛选。** 船的两侧斜向波瓣共用一个事件，避免预算只够画半边。海豚出水和入水分别产生冲击，浮箱响应相对吃水变化与漂移，游泳者按左右划水交替发波。
2. **分别控制记录数和计算量。** 事件池为各类保留一定名额，暂时空出的名额可借用。更新网格时，再按类别和预估贡献选择能放进剩余预算的完整事件。一个扩展到很大的波环即使只占一个槽位，也可能比数个新波环访问更多顶点。

两层筛选的组合是本次尝试的创新点。类别优先只在有效范围和预算允许时起作用，无法保证同一类别下每个物体每帧都可见。局部访问上限也不包含基础浪、网格上传和屏幕着色。这里采用外观近似，不求解障碍物反射或流体守恒。以上比较限于列出的资料，未证明全球首创或相对其他引擎的实机速度优势。

## 怎样验证收益

[Competition.cpp](../Tests/Competition.cpp) 对三档配置分别测试 1 艘和 4 艘快艇以 5 m/s 往返的场景。同场还有每 3.2 秒起落一次的海豚、上下起伏并水平漂移的木箱和以 1.5 m/s 绕圈游泳的人。相机固定，采用默认海况。每组预热 3.2 秒，再统计 16 秒。两个策略接收同一份跟踪器生成的事件流，使用相同槽位数和顶点访问上限。唯一改动是关闭或开启 `Ocean::protect`，同时影响事件入池及网格写入。对照组是原型自身按剩余振幅排序的版本。

测试在筛选前检查四类事件在每次计量时都有尚未过期的候选，故统一以计量期更新总次数为分母。各项按船、海豚、木箱、泳者的顺序输出。

| 输出 | 含义 |
| --- | --- |
| `offered` | 计量期内每类新产生的事件总数，不含预热期。 |
| `dispatch%` | 至少一个该类事件获准写入网格的更新占比。 |
| `>=1mm%` | 该类独立探测区至少一个顶点相对同一时刻基础浪的高度变化绝对值达到 1 毫米的更新占比。每次都核对其他类别的事件范围没有侵入该区。 |
| `all4%` | 四个探测区在同一次更新中都达到上述阈值的占比。 |
| `visits avg / peak` | 每次更新中交互事件访问顶点次数的均值与峰值。不同事件重复访问同一顶点会重复计数。 |
| `full%` 和 `skipped/update` | 事件池满载的更新占比，以及每次更新平均有多少个已入池且覆盖网格的事件因访问预算不足而未写入。 |

1 毫米是用于排除浮点噪声的测试阈值，不能据此判断玩家能否看清每一次动作。测试让各类扰动的观察区分开，以便归因。真实场景还应评估波形叠加、尾迹转向及双侧完整性，并在目标手机上测量 CPU 和 GPU 的帧时间分布。
