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

## 文件归属

| 位置 | 用途 |
| --- | --- |
| `Navigation/project-index.json` | 人工维护的功能定位索引 |
| `Navigation/Feature-Map.md` | 从功能索引生成的人类速查表 |
| `Navigation/source-manifest.json` | 源码路径与哈希，按变化查阅，不必全文读取 |
| `Navigation/test-catalog.json` | 测试文件、目标及 CMake 声明；不代表已启用或通过 |
| `Workflows/Build-and-Reload.md` | 构建、测试、面板编辑与热重载规则 |
| `Tests` | 回归测试、独立 GPU 驱动、测试夹具、专用头文件和性能基准 |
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
