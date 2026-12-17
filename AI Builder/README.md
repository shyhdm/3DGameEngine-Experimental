# AI Builder：项目导航与修改入口

**AI 每次修改项目前先读根目录 `AGENTS.md` 和本页，再查相关功能索引。**

## 定位与维护

1. 运行 `python UtilitiesTools/UpdateAIIndex.py --check`，查看新增、修改、删除的源码；清单过期时先核对相关源码。
2. 运行 `python UtilitiesTools/UpdateAIIndex.py --find 阴影` 按关键词查询，或查 [功能速查表](Navigation/Feature-Map.md) 和 [结构化索引](Navigation/project-index.json)。
3. 阅读命中的入口、关联实现和测试；构建或重载前查 [构建与热重载](Workflows/Build-and-Reload.md)。源码是最终依据。
4. 修改或新增功能时同步编辑索引，完成对应验证后运行 `--refresh`、`--check` 和 `git diff --check`。不要仅刷新哈希代替审阅功能说明，也不要将旧报告当成本次测试结果。

## 索引字段

`id` 唯一标识功能；`keywords` 包含用户可能使用的中文/英文关键词；`entry` 是首读入口；`related` 是关联实现和着色器；`test_files` 是测试或夹具；`ctest` 是注册名；`cmake_options` 是构建开关；`notes` 记录边界、限制与重要设计决定。可选 `script_tests` 注册独立脚本，`kind` 为 `python-stdlib` 或 `manual`；只有明确注册的标准库 Python 测试自动执行。

新增功能补条目，移动或删除文件同步修正引用。不要复制整段源码、临时 PID、某次 FPS 或大量易过期常量。构建和热重载流程变化时更新统一说明，不再新增重复的目录 README 或一次性记录文档。

项目自有 C++ 代码全部使用 `.h`，包括独立编译入口与测试。新增入口需同步设置 C++ 编译语言；场景类型头文件由构建直接发现并自行注册，无需场景统一入口。第三方及构建生成代码不在此规则内。

## 文件归属

| 位置 | 用途 |
| --- | --- |
| `Navigation/project-index.json` | 人工维护的功能定位索引 |
| `Navigation/Feature-Map.md` | 从功能索引生成的人类速查表 |
| `Navigation/source-manifest.json` | 源码路径与哈希，按变化查阅，不必全文读取 |
| `Navigation/test-catalog.json` | 测试文件、目标及 CMake 声明；不代表已启用或通过 |
| `Workflows/Build-and-Reload.md` | 构建、测试、面板编辑与热重载规则 |
| `Tests` | 回归测试、独立 GPU 驱动、测试夹具、专用头文件和性能基准 |
| `Profiles` | 可直接重放的场景、相机、渲染开关和采样配置 |
| 根目录 `UtilitiesTools` | 资源生成、构建辅助及索引维护工具 |

自动文件由 `UtilitiesTools/UpdateAIIndex.py --refresh` 生成，不直接编辑。`--check` 只读；`--refresh` 验证人工索引后更新清单，不自动理解功能语义或执行引擎测试。工具仅依赖 Python 标准库；回归命令为 `python "AI Builder/Tests/TestAIIndex.py"`。

清单覆盖 src、文本着色器、Lua、cmake、UtilitiesTools、Tests 和根构建配置；不扫描 out、ThirdParty 或二进制资源。新增代码目录时同步扩展工具的扫描范围。

路径相对于项目根目录，命令行和 CMake 中的 `AI Builder` 路径必须加引号。主构建入口仍为根 CMakeLists.txt、CMakePresets.json 和 cmake。UtilitiesTools 中的 PrefilterEnvironment.py、PrefilterSheen.py 用于生产资源预滤波，依赖 NumPy；后者复用前者。

## 按改动定位与复测

```powershell
python UtilitiesTools/AIBuilder.py plan
python UtilitiesTools/AIBuilder.py plan --path src/Rendering/ShadowMap.h
python UtilitiesTools/AIBuilder.py plan --query 阴影模糊
python UtilitiesTools/AIBuilder.py doctor --feature shadows
python UtilitiesTools/AIBuilder.py run --feature ai-navigation
```

默认从 Git HEAD 到工作区读取已暂存、未暂存、删除及未跟踪文件，可用 `--base` 换基准。`--path`、`--feature` 可重复指定；指定后不再混入其他工作区改动。`plan` 和 `doctor` 只读，不编译、不配置、不重启程序。

计划列出命中功能与依据、入口文件、构建目标、CTest 名称、未归属代码和需单独处理的 GPU 脚本。只改测试源文件时优先选择其对应目标；公共构建配置变化时扩大到全部已索引功能。关联索引不能替代头文件传递依赖分析或人工审阅；广泛接口变化时应扩大复测范围。

`run` 才执行：环境检查 → 构建所选目标 → 精确匹配 CTest → 已注册 Python 测试。失败立即停止，缺少所选 CTest 的结果不能算通过。结果和日志默认在 `out/ai-builder/<时间>/`，可用 `--report-dir` 指定新的目录；报告明确列出未执行脚本。不自动开启 CMake 开关，未启用测试会阻止执行并列出待核对的构建选项。工具和测试继续各归原目录，不额外新增说明文件。


## 通用现场检查与复测

**默认使用用户当前已打开的引擎窗口进行 AI 托管排查和复测，不为普通渲染、参数、材质、相机实验另开后台或隐藏引擎窗口。** 先运行 live-status 确认连接，用 live-inspect 读取现场，再通过 live 执行可重复实验。多个窗口时明确选择目标 PID；最小化或模块重载不构成另开引擎的理由，优先恢复或重新连接原窗口。

已有脚本自建窗口不是必须使用独立窗口的理由；先检查是否能用现场配置完成。接口缺少所需能力时如实说明并评估扩展，不能宣称能够任意调用 C++ 或操作所有面板。只有启动/退出、窗口生命周期或故障隔离等确实需要隔离的测试才另用测试进程，并说明原因；引擎无响应时先保留日志和现场，不擅自重启。编译及无窗口的协议、逻辑测试不受此限制。

仅排查和复测时不改写原始代码、场景、材质或资源文件，不执行保存、覆盖或自动保存；只做临时运行操作，结束后恢复可恢复状态，报告与截图放到独立输出目录。场景切换或物理操作可能无法完整恢复现场，应先评估；需要修复代码时以用户另行给出的修改授权为准。实际控制窗口必须显示下述托管提示，只读查询不冒充正在托管。

```powershell
python UtilitiesTools/AIBuilder.py live-status
python UtilitiesTools/AIBuilder.py live-inspect
python UtilitiesTools/AIBuilder.py live --profile "AI Builder/Profiles/ssr-room.json"
python UtilitiesTools/AIBuilder.py live --profile "AI Builder/Profiles/ao-room.json"
python UtilitiesTools/AIBuilder.py live --profile "AI Builder/Profiles/camera-route.json"
```

协议版本 2，通过开发模式 `out/runtime-probe/<进程号>` 本地邮箱连接。多个引擎用 `--pid`；模块重载使 session 改变，本次测试必须作废并重新连接。不提供任意代码执行或网络端口。

`live-inspect` 只读当前场景、相机、对象、主要材质、刚软体标记及诊断信息，不接管窗口。`live` 才进入托管：窗口顶部正中显示 **AI托管中...**，边缘显示蓝色渐变描边；点击 **结束托管** 可取消。成功、取消、异常或超时都会解除托管；后台分析代码不显示托管标记。先显示提示，再执行可能较慢的场景切换。

### 配置操作

- `scene` 指场景名，`@current` 表示当前场景；不写 `camera` 时借用当前相机姿态。明确的相机包含 position、yaw、pitch、fov。
- `settings_base` 为 current 或 defaults；公共 `settings` 及每个 variant 的 settings 依次覆盖，阶段之间不继承上一阶段的临时修改。current 指接管前的设置，切到另一个场景不会自动改用目标场景的 settings-overrides；验证目标场景外观时须在实验中明确提供相应设置和相机。
- 支持 AO/SSR/SSGI、Bloom、雾、镜头耀斑、天空、光追、深度与背面剔除开关；AA 模式；曝光、环境强度、阴影距离；AO/SSR/SSGI 质量、半径/距离、强度。具体范围由协议和客户端共同校验，未知字段拒绝执行。
- 公共或分阶段 `objects` 用精确、唯一的 name 定位对象；material 可临时改 roughness、metallic、opacity、color，涵盖主材质和已有材质槽，结束后回滚。不提供任意删除对象或编辑物理属性。
- 暂停模拟时可指定顶层 `"preview_prefab":{"name":"CarConcept","position":[0,0,0]}` 临时放置单个已有预制件，关闭碰撞，托管结束后自动移除。该选项用于渲染对照，不测试物理开销。
- 每个 variant 可指定 camera，或 camera_path；路径由 2～64 个带 t（0 到 1）的完整相机点组成，按采样帧线性插值，yaw 取最短转角。CSV 同时记录相机位置与角度。
- `expected_passes` 是可选的实际绘制通道断言，例如 SSR trace、AO evaluate。未出现所需通道时继续预热，采样开始后通道改变则失败，不能只凭设置开关算通过。
- 默认暂停模拟、固定渲染时间、隐藏编辑器；可用 pause_simulation、fixed_time、require_stable_image 控制。动态模拟不能保证重复状态一致，必须另外设计实验。
- 预热同时检查配置的最短时间、帧数、画面稳定及流式状态；最多等待 timeout_seconds。采样期不做同步截图读回；截图和托管展示审计在独立帧采集。

### 结果含义

没有 comparison 时返回 **captured**，只代表采集完成，不声称画面正确。配置 comparison 可指定 reference、candidate、repeat 索引，以及 expect_change、min_effect_mae/max_effect_mae、max_control_mae。图像断言与性能分别判定；重复基线的 GPU 均值漂移超过 20% 时，性能标为 inconclusive，不给出误导性差值。

结果默认在 `out/ai-builder-live/<时间>`，包括请求、连接信息、CSV、干净截图、对照图、takeover.png（托管提示展示审计）和 JSON。用 `--report-dir` 指定新目录。干净截图在提示层前采集，提示不会成为画面差异。GPU 时间为异步场景计时，须检查有效样本数量；measured 不代表隔离了其他游戏的 GPU 负载。

结束后恢复临时材质、原场景与相机，原编辑器设置不覆盖。切换场景可能重建对象，暂停模拟也不等于保存完整物理状态；不要在托管期间手动切场景、改窗口尺寸或触发代码热更新。通用操作帮助收集证据，不能代替 AI 判断和针对问题编写断言。

手动集成测试 `python "AI Builder/Tests/TestLiveTakeover.py" --pid <进程号> --output <新目录>` 需当前窗口已在 GITestRoom，验证托管可见、取消、部分材质编辑失败及回滚；不会启动引擎，常规离线测试不会自动运行它。
