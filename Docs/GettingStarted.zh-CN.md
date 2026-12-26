# DreamCamera 接入指南

DreamCamera 为每个观察者维护独立的镜头状态。两名玩家可以使用同一份镜头资产，各自保有转场、阻尼、避障和临时效果。运行时只依赖 Core、CoreUObject 和 Engine。蓝图和支持 Unreal 反射的脚本可以使用同一套接口。

## 第一个镜头

1. 将仓库放到工程的 `Plugins/DreamCamera`，在项目描述文件启用 DreamCamera。C++ 模块需要在 Build.cs 中声明 DreamCamera 依赖。编译编辑器并重新打开工程。
2. 给角色添加 **Dream Camera Component** 和普通相机。保留一个最终写入相机的位置，避免弹簧臂和脚本同时改同一台相机。
3. 在 Begin Play 调用 **Create Camera Preset**，选择 **Shoulder**，把返回资产交给 **Set Camera Asset**。检查返回值。初始化只需要执行一次。
4. 角色移动结束后构造 **Dream Camera Context**。用厘米、秒和角度填写世界坐标、角色朝向、控制方向、瞄准方向、速度、帧间隔和画面宽高比。帧号从零或任意非负值开始，每次新采样递增。瞬移时勾选 `bCut`。
5. 调用 **Evaluate Camera**。检查 `bValid`，再将 **Apply to Camera** 指向普通相机。其他读取方使用 **Get Last Result**。同一帧重复读取不会重复推进镜头。
6. 在侧墙和拐角处测试碰撞。组件的世界查询自动忽略拥有者。将组件挂在角色之外的管理器上时，可以用 **Set Trace Subject** 额外忽略被跟踪对象。

| 预设 | 适用场景 | 试用时注意 |
|---|---|---|
| Shoulder | 第三人称、肩侧观察 | 调节 `ArmLength` 与 `FOV`，确认侧墙收臂和离墙后的恢复 |
| FirstPerson | 第一人称 | 选择合适的眼点，并由游戏决定身体显示和近裁剪 |
| TopDown | 俯视移动、战术视野 | 检查遮顶环境与可见地面范围 |
| Vehicle | 高速跟随 | 提供稳定的朝向和世界速度 |
| OrbitTarget | 绕点观察 | 设置 `Target` 和 `bHasTarget`，用控制方向驱动环绕 |

## 两个机位与一个临时效果

在内容浏览器中创建两个 **Dream Camera Rig** 数据资产，分别将 Name 设为 `Explore` 和 `Inspect`。在 Nodes 内依次放入 Pivot、Boom、FOV 节点。给 Inspect 设置较短的 Boom，并将 Enter.Duration 设为 0.35 秒。再创建一个含 Noise 节点的 `Kick` 机位。

创建 **Dream Camera Asset**，将三个机位加入 Rigs，DefaultRig 设为 Explore。用 Validate Graph 检查配置。运行时所有的选择都使用机位 Name。下面的调用分别用于交互开始、视觉反馈和交互结束。

```cpp
// Begin inspection. Keep the returned handle on the caller.
InspectHandle = Camera->RequestRig(this, TEXT("Inspect"), 30);

// Apply a short visual impulse. Gameplay aim stays unchanged.
Camera->PlayModifier(this, TEXT("Kick"), 0.6f, 0.26f, 0.03f, 0.16f);

// End inspection, revealing the previously eligible shot.
Camera->ReleaseRequest(InspectHandle);
```

切换时按规则表的第一条命中、离场覆盖、入场设置的顺序选择过渡。转场进行中可以再次切换。时长为零会产生硬切，录制轨迹随之分段。调用 **Release Owner** 可一次撤销该拥有者的请求和动态执行器。

## 选择接入位置

- **已有相机流程**可以只取结果。Gameplay 保留视觉抖动前的姿态，Visual 包含最终视觉效果。游戏自行提交画面，控制与瞄准方向由输入系统维护。
- **需要自动识别观察目标**时，使用 ADreamPlayerCameraManager，让目标实现 IDreamCameraSubject。通过 DescribeCamera 返回一份可复用的资产并填写输入。返回空资产时沿用目标的原生视图。相机演员保留引擎路径。
- **需要项目自定义计算**时，使用 Director 的 SelectRig 选机位。节点可重写 Evaluate、ResetState。执行器放入 Executors 或通过 RegisterExecutor 注册，设置阶段、权重、可写字段。命名插槽与执行器双方都允许替换时才跳过内置分支。
- **接入有历史状态的镜头**时，用 SeedClearance 传入上帧的枢轴、未经碰撞压缩的偏移、安全距离和回弹等待时间。下一帧仍会检测眼前的障碍。首次求值前可以通过 C++ 的 InitializeDefaultNode 赋予自定义节点相同的历史值。

## 验收与排错

| 现象 | 建议检查 |
|---|---|
| 镜头不动 | 帧号是否递增，赋值是否成功，宿主提交前是否检查了 bValid |
| 镜头来回跳 | 是否有第二套相机在同一帧覆盖结果，控制方向是否误用了视觉旋转 |
| 改资产后节点未更新 | 在原资产上改结构后重新调用 Set Camera Asset。替换资产会开启新会话 |
| 回放在某帧中止 | 用独立观察者重建初始状态，按顺序提供相同的输入和扫掠记录。严格回放只接受新帧 |
| 分屏时前景未淡出 | 共享材质会影响其他玩家，多本地玩家下可选材质淡出主动停用 |

可在编辑器运行 `DreamCamera.` 测试组。需要独立检查编译、Cook、打包与启动时，按[独立宿主说明](Standalone.md)运行脚本。更多说明见[生命周期](Runtime.md)、[节点](Nodes.md)、[混合](Blending.md)、[避障](Clearance.md)、[遮挡](Occlusion.md)和[录制回放](Recording.md)。
