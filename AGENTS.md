# AI 修改项目必读入口

**每次定位问题、修改或新增项目代码前，必须先阅读 `AI Builder/README.md`，再查 `AI Builder/Navigation/project-index.json` 中的相关功能。**

- 先查索引，再读取相关的当前源码。源码是最终依据，不把索引当作已验证的运行结果。
- 运行 `python UtilitiesTools/UpdateAIIndex.py --check` 检查索引路径、测试引用和源码变化；有变更时先审阅差异。
- 修改或新增功能时，同步编辑相关功能的入口、关联文件、搜索关键词、测试与注意事项；必要时添加功能条目。不要只刷新哈希代替维护说明。
- 完成后运行 `python UtilitiesTools/UpdateAIIndex.py --refresh`，再运行 `--check`。刷新只更新自动清单，不会自动理解或修订功能说明。
- 构建/资源生产工具留在 `UtilitiesTools`；测试、测试夹具、测试专用头文件和性能基准放在 `AI Builder/Tests`；导航与工作资料放在 `AI Builder` 的其他子目录。
- 构建和热重载前读 `AI Builder/Workflows/Build-and-Reload.md`。普通代码修改保留现有引擎主窗口，禁止为验证修改主动关闭并重启用户窗口。引擎 DLL 更新仍可能重新初始化场景，不能承诺保留所有运行状态。
- 用户允许其他游戏保持运行；记录性能测试环境，不擅自结束其他程序。不要并行启动多个构建写入同一个构建目录。
- 对本次任务运行相应测试，报告实际结果与未验证项。不要把旧报告当成本次复测。

- 修改后先用 `python UtilitiesTools/AIBuilder.py plan` 查看功能与测试建议；需要针对本次文件时使用 `--path` 或 `--feature`，避免将其他未提交改动混入。构建执行前运行 doctor；run 才会执行测试。人工核对未归属代码、传递依赖和未执行的 GPU 脚本，不将自动计划视为完整覆盖证明。
