# 功能导航（自动生成）

人工编辑 project-index.json 后刷新本表；路径相对于项目根目录。

| 功能 / id | 关键词 | 首读入口 | 测试 |
| --- | --- | --- | --- |
| 启动、后台构建与热重载<br>`host-reload` | 窗口重启、启动器、热更新、DLL、宿主、后台编译、退出确认、ESC、关闭窗口 | [`src/Core/EngineHost.cpp`](../../src/Core/EngineHost.cpp) | Editor.HostUpdate<br>Editor.HostInput<br>Editor.CodeReload<br>Editor.ErrorText |
| 渲染配置与编辑器面板<br>`settings-ui` | ImGui、面板、参数、渲染标签、光照标签、图形标签、各向异性过滤、纹理过滤、天空盒、天空下拉 | [`src/Imgui/RenderConfig.h`](../../src/Imgui/RenderConfig.h)<br>[`src/Rendering/Graphics/RenderSettings.h`](../../src/Rendering/Graphics/RenderSettings.h) | Editor.CodeReload |
| 普通渲染、材质与资源<br>`raster` | PBR、材质、贴图、曝光、光照、着色器、shader、各向异性过滤、纹理过滤、GGX掠射角、高光黑条、Smith visibility | [`src/Rendering/SceneRenderer.h`](../../src/Rendering/SceneRenderer.h) | Graphics.ResourceReload |
| 太阳级联阴影与局部光阴影<br>`shadows` | CSM、阴影、模糊、覆盖、远处阴影、近层、shadow | [`src/Rendering/DirectionalShadowView.h`](../../src/Rendering/DirectionalShadowView.h)<br>[`src/Rendering/ShadowMap.h`](../../src/Rendering/ShadowMap.h) | Graphics.DirectionalShadow<br>Graphics.CascadedShadowSampling<br>Graphics.CascadedShadowRoom<br>Graphics.CascadedShadowTerrain |
| 屏幕空间环境光遮蔽<br>`ao` | AO、SSAO、遮蔽、接触暗部 | [`src/Rendering/Effects/AmbientOcclusion.h`](../../src/Rendering/Effects/AmbientOcclusion.h) | Graphics.AmbientOcclusion<br>Graphics.AmbientOcclusionTerrain<br>Graphics.ScreenSpaceResolution |
| 局部间接光<br>`ssgi` | SSGI、反弹、花斑、摩尔纹、颜色渗透、间接光 | [`src/Rendering/Effects/ScreenSpaceGI.h`](../../src/Rendering/Effects/ScreenSpaceGI.h) | Graphics.ScreenSpaceGI<br>Graphics.ScreenSpaceGITerrain<br>Graphics.ScreenSpaceGIVisibility<br>Graphics.ScreenSpaceResolution |
| 局部反射<br>`ssr` | SSR、地板反射、深度反射、反射断裂、视角反射 | [`src/Rendering/Effects/ScreenSpaceReflections.h`](../../src/Rendering/Effects/ScreenSpaceReflections.h) | Graphics.ScreenSpaceReflections<br>Graphics.ScreenSpaceReflectionsTerrain<br>Graphics.ScreenSpaceReflectionVisibility<br>Graphics.ScreenSpaceResolution |
| 抗锯齿<br>`aa` | FXAA、SMAA、TAA、锯齿、抖动、拖影 | [`src/Rendering/Effects/AntiAliasingEffect.h`](../../src/Rendering/Effects/AntiAliasingEffect.h) | Graphics.AntiAliasing<br>Graphics.AntiAliasingScene<br>Graphics.AntiAliasingTerrain |
| 天空、泛光与体积效果<br>`environment` | 天空盒、Bloom、镜头耀斑、体积光、雾、环境贴图 | [`src/Rendering/EnvironmentLighting.h`](../../src/Rendering/EnvironmentLighting.h)<br>[`src/Rendering/Effects/VolumetricFog.h`](../../src/Rendering/Effects/VolumetricFog.h) | 见结构化索引中的脚本/说明 |
| 硬件光追、去噪与探针<br>`raytracing` | 光线追踪、RT、Vulkan、NRD、RC、卡顿、反射、GI | [`src/Rendering/RayTracing/RayReflections.h`](../../src/Rendering/RayTracing/RayReflections.h)<br>[`src/Rendering/RayTracing/HardwareRayTracing.h`](../../src/Rendering/RayTracing/HardwareRayTracing.h) | Rendering.RayGeometrySlots |
| 超大地形、LOD、流式加载与编辑<br>`terrain` | 地形、TerrainDemo、LOD、高速移动、刷地形、地形碰撞、POM、视差遮蔽、凹凸幅度、各向异性过滤、纹理过滤、凸起阴影、坡面POM、POM距离LOD、远处法线回退、全域草地、base_texture、满铺纹理、棋盘格、统一纹理缩放、checkerboard、边界小山、比奇堡、地图边界、海绵宝宝海滩、spongebob_beach、可选贴图、缺失贴图、POM高度图检测、地形材质名称热更新 | [`src/Scene/TerrainData.h`](../../src/Scene/TerrainData.h)<br>[`src/Rendering/TerrainWorldLod.h`](../../src/Rendering/TerrainWorldLod.h) | Editor.Terrain<br>Editor.TerrainProgressiveLOD<br>Editor.TerrainMaterial<br>Editor.TerrainResolution |
| 场景、对象与 Lua<br>`scene-lua` | 场景重置、Lua、场景加载、对象、相机、场景归属、场景分类、Standard、Test、scene_group、场景右键菜单、新建场景、重命名场景、删除场景 | [`src/Scene/StandardScene.h`](../../src/Scene/StandardScene.h)<br>[`src/Scene/Scene.h`](../../src/Scene/Scene.h) | Editor.LuaReload |
| 选择、撤销、预置件及预览<br>`editor-prefab` | 编辑器、选择、撤销、预置件、prefab、预览、gizmo | [`src/Editor/SceneInteraction.h`](../../src/Editor/SceneInteraction.h)<br>[`src/Scene/Prefab.h`](../../src/Scene/Prefab.h) | Editor.PrefabLivePreview<br>Editor.PhysicsTypeSwitch |
| 物理、刚体、软体与铰链<br>`physics` | PhysX、碰撞、刚体、软体、穿透、铰链、CPU/GPU | [`src/Physics/PhysicsWorld/PhysicsWorld.h`](../../src/Physics/PhysicsWorld/PhysicsWorld.h) | Physics.SoftBody<br>Physics.SoftBodyBatchCache<br>Physics.ImportedSoftBody<br>Physics.ImportedSoftHinge<br>Physics.SoftAssemblyCollision<br>Physics.SoftRigidAssemblyCollision<br>Physics.SoftAssemblyDynamicDrag<br>Physics.StaticImportedSoftImpact |
| 帧时间、资源占用与性能基准<br>`diagnostics` | 帧率、掉帧、尖峰、性能、GPU、CPU、DrawCall、显存 | [`src/Diagnostics/Profiler.h`](../../src/Diagnostics/Profiler.h)<br>[`src/Diagnostics/DrawCalls.h`](../../src/Diagnostics/DrawCalls.h) | 见结构化索引中的脚本/说明 |
| 构建配置与依赖<br>`build` | CMake、Ninja、编译、链接、依赖、测试开关、增量编译、资源复制、编译慢 | [`CMakeLists.txt`](../../CMakeLists.txt)<br>[`CMakePresets.json`](../../CMakePresets.json) | 见结构化索引中的脚本/说明 |
| AI 导航、功能索引与维护工具<br>`ai-navigation` | AI Builder、索引、导航、定位、测试目录、按改动测试、环境检查、复测计划 | [`AGENTS.md`](../../AGENTS.md)<br>[`AI Builder/README.md`](../../AI%20Builder/README.md)<br>[`UtilitiesTools/UpdateAIIndex.py`](../../UtilitiesTools/UpdateAIIndex.py)<br>[`UtilitiesTools/AIBuilder.py`](../../UtilitiesTools/AIBuilder.py) | 见结构化索引中的脚本/说明 |
| 通用现场检查、参数实验与可见 AI 托管<br>`runtime-probe` | 自动复测、固定视角、SSR对比、实时诊断、live、复现条件、AI托管中、蓝色渐变边框、现场快照、相机路线、材质对照、当前窗口、不另开后台窗口、优先现场复测 | [`UtilitiesTools/LiveProbe.py`](../../UtilitiesTools/LiveProbe.py)<br>[`src/Core/RuntimeProbe.h`](../../src/Core/RuntimeProbe.h) | Tools.RuntimeProbeProtocol |
| 编辑/测试模式与场景实例持久化<br>`scene-document` | 模式、保存场景、Ctrl+S、未保存、星号、场景数据、实例属性、scene_instances、保存卡顿、超大地形保存、地形分块归档、materialRef | [`src/Core/Application.h`](../../src/Core/Application.h)<br>[`src/Editor/SceneArchive.h`](../../src/Editor/SceneArchive.h) | 见结构化索引中的脚本/说明 |

关联实现、着色器、测试文件、构建开关与限制见 project-index.json。
