# Anime Photography Studio

基于 **Vulkan 1.3 · C++20 · SDL3 · Dear ImGui · Slang** 的桌面端二次元虚拟摄影棚。支持跨代 VRM 0.x / VRM 1.0 角色加载与弹簧骨模拟、番剧级头发投影与透眉着色、实时 3D Gaussian Splatting (3DGS) 实景合成与六面环境探针、物理景深/多级辉光/3D LUT 胶片调色、SSAA 高清 PNG 成片与 FFmpeg H.264 动态短片导出。

![Anime Photography Studio — 主界面 (1920x1080)](docs/screenshots/studio_main_1080p.png)

## 界面预览（Console · Calibrated Stage 桌面工作台）

整套界面采用集中式设计令牌（`src/app/studio_tokens.h`）、sRGB → Linear 交换链片元着色修正（`assets/imgui_srgb.slang`）、高 DPI 多语种（中/日/拉丁 + 表格等宽数值）排版、定制 8 态矢量控件与零遮挡安全区舞台布局：

| 三点布光与自定义滑块控件 | 调色与实时曝光直方图 |
| :---: | :---: |
| ![三点布光](docs/screenshots/studio_lighting.png) | ![调色与光学](docs/screenshots/studio_color_grading.png) |

| 动态短片导出弹窗 | 纯净取景模式（Tab 一键切换） |
| :---: | :---: |
| ![短片导出](docs/screenshots/studio_clip_export.png) | ![纯净取景](docs/screenshots/studio_viewfinder.png) |

### 主要界面与交互亮点

- **零遮挡安全区舞台（Calibrated Stage）**：顶栏命令条（方案切换、撤销/重做、实时/定格、光学遥测、主 CTA `导出 PNG (F12)`）、左侧矢量工具轨（`Q/W/E`、目标切换、`B` 骨骼、`P` 对焦峰值、`A/B` 分屏、构图线、灯位）、右侧 6 标签检视器（`角色 / 相机 / 布光 / 环境 / 调色 / 导出`）与舞台同宽胶卷带，预览画幅严格限定于安全区内，`Tab` 一键切入 100% 纯净取景。
- **sRGB 色彩管线与中性冷石墨色阶**：通过自定义 ImGui 片元着色器修正交换链双重 Gamma 问题，中性石墨工作台避免干扰角色肤色与 LUT 调色判断；Amber 仅用于主行动点与激活工具，冷蓝专用于帧率/直方图等光学遥测。
- **高 DPI 与离屏实机 UI 截图管线**：原生支持 `SDL_WINDOW_HIGH_PIXEL_DENSITY` 及动态 DPI 缩放，并提供 `--capture-ui`、`--window-size`、`--dpi-scale`、`--ui-tab`、`--ui-state` 离屏截图 CLI 与 `13/13` CTest 回归套件。

打开程序后，在顶部方案栏或 **导出 → 内置方案** 里选择一套方案即可查看成片构图。按 **F12** 将当前摄影状态按指定尺寸渲染为 PNG。

---

## v3.5 跨代角色与环境探针

拖放或在角色页选择内嵌贴图的二进制 VRM，面板显示规格、顶点、材质及关节数。两个版本共享姿势、手势、目光、表情和脚底校正。VRM 1.0 在导入时绕 Y 轴转 180°，MToon 与 glTF 的线性颜色因子直接进入材质表。静止坐标、逆绑定矩阵、切线及形态增量使用相同基变换。刚性附件使用所在节点的骨骼槽。每个在途帧独享可写的骨骼 SSBO，材质 SSBO 按模型分配。法线贴图使用独立 UNORM 图像，允许同一源图同时承担 sRGB 颜色与线性数据用途。

「环境」页可调整探针强度、阴影环境染色或手动刷新。探针位于角色胸前，3DGS 六面捕获使用独立的相机、投影及排序缓冲，HDRI 按设定的旋转与曝光重投影。六面尺寸均为 128 × 128。九个球谐系数表示经过余弦卷积的辐照度，漫反射按 `albedo × E / π` 合成。高光在五级 GGX 预过滤图中按材质粗糙度取样。棚拍默认探针强度为零，静止外景复用已烘焙结果。

在工程根目录运行以下命令。全量 CTest 会从内置 CC0 模型生成等价 VRM 1.0 和高容量夹具。随后可用同一进程切换两代角色，测量 64 帧缓存命中均值与手动重烘耗时。`--dump-probe` 随 PNG 导出原始辐亮度的色调映射预览，六面顺序为 +X、−X、+Y、−Y、+Z、−Z。

```powershell
ctest --test-dir build-ninja --output-on-failure
$env:VK_LAYER_VALIDATE_SYNC='1'
.\build-ninja\AnimePhotographyStudio.exe --gpu 0 --shot build-ninja/v35-verification/benchmark.json --validate-v35
.\build-ninja\AnimePhotographyStudio.exe --gpu 1 --shot build-ninja/v35-verification/benchmark.json --validate-v35
.\build-ninja\AnimePhotographyStudio.exe --shot assets/shots/15_splat_probe_cinema.json --export build-ninja/exports/showcase_15_splat_probe.png
```

本次成片、角色与外景对照图、GPU 读回、逐卡性能与 SHA-256 清单位于 `build-ninja/v35-verification/`。15 号方案使用随项目提供的源角色，可直接在干净构建中重拍。

## v3.1 抗锯齿与 PNG 超采样

在「调色」页选择 1×、2×、4× 或 8× MSAA，顶部栏显示当前 GPU 对场景 HDR 与深度格式实际启用的采样数。新镜头默认 4×，旧方案缺少 `post_process.msaa_samples` 时沿用 2×。多采样裁剪材质使用 Alpha-to-Coverage，颜色在场景结束后按归一化 Karis 权重解析。单采样保留 alpha 阈值裁切。12 步 FXAA 默认开启，可通过「边缘后处理抗锯齿」切换，随 `post_process.edge_aa` 保存。

在「导出」页设置 PNG 超采样倍率。可选 1×、1.5×、2×，缺省的 `output.export_supersample` 为 1。摄影管线按内部尺寸渲染，再将 sRGB 回读值解码为线性光，经 Mitchell–Netravali 滤波后编码回 sRGB。PNG 保持方案的输出尺寸。内部尺寸受设备图像上限和显存预算限制，导出日志记录实际倍率。描边按最终图像像素计量，3DGS 的 128 像素半径上限也按最终尺寸计量。MP4 使用短片设置的分辨率。

在构建目录运行以下命令，可复测 04 号棚拍的 1080p 运行时采样切换。设备编号以本机日志中的实际名称为准。每档预热 4 帧，计时覆盖接下来 32 帧的编辑器绘制、呈现和最后一次 GPU 等待。

```powershell
$env:VK_LAYER_VALIDATE_SYNC='1'
.\AnimePhotographyStudio.exe --gpu 0 --shot assets/shots/04_fullbody_studio.json --validate-aa
.\AnimePhotographyStudio.exe --gpu 1 --shot assets/shots/04_fullbody_studio.json --validate-aa
```

04 号镜头的 Debug 同步验证结果如下，单位为每帧毫秒。两块 GPU 对当前 HDR 与深度格式均实际启用了 8×，切回 1× 后验证错误均为 0。

| GPU | 1× | 2× | 4× | 8× |
|---|---:|---:|---:|---:|
| RTX 4060 Laptop | 4.89 | 5.86 | 4.98 | 4.88 |
| Intel Iris Xe | 17.52 | 23.53 | 27.39 | 41.91 |

两卡均完成 2880 × 3600 内部渲染并输出 1440 × 1800 的 13 号 PNG，各自连续两次导出 SHA-256 一致。GPU 回读的单高斯投影半径在 1×、1.5×、2× SSAA 下分别为 128、192、256 内部像素。400% 局部图、眼部 FXAA 开关对照及哈希清单位于 `build-ninja/v31-verification/`。

## 构建与运行

Windows 需要 MSVC x64 工具链、CMake 3.25 或更高版本、Ninja，以及包含 SDL3、Slang 等工程依赖的 LunarG Vulkan SDK。CMake 从 `VULKAN_SDK` 定位 SDK，通过 FetchContent 获取固定版本的源代码依赖。在 VS 的 x64 Native Tools 环境进入工程根目录后执行：

```powershell
cmake -S . -B build-ninja -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build-ninja
ctest --test-dir build-ninja --output-on-failure
.\build-ninja\character_asset_probe.exe build-ninja\assets\character\AvatarSample_1.vrm
Set-Location build-ninja
.\AnimePhotographyStudio.exe
```

普通 PowerShell 下可用以下命令载入本机 BuildTools 环境并构建。中文 MSVC 的头文件依赖扫描可能漏掉重编译。修改工程头文件后执行 clean build。

```powershell
cmd /c 'call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul && cmake --build build-ninja --clean-first'
```

角色采用官方 CC0 千駄ヶ谷 渋，源文件为 `assets/character/AvatarSample_1.vrm`。构建会同步角色及方案到运行目录。加载器支持该示例所用的 VRM0 humanoid、蒙皮、内嵌贴图、MToon 和表情；加载失败时显示占位模型和错误原因。[VRoid 官方角色说明](https://vroid.pixiv.help/hc/en-us/articles/360012381793-%CE%B2-Ver-AvatarSample-1)

## v3.0 番剧着色与动态短片

「角色 → 番剧着色」可以调整刘海投影强度和偏移、皮肤透光、眼神光以及透刘海眉毛。眉毛默认强度为 0.20，可按旁边的「关」直接归零。01–12 号旧方案可直接载入，缺失字段使用自然预设。

头发以与角色相同的蒙皮、表情和发丝透明裁剪写入独立的全尺寸 D32 深度。面部皮肤沿主光方向做五点采样，根据头发与脸部的米制深度差衰减暖影。眉毛在角色透明队列后绘制，按发丝覆盖深度、厚度与蒙皮后的朝向限制透显范围。侧后光会为皮肤轮廓和明暗交界带来蜜桃色，瞳孔上的柔光点随主光和轮廓光的半程向量移动。

「调色 → 接触遮蔽 GTAO」控制强度与世界空间半径，默认分别为 0.42 和 0.26 米。角色与 3DGS 合成后的深度用于重建视空间位置和法线；半分辨率 R16 浮点遮蔽图使用固定旋转采样，在两个切面沿四个方向搜索地平线。深度双边滤波和保边上采样后，在景深和 Bloom 之前为线性 HDR 加入淡紫暖影。亮部与暖色肤色的遮蔽权重会降低。预览、静帧和短片都经过这个绘制入口。

### 短片操作

打开「导出 → 动态短片导出」，选择运镜、时长、帧率和尺寸。支持 2–6 秒、24 / 30 / 60 FPS。720p 和 1080p 以短边为准并保持画幅。奇数宽高向下对齐到偶数，最小为 2 像素。默认 3 秒、30 FPS。进度窗口显示已渲染帧数，按 Esc 或「取消」中止，成功后可打开成片目录。

| 运镜 | 轨迹 |
|---|---|
| `live` | 固定机位，保留风场和呼吸。启用自动眨眼时，在短片中段眨眼一次 |
| `dolly` | 缓动推进，起终机位相差约锚点视距的 12% |
| `orbit` | 围绕目标在 −16° 与 +16° 之间缓动 |
| `crane` | 从低处缓缓抬高机位，持续注视原目标 |
| `turntable` | 水平匀速环绕 360°，序列末尾省去重复的首帧机位 |

「随运镜保持焦点」以原机位光轴和合焦距离确定世界锚点，每帧计算该点在新视空间的深度。关闭时沿用原合焦距离。短片使用独立的动画状态与整段复用的离屏图像，按 60 Hz 整数物理步推进。24 FPS 时交替推进 2、3 步。导出的像素包含全部摄影效果，编辑器辅助层仅用于预览。

Windows 通过匿名管道向 FFmpeg 提交 RGBA，以 libx264、CRF 17、yuv420p 和 faststart 编码。GUI 在 `exports/` 下自动编号。找不到 `ffmpeg.exe` 时，程序在同名目录保存从 `frame_0000.png` 开始的 PNG 序列。完成全部帧后才发布文件，取消或编码失败时清理本次临时输出。

在 `build-ninja` 目录复现两份成片。

```powershell
.\AnimePhotographyStudio.exe --shot assets/shots/13_anime_cinema_closeup.json --export exports/showcase_13_anime_cinema.png
.\AnimePhotographyStudio.exe --shot assets/shots/09_splat_sakura_path.json --export-clip exports/showcase_14_sakura_orbit.mp4 --clip-preset orbit --clip-seconds 3 --clip-fps 30 --clip-short-edge 960
ffprobe -v error -count_frames -select_streams v:0 -show_entries stream=codec_name,width,height,pix_fmt,r_frame_rate,duration,nb_read_frames exports/showcase_14_sakura_orbit.mp4
```

### v3.0 验收记录

Debug clean build，开启 `VK_LAYER_VALIDATE_SYNC=1`。四项 CTest 全部通过，包括旧方案及新字段、五种运镜、薄高斯深度回读，以及编辑器渲染短片过程中按 Esc 取消的状态与文件检查。RTX 4060 Laptop 和 Intel Iris Xe 均完成 13 号静帧与 14 号完整短片导出，Vulkan 校验错误均为 0。GPU 编号以启动日志中的设备名为准。

| GPU | 完整 1920 × 1080 平均帧时 | P95 | 平均 FPS |
|---|---:|---:|---:|
| RTX 4060 Laptop | 6.77 ms | 8.72 ms | 147.7 |
| Intel Iris Xe | 40.37 ms | 42.72 ms | 24.8 |

帧时采用 09 号樱花实景，将画幅改为 1920 × 1080，以 2× MSAA 和默认 v3.0 特性运行 `--benchmark`。窗口与取景区均为完整 1080p，预热 40 帧后计入 180 帧，包含编辑器与呈现。

13 号特写为 1440 × 1800。在同一 RTX 上两次独立启动导出的 PNG 逐字节一致，SHA-256 为 `ab7b9952efdd7761e468e8bd70c4916ff68b0bd3c579841151af4d8c8dfe4778`。80° 侧脸的透眉开关对照像素一致。14 号短片实际解码为 H.264、yuv420p、960 × 1200、30 FPS、3.000 秒、90 帧。RTX 重复导出的 MP4 也逐字节一致。首、中、尾原帧和着色开关对照保存在 `build-ninja/v30-verification/`。另以 321 × 401、2 秒、24 FPS 验证输出为 320 × 400，移除 FFmpeg 搜索路径后得到完整的 48 张序列帧。

## 导入外部资源

将文件拖入窗口，或使用相应页签的「导入」按钮打开系统文件选择器。角色页接受 VRM 0.x 与 VRM 1.0，环境页接受高斯 PLY 和 HDR 全景，调色页接受 Cube LUT，导出页接受拍摄方案 JSON。导入 PLY 会切换到 3DGS 实景，导入 HDR 会切换到全景；两种环境都能继续调节角色照明。

程序把外部资源复制到可执行文件旁的对应资产目录，同名文件自动加序号。导入的 JSON 出现在「导出 → 已存方案」。方案中引用的模型、实景、全景及 LUT 按运行目录中的文件名查找。导入错误会弹窗说明原因。

## 摄影操作

| 操作 | 效果 |
|---|---|
| 右键拖动 / 中键拖动 / 滚轮 | 环绕目标 / 沿画面平移 / 推拉相机 |
| Q / W / E | 取景对焦 / 移动 / 旋转，左上工具栏选择当前灯光、角色、实景或关节 |
| 拖动移动轴 / 中心圈 | 沿红 X、绿 Y、蓝 Z 世界轴移动 / 沿屏幕平面移动 |
| B | 显示骨骼点，点选关节后拖动彩色旋转环微调。角色整体旋转使用 Y 轴 |
| P | 在合焦的高反差边缘显示青绿色峰值 |
| A/B | 工具栏或调色页开启后拖动竖线。左侧为基础色调映射，右侧为当前成片 |
| Q 模式左键点击相片 | 从深度缓冲读取合焦距离并锁焦，短暂显示对焦框与米数 |
| Tab | 隐藏或显示面板和全部取景辅助 |
| Space / 角色 → 定格、继续 | 定格或恢复呼吸、自动眨眼及动力学，可继续绕机位和调灯 |
| F12 / 导出 → 导出 PNG | 使用方案尺寸导出到运行目录的 `exports/` |
| Ctrl+Z / Ctrl+Y | 撤销 / 重做一次参数编辑。连续拖动在释放时合并为一步，最多保留 64 步 |
| Esc | 退出编辑器 |

角色页支持独立站位、朝向和 0.5–2 倍缩放。选定基础姿势后，可以叠加 17 个 VRM 关节的三轴微调，并为左右手分别选择自然、比耶、握拳、张手或轻点。镜像操作交换左右微调和手势，保留 X 旋转并反转 Y、Z 旋转。可以重置选中关节或清空全部微调。方案将角度按 VRM 骨名保存在 `character.boneOffsets`，旧方案缺省为零。

调色页顶部的 64 档亮度直方图以 32 × 24 个预览采样点统计，每 250 ms 最多更新一次，复用在途帧的 fence 回收读数。峰值、对比分割线、直方图、骨骼点与操纵轴均限于编辑预览，F12 和 CLI 导出完整调色成片。

右侧工作台分为六页，顶部显示 GPU、实时帧率、帧时、实际 MSAA 档位和定格状态。

| 页签 | 摄影操作 |
|---|---|
| 角色 | 切换 VRM 0.x / 1.0 模型，选择五套姿势、混合表情、视线与描边；调整风向、风力并定格 |
| 相机 | 选择景别、焦距、光圈和对焦距离；调整镜头倾斜，显示三分线、黄金分割或中心十字 |
| 布光 | 调整主光、补光、轮廓光的位置、颜色与强度，设置主光面积及投影 |
| 环境 | 选择棚景、HDR 全景或 3DGS 实景，调整外景变换、曝光、遮挡、IBL 和地面 |
| 调色 | 选择胶片 LUT 和混合强度，调节曝光、白平衡、对比度、暗角、五级辉光、MSAA、光圈形状、颗粒与边缘色散 |
| 导出 | 设置相片尺寸，载入内置方案，保存命名方案到 `shots/`，或将当前构图输出为 PNG |

底部胶卷在编辑器启动和成功导出后刷新，按修改时间展示最近 12 张 PNG。悬停可查看文件名与像素尺寸，单击在资源管理器中定位原图，左侧按钮可收起胶卷。按 F12 后的短暂闪光只在取景器显示。

预览和 PNG 共用场景绘制、阴影、描边、摄影参数以及后处理。构图线、灯位、面板和对焦反馈由 ImGui 在编辑器最后合成。PNG 像素尺寸取自方案，实际导出上限还受 GPU 图像尺寸和 32 × 1024² 像素预算限制。

## v2.5 验收成片

从构建目录运行以下命令。11 号方案使用偏置站位、转身和右手比耶，12 号方案以 f/1.0 将焦点设在约 7.5 米的鸟居处。两张均以 1440 × 1800 像素导出。

```powershell
.\AnimePhotographyStudio.exe --shot assets/shots/11_free_pose_peace.json --export exports/showcase_11_free_pose_peace.png
.\AnimePhotographyStudio.exe --shot assets/shots/12_splat_bg_focus.json --export exports/showcase_12_splat_bg_focus.png
```

### v2.5 双卡实测

Debug clean build，Vulkan 同步验证开启，固定 09 号樱花实景，2× MSAA。每组预热 40 帧后记录 180 帧，帧时包含工作台绘制和呈现。窗口均为 1920 × 1080。竖幅保留原方案的 864 × 1080 取景区；横幅仅将方案输出改为 1920 × 1080，使预览渲染完整的 207 万像素。

| GPU | 取景区 | 辅助关闭，平均 / P95（ms） | 峰值、移动轴与骨骼点开启，平均 / P95（ms） |
|---|---|---:|---:|
| RTX 4060 Laptop | 864 × 1080 | 5.05 / 7.58 | 5.05 / 6.61 |
| Intel Iris Xe | 864 × 1080 | 22.07 / 41.96 | 22.28 / 42.05 |
| RTX 4060 Laptop | 1920 × 1080 | 6.13 / 8.02 | 6.10 / 7.92 |
| Intel Iris Xe | 1920 × 1080 | 39.96 / 42.10 | 39.74 / 41.59 |

原方案可用 `--benchmark` 和 `--benchmark-tools` 复测两列数据。Iris Xe 的竖幅预览约 45 FPS，完整横幅约 25 FPS。两卡 `--validate-splats` 均报告 0 个 Vulkan 校验错误。四项 CTest 覆盖状态读写、旧方案兼容、VRM 姿势和 GPU 实景。其中 GPU 测试在 7 米处叠六层中心透明度 0.25 的高斯，D32 回读 6.99999 米，中心偏离覆盖区时邻域读回 7.00006 米，取景框角落的天空读回 50 米。背景对焦时前景测试区域的水平梯度平方和约为角色合焦时的 9.1%。同一会话切换预览辅助前后，10 号方案导出的 PNG 逐字节一致。

## 四套 v1.0 样片

以下命令从 `build-ninja` 运行。只带 `--shot` 会在编辑器打开方案，加上 `--export` 会静默渲染并退出。用 `--gpu 1` 可选择 Vulkan 枚举的第二个设备，启动日志会显示实际设备名。

```powershell
.\AnimePhotographyStudio.exe --shot assets/shots/01_closeup_bokeh.json --export exports/showcase_01_closeup_bokeh.png
.\AnimePhotographyStudio.exe --shot assets/shots/02_sunlit_window.json --export exports/showcase_02_sunlit_window.png
.\AnimePhotographyStudio.exe --shot assets/shots/03_dramatic_rim.json --export exports/showcase_03_dramatic_rim.png
.\AnimePhotographyStudio.exe --shot assets/shots/04_fullbody_studio.json --export exports/showcase_04_fullbody_studio.png
```

| 方案 | 画面 |
|---|---|
| 01_closeup_bokeh | 85 mm、f/1.4，樱粉色棚景与暖色散景灯，眼部合焦 |
| 02_sunlit_window | 60 mm 七分身，斜射窗格主光与 Relaxed 姿势 |
| 03_dramatic_rim | 85 mm，−8° 倾斜，暗蓝背景、暖侧主光及冷蓝发丝轮廓 |
| 04_fullbody_studio | 50 mm，青灰渐变棚景与双脚着地的迈步全身照 |

三个较早的方案 portrait_closeup、fullbody_editorial 和 dramatic_rim 也可从内置列表载入。

## v1.5 角色、环境和成片

**角色** 中的 **弹簧骨模拟** 以 60 Hz 模拟发丝、胸部和裙摆。用「风力」调强度（0–5），「风向」调来向，「阵风扰动」调起伏。「阵风相位」选择预热的阵风相位。呼吸与自动眨眼可独立开关。选择姿势或点击 重置物理 会清除旧惯性。按空格定格后，可以绕机位、调焦和调灯，再按 F12 拍下这个瞬间。

**自由表情混合** 可同时混合五种情绪、左右眼和五种口型。选择预设会填入一组权重，重置表情 清零。手动眨眼与 Joy 会减弱自动眨眼。旧 v1 方案沿用原有索引与权重，保存后会写入 12 通道权重、动画时钟及可用的物理快照。加载时校验角色标识、姿势、链节数与数值有效性；快照缺失或失效会按固定步长预热 90 步。

**环境 → 环境模式 → 全景外景** 可选黄昏天台、蓝调都市或柔光棚。背景、角色环境光与地台反射共用全景贴图和旋转角。「背景曝光」调整背景亮度，「环境光强度」调整反射与环境底光。「地面」 可以隐藏、使用圆台或只保留落地阴影。全景处于远平面，光圈和焦距决定远景虚化量。

将等距柱状 Radiance `.hdr` 放进工程的 `assets/hdri/` 后重新构建即可随程序分发。程序运行时也可以直接放入 `build-ninja/assets/hdri/`，展开 HDRI 列表并选择文件。运行时只保留所选全景，以半精度浮点纹理和完整 mip 链供背景及 IBL 采样。内置三张贴图可用 `python tools/generate_hdri.py` 离线重建。

从 `build-ninja` 运行以下三条命令可导出 1440 × 1800 PNG。

```powershell
.\AnimePhotographyStudio.exe --shot assets/shots/05_golden_wind_portrait.json --export exports/showcase_05_golden_wind.png
.\AnimePhotographyStudio.exe --shot assets/shots/06_night_city_bokeh.json --export exports/showcase_06_night_city_bokeh.png
.\AnimePhotographyStudio.exe --shot assets/shots/07_windy_fullbody_gallery.json --export exports/showcase_07_windy_gallery.png
```

## v1.8 模块与光学管线

| 源文件 | 职责 |
|---|---|
| `src/main.cpp` | CLI 参数、启动顺序、事件循环、导出和基准测试调度 |
| `src/app/vulkan_context.h/.cpp` | SDL 窗口、设备、交换链、队列、命令缓冲、同步与 VMA |
| `src/app/studio_assets.h/.cpp` | 角色网格、形变地址、角色纹理、HDRI 和三维 LUT 资源 |
| `src/app/render_pipeline.h/.cpp` | 阴影、场景与环境入口 `record_environment`、多重采样解析、辉光、调色及输出 |
| `src/app/studio_ui.h/.cpp` | 中文页签、输入与取景辅助、编辑历史、快门与胶卷 |
| `src/studio/lut_loader.h/.cpp` | 独立的 Adobe 三维 .cube 文件读取与校验 |

预览与离屏导出调用同一 `record_photo`。v3.1 的多采样 HDR 颜色采用归一化 Karis 权重解析，深度优先选择 MIN，设备能力不足时使用 SAMPLE_ZERO。抗锯齿档位受设备和附件格式共同限制。切换档位前等待 GPU 空闲，随后重建关联管线和附件。

辉光从半分辨率降至 1/32 分辨率。首级用软阈值和亮度权重抑制孤立极亮像素，经过 13 点降采样和逐级帐篷滤波上采样后，与景深结果混合。圆形与六边形使用 32 个光圈样本，心形使用 96 个固定面积样本。景深根据中心与邻域深度限制远景高光向合焦衣领和发梢渗入。ACES 后进行三线性 LUT 调色，颗粒使用固定屏幕采样，以便重复导出。

### 放置角色与 LUT

- 将内嵌贴图的二进制 VRM **0.x** 模型放到 `assets/character/`，在「角色 → 角色模型」选择。方案保存角色文件名；切换时校验并上传新资源，成功后交换网格、形变与纹理，重新初始化弹簧骨。缺少指定角色时，编辑器保留当前角色并显示提示。
- 将三维 Adobe `.cube` 放到 `assets/luts/`，在「调色 → 胶片 LUT」选择。支持 `TITLE`、`LUT_3D_SIZE`、`DOMAIN_MIN/MAX`、注释和空行，可读取 17³、33³、65³ 等规格。按文件域映射并使用半纹素偏移采样；强度为零时沿用原有调色。未指定 LUT 的旧方案按零强度载入。
- 构建会将上述目录同步到 `build-ninja/assets/`。运行中也可直接将资源放入该运行目录，再展开相应下拉框。四套内置 33³ 胶片 LUT 可用 `python tools/generate_luts.py` 离线重建。

### v1.8 成片

在构建目录执行以下命令，可生成 1440 × 1800 的夜街散景和心形光圈胶片人像。

```powershell
.\AnimePhotographyStudio.exe --shot assets/shots/06_night_city_bokeh.json --export exports/showcase_06_night_city_bokeh.png
.\AnimePhotographyStudio.exe --shot assets/shots/08_film_heart_bokeh.json --export exports/showcase_08_film_bokeh.png
```

## v1.8 本机验收

Debug 干净构建，开启 Vulkan 同步验证。使用 `--benchmark` 运行 1920 × 1080 编辑器，预热 40 帧，随后统计 180 次完整预览循环，包含 UI 与呈现。默认棚景启用五级辉光、三维 LUT 和 2× MSAA；夜景测试载入 06 的竖幅构图。表中帧时为平均值与第 95 百分位。

| GPU | 默认棚景 平均 / P95 | 默认 FPS | HDRI 夜景 平均 / P95 | 夜景 FPS |
|---|---:|---:|---:|---:|
| RTX 4060 Laptop GPU | 5.49 / 7.36 ms | 182.1 | 5.04 / 6.99 ms | 198.2 |
| Intel Iris Xe Graphics | 20.35 / 38.37 ms | 49.1 | 20.15 / 35.13 ms | 49.6 |

Iris Xe 使用 4× MSAA 时默认棚景平均 22.61 ms（44.2 FPS），因此该历史版本默认选择 2×。Iris Xe 达到平均 30 FPS 目标，较慢的帧仍可能超过 33.3 ms。两块显卡均通过预览、离屏 PNG 导出及运行时 Off / 4× / 2× 切换的同步验证。切换资源测试使用临时 VRM0 变体，含中文文件名和不同贴图数，并验证了缺失资源时的回退。

在 PowerShell 设置 `$env:VK_LAYER_VALIDATE_SYNC='1'`，从构建目录运行 `.\AnimePhotographyStudio.exe --gpu 1 --benchmark` 即可复测。GPU 编号以本机 Vulkan 枚举为准。

## v2.0 Gaussian Splatting 实景

在「导出 → 内置方案」选择 09 或 10。09 使用 52,097 个各向异性高斯构成石阶、鸟居和樱花。画面左侧的花枝穿过角色袖口前方，可以切换「深度前后景遮挡」观察同一机位的变化。10 使用 64,475 个高斯构成木平台、咖啡杯、盆栽和悬挂串灯，配合暖金 LUT、侧逆光和心形光圈。两个场景均由 `python tools/generate_splats.py` 使用固定种子生成。

### 外部 PLY 与对齐

1. 从 INRIA、Polycam、Luma、Nerfstudio 或 Postshot 导出带高斯属性的标准 PLY。加载器读取 ASCII 和小端二进制，按属性名定位坐标、DC 球谐系数、对数尺度、透明度 logit 及 WXYZ 四元数。带高阶 SH 的文件按每个颜色通道实际的系数跨度提取一阶项。仅含 XYZ/RGB 的普通点云、压缩封装、无效四元数和截断文件会显示错误原因。
2. 拖入 PLY 或在「环境 → 导入 ply」中选择文件。在「环境 → 3DGS 实景 → PLY 实景」展开列表并选择文件。CPU 校验、GPU 缓冲分配和描述符准备成功后才交换场景。文件上限为 150 万点，实际容量还受显存和设备 storage buffer 范围限制。
3. 先用「实景缩放」把门高、栏杆等参照物调到角色尺度，再用位置和旋转让地面贴合鞋底。坐标系倒置时使用「翻转 COLMAP 倒置 (Y-Down)」绕 X 轴转 180°。调整实景曝光、不透明度和高斯尺寸后，再选择与场景色温一致的 HDRI，并用 IBL 强度调节角色环境光。
4. 在「地面」选择「阴影承接」，点击取景框内的花瓣、地板或远处建筑即可测焦。单个高斯有效不透明度达到 0.45 时写精确核心深度。其余远平面像素用累计权重达到 0.30 的高斯期望深度回填。

### 投影、排序与深度

预览和导出共用 `RenderPipeline::record_photo`。Compute 把三条旋转椭球轴变换到视空间，用带符号的像素焦距计算透视雅可比，对二维协方差加 0.3 px² 后求主、次轴。剔除时计入椭圆的覆盖范围，主轴标准差上限为 128 像素。

每个高斯先占据输入 PLY 的固定序号。有效点使用正视距的反向 IEEE 754 深度键，无效点使用末尾哨兵。8 趟四位稳定基数排序依次计算块直方图、前缀和及散射位置。组内用 256 字节共享位掩码计算输入次序，支持两块显卡的不同子组宽度。排序后的可见前缀直接驱动六顶点间接实例绘制。每个在途帧有独立缓冲。相机、场景变换、成片取景尺寸或高斯参数变化时重算，导出始终重算。

HDRI 提供天空和角色 IBL。角色描边、实体、裁剪网格和妆容先写深度，高斯随后以 LESS_OR_EQUAL 测试、从远到近进行线性 HDR 透明混合。接触阴影叠加在实景地面上。最后从近到远绘制高斯核心，只更新深度，交给 MSAA MIN 解析、景深和点击对焦。纯背景模式先完成外景颜色和核心深度，然后仅在角色覆盖的采样点重置 D32，再绘制角色。整条路径使用无 Stencil 的 D32_SFLOAT。

核心与不透明几何解析完成后，以只读深度测试筛出远平面像素。单采样 R32G32_SFLOAT 通过加性混合累积 `(α × NDC 深度, α)`，全屏合成保留有效 D32 样本，并在空白处写入加权平均深度。点击测焦优先取中心深度，中心无效时取边界裁剪的 7 × 7 窗口有效样本中位数，全为空时锁定到 50 米。景深和点击测焦共用合成后的深度图。

### 复测

在 `build-ninja` 目录运行。Debug 版本识别同步验证环境变量并显式开启 Vulkan 同步验证特性，设备名和开启状态写入日志。

```powershell
$env:VK_LAYER_VALIDATE_SYNC='1'
.\AnimePhotographyStudio.exe --gpu 0 --validate-splats
.\AnimePhotographyStudio.exe --gpu 1 --validate-splats
.\AnimePhotographyStudio.exe --gpu 1 --shot assets/shots/09_splat_sakura_path.json --benchmark
.\AnimePhotographyStudio.exe --gpu 1 --shot assets/shots/10_splat_evening_terrace.json --benchmark-motion
.\AnimePhotographyStudio.exe --shot assets/shots/09_splat_sakura_path.json --export exports/showcase_09_splat_sakura.png
.\AnimePhotographyStudio.exe --shot assets/shots/10_splat_evening_terrace.json --export exports/showcase_10_splat_terrace.png
```

双卡均通过场景热切换、丢失 PLY 回退、1× / 4× / 2× 切换、离屏导出、D32 读回以及 GPU 排序键次序、同键稳定性和可见计数检查。遮挡探针将铺石面移到角色前方，同一躯干像素的焦距从 3.139 m 变为 1.710 m，关闭遮挡后回到 3.139 m。日志中的缺失 PLY 是测试主动注入的失败场景。同步和 Vulkan 有效性错误均为 0。

v2.0 基线的三个 CTest 目标通过，VRM 探针检出 60 个弹簧链节并通过五个姿势的足底检查。旧方案 01–08 在 RTX 上逐张对照重建的 v1.8 绘制入口和原着色器，八张导出 PNG 的 SHA-256 全部相同。该对照使用当前角色和方案资产。另与目录已有的历史 PNG 核对，06 与 Intel 导出、08 与 RTX 导出逐字节相同，其余六张历史文件与本次导出有差异。

10 号方案在两块 GPU 的同会话连续导出均通过逐字节比较。在 RTX 上两次独立启动、导出 1440 × 1800 PNG，SHA-256 均为 `42fcf9a2510c9d4ab0db8ad5a08509d1cb8af1251b577645708216cb852cfe77`。

### 双卡帧时

Windows、Debug、同步验证开启。窗口为 1920 × 1080，预热 40 帧后取连续 180 帧，包含 UI 和呈现。竖幅方案的实际取景区为 864 × 1080，按显示像素渲染。固定相机可复用投影和排序，移动相机测试每帧改变机位并重排。下表为两套内置方案的 2× MSAA 结果。

| GPU | 方案 | 固定机位平均 / P95（ms） | 固定 FPS | 移动机位平均 / P95（ms） | 移动 FPS |
|---|---|---:|---:|---:|---:|
| RTX 4060 Laptop | 09 | 5.09 / 6.94 | 196.3 | 5.01 / 9.39 | 199.7 |
| RTX 4060 Laptop | 10 | 5.16 / 12.65 | 193.9 | 5.05 / 10.61 | 198.1 |
| Iris Xe | 09 | 20.80 / 38.49 | 48.1 | 22.16 / 41.97 | 45.1 |
| Iris Xe | 10 | 24.41 / 45.27 | 41.0 | 25.18 / 48.25 | 39.7 |

另外将 09 的输出改为 16∶9，使取景区实际覆盖 **1920 × 1080**，全程移动相机。30 万点压力场景将樱花场景的椭球分裂成有位移、尺度较小的样本，保留角色、Bloom、LUT 和景深流程。

| GPU | MSAA | 52,097 点平均 / P95（ms） | FPS | 300,000 点平均 / P95（ms） | FPS |
|---|---:|---:|---:|---:|---:|
| RTX 4060 Laptop | 2× | 6.20 / 7.68 | 161.3 | 8.40 / 10.20 | 119.0 |
| Iris Xe | 2× | 39.07 / 72.50 | 25.6 | 49.30 / 51.19 | 20.3 |
| Iris Xe | 1× | 22.83 / 43.96 | 43.8 | 26.91 / 28.29 | 37.2 |

Iris Xe 在两个内置竖幅方案的 2× MSAA 下达到平均 30 FPS。完整横幅使用 2× 时低于目标，切到 1× 后两种点数都超过平均 30 FPS。P95 记录了窗口呈现和较慢帧，平均值不代表每帧都能在 33.3 ms 内完成。

本机日志位于 `build-ninja/validation-v2/`，包含双卡切换与对焦读数、逐场景帧时、旧路径对照哈希以及成片校验值。
