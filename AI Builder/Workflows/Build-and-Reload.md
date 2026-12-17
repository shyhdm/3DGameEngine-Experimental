# 构建、测试与热重载

构建真相来源：`CMakeLists.txt`、`CMakePresets.json`、`src/Core/EngineHost.h`。本说明变化时同步更新索引。

## Windows 构建

使用 x64 Visual Studio C++ 开发环境；CMake 3.24+、C++20、Ninja，vcpkg 清单依赖见 `vcpkg.json`。无 Git 的 ZIP 解压后可双击 P.cmd 补齐开发工具与 LFS，安装系统软件前会提示确认。portable.flag 让发布版只读写相邻资源，不连接编译目录。新克隆推荐 `UtilitiesTools\Build.cmd -Run`，可用 `-RasterOnly` 跳过 Vulkan。PhysX 与 V-HACD 从仓库内固定包解压，Git LFS 需先安装。构建入口和外部 SDK 覆盖见根 README。

在项目根目录运行：

```powershell
cmake --preset windows-release
cmake --build out/build/windows-release --target 3DGameEngineDemo -j 2
```

`EngineEditorCode` 生成 `bin/EditorCode.dll`；`3DGameEngineDemo` 生成 `bin/EngineRuntime.dll`；`EngineHost` 生成 `bin/3DGameEngine.exe`；`EngineHostUpdate` 将新宿主暂存到 `bin/host-update/`。不要随意构建并覆盖正在运行的宿主。

宿主会后台启动构建。手动构建前先确认该构建目录没有自动 Ninja/MSVC 构建，避免两个写入者。头文件改动可能重编多个大型消费者；这与窗口是否重启是不同问题。

保存后仍自动后台增量编译，窗口继续运行。生产对象由 Ninja 记录实际包含的头文件，不再把全部引擎头文件绑定给所有对象；`cmake/MsvcDeps.cmake` 从 MSVC `/sourceDependencies` 的 UTF-8 JSON 读取实际包含文件，转成 Ninja 的 ASCII 依赖前缀，避免中文语言包和控制台代码页导致依赖丢失（需要 VS 2019 16.7+）。切换后第一次构建需要重编以建立正确依赖记录，后续只编译实际受影响的对象。头文件中的大型引擎实现仍会重编 main.h，不能保证任意修改瞬时完成。

`cmake/RuntimeAssets.cmake` 为资源与授权文件逐一建立输出依赖，`EngineRuntimeAssets` 只同步新增、变更或缺失的文件；C++ 链接后不再全量复制资源。光追 SPIR-V 的源目录发布也按文件增量执行。新增资源通过 CONFIGURE_DEPENDS 自动发现；通用构建资产同步仍不清理已删除源文件的旧副本。场景编辑另由SceneScriptMirror在启动及场景文件操作/撤销重做后即时同步运行目录的受管Scene Lua和Game.lua，按清单清理删除/重命名副本；与当前源内容完全相同的旧重命名副本可迁移清理，未知部署独有内容保留。同步不触发引擎重载，失败在Scene面板提示。离线回归：`python "AI Builder/Tests/TestIncrementalAssets.py"`；在 x64 开发环境运行 `python "AI Builder/Tests/TestIncrementalDependencies.py"` 检查中文头文件依赖、无关文件不重编和错误保留。两者可指定 --cmake 和 --ninja，不创建引擎窗口。

## 热重载边界

| 修改位置 | 构建/生效方式 | 用户窗口与场景 |
| --- | --- | --- |
| `src/EditorCode/**`、`src/Imgui/RenderConfig.h` | `EngineEditorCode`，帧边界替换 | 保留窗口与现有场景；共享数据接口不能随意改布局 |
| 其他引擎源码、普通 CMake 配置 | `3DGameEngineDemo`，重新加载 EngineRuntime | 保留外层窗口；场景可重新初始化，不能保证相机/对象/物理状态保留 |
| `src/Core/EngineHost.h`、`EngineHostBridge.h`、`EditorCodeApi.h`、`EditorCodeModule.h`、`ErrorText.h`、`ExitConfirmation.h` | `EngineHostUpdate` 暂存宿主 | 不主动关闭窗口；用户正常退出后安装，下次手动启动生效 |
| GLSL/贴图/材质等资源 | 资源各自的文件监听与重编/重载 | 按资源实现处理；并非所有 GPU 缓存都能仅靠保存即时刷新 |
| 场景 Lua | 场景重初始化 | 不等同于保留场景的 UI 替换 |
| 本导航/索引/测试文件 | 不属于当前宿主源码扫描目录 | 测试须手动构建运行；仅文档变化无需更新引擎 |

`RenderSettings.h` 和 `EditorRenderPanelApi.h` 是共享接口，修改需要引擎更新；不要仅当作标签文字修改。`EngineHostBridge.h` ABI 改动可能阻止旧宿主继续热切换，应明确告知需用户下次启动才能全部生效，不能擅自重启。

硬件光追着色器在共享 HardwareRayTracing 创建时冻结 SPIR-V。SceneRenderer::resetScene 仅重置场景数据并保留健康管线，切换/重进场景不能证明新二进制已加载。修改这类着色器后，先完成 EngineRayTracingShader 构建，再通过现有 EngineRuntime 模块热重载重建共享渲染资源；保留主窗口，确认现场 session 已变化，并要求 RayInputs 实际出现及 hardware_ray_tracing 为 true。首次驱动管线编译可能超过普通预热时限，超时不能当画面通过。

宿主扫描 src、cmake、Assets/Shaders、Assets/Scripts/Scene 中选定源码扩展和根 CMakeLists.txt。场景目录内原生cpp由CMake自动编入EngineRuntime，与该场景的data和资源同目录管理；不额外增加空Lua。新增场景源码监听属于宿主更新，通过EngineHostUpdate暂存并在下次正常启动安装，旧宿主运行期间仍可手动构建模块，保留当前窗口。改根 CMake 仍可能触发一次引擎模块重载；测试路径迁移不需要改宿主规则。

## 测试

按功能索引开启相关选项，例如 `cmake --preset windows-release -DENGINE_BUILD_CSM_TESTS=ON`。先构建对应目标，再运行 CTest；CTest 不负责重新编译。

```powershell
ctest --test-dir out/build/windows-release -N
ctest --test-dir out/build/windows-release -R '^Graphics\.DirectionalShadow$' --output-on-failure
python "AI Builder/Tests/TestShadowHistory.py"
```

`Navigation/test-catalog.json` 列出源码和声明，实际可执行列表以当前构建目录的 `ctest -N` 为准。Python GPU 脚本不是全部注册为 CTest，需阅读各自 SDK、GPU 与编译依赖。部分历史脚本仍有本机路径，应先核对，不能盲目批量运行。部分现有显卡测试会创建独立隐藏窗口，但这不是现场排查与复测的默认路径。普通画面和性能对照先按 AI Builder/README.md 使用 live-status / live-inspect / live 托管用户现有窗口，不因脚本沿用隐藏窗口而直接另开引擎。确需验证窗口生命周期或隔离故障时才运行独立测试进程并说明原因；无窗口测试正常执行。不得关闭或重启用户正在使用的主引擎窗口。

测试产物放 `out` 或任务输出目录，不写回 Tests。生产资源生成脚本仍在 UtilitiesTools。

## 失败定位

先检查构建目录 `hot-reload-build.log`；宿主退出后安装失败检查 `hot-reload-host-install-error.log`。构建失败不应结束旧程序。测试中的隔离启动器进程不能与用户主窗口混淆。

## 编辑器面板约束

- `src/EditorCode/Parameters.h` 管通用属性标签、范围和步长；`Panels.h` 管已接入分组的顺序；`Presentation/*.inl` 管展示规则。统一渲染配置绘制在 `src/Imgui/RenderConfig.h`，经 RenderConfigBridge 借用设置与 ImGui 上下文。
- 展示规则第一列是稳定查找键，不随显示文字改名；原控件 ID 应保留。文字跨 DLL 复制最多 255 字节；数值范围不得突破对象校验，动态上限继续由引擎提供。调整编辑范围不会自动改写已有对象的值。
- 借用指针只在同步调用期间有效；编辑器模块不能保留这些指针、注册指向自身代码的持久回调或改变场景所有权。
- 尚未独立的 ImGui 面板新增控件、对象写入、撤销或枚举语义变化仍可能需要引擎重载。不能声称任意面板 C++ 修改都保留场景。
- 模型源网格变化可能重建实例，不能保证保留软体形变；贴图和 GLSL 更新失败应保留上一个有效资源，修复后重试。

## 已知构建缺口

`ENGINE_BUILD_GRAPHICS_TESTS` 的旧分支引用当前仓库不存在的 `tests/GraphicsTests.h`。不要将该遗留开关当作通用测试入口；独立 AO、GI、SSR、AA、CSM 和资源测试使用各自的开关。修复该分支前先确认原测试预期覆盖范围。

## AI Builder 执行前检查

`python UtilitiesTools/AIBuilder.py doctor --feature shadows` 检查所选测试需要的构建缓存、缓存项目路径、CMake/CTest/Ninja、MSVC 的 cl/INCLUDE/LIB、PhysX 头文件和运行库、测试启用情况以及已存在的构建进程。Vulkan 编译工具给出检查结果；GPU、驱动、CUDA 是否真正兼容仍须实际运行验证。Python 标准库测试不要求完整引擎编译环境。

运行 C++ 测试需从 Visual Studio x64 开发环境启动工具。doctor 不会自动安装 SDK、修改 CMake 缓存或关闭程序。缺少测试时，先按计划的 suggested_cmake_options 核对相关开关，再手动配置；不要无差别打开所有选项。

run 使用独占文件锁防止本工具重复执行，并在执行前检查全机 Ninja/cl/CMake/MSBuild 进程；检查不到进程状态或检测到构建时拒绝执行，不结束其他程序。这是保守检查，可能阻止与本项目无关的构建；外部宿主不共享该锁，因此不能声称与后来启动的外部构建具有原子互斥。不要在测试期间继续改宿主监听的源码来触发另一个构建。

普通 CTest 不会自动执行未登记的独立 Vulkan/NRD 脚本或性能基准。这些条目会列入 manual_scripts / not_executed；报告 passed 仅代表本次选定并执行的测试通过，不表示整个引擎或 GPU 脚本全部通过。

## 日常启动项与测试产物

日常 windows-debug/windows-release 构建目录只用于原有引擎启动，不得为 AI 复测在其中开启 ENGINE_BUILD_*TESTS 或添加测试启动项。需要独立编译的测试放到项目外的专用测试构建目录，完成后删除临时测试 EXE；不新增引擎启动配置。 现有测试命令中的测试开关和 --test-dir 应指向该专用目录；不要重新污染日常缓存。

玩家角色控制器使用SDK原生PxCapsuleController；CCT及质量/网格重叠扩展源码随engine_physx_drag使用引擎CRT编译，无需额外SDK DLL或/MD静态扩展库。无窗口回归 `python "AI Builder/Tests/TestPlayerController.py" --build-dir out/build/windows-release --output <项目外目录>`，需x64开发环境；不改变日常构建测试开关。

## C++ 头文件实现约定

项目自有实现与测试统一使用 `.h`；根构建对目标中的头文件入口显式设置 `LANGUAGE CXX` 与 `HEADER_FILE_ONLY FALSE`，保留原来的独立编译边界。普通被包含头文件不作为额外编译入口，跨入口共享定义使用 inline 或类内实现。独立 MSVC 测试命令使用 `/TP`。

场景独有实现全部放在对应场景目录，各类型头文件直接参与构建并自行注册，无需场景统一入口，不在引擎中硬编码具体场景类型。新增或删除类型头文件由 CONFIGURE_DEPENDS 触发重新配置；修改被包含头文件由编译器依赖追踪触发增量构建。第三方库的原始 C++ 源码和构建输出不迁移。
