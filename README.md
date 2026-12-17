# 3DGameEngine

Windows x64 的 C++20 编辑器和实时渲染引擎。首次构建会从项目内校验并解压 PhysX，使用 Visual Studio 自带的 vcpkg 安装其余基础依赖。

## 首次运行

1. 安装 Git for Windows 和 Git LFS，确保当前账号有仓库读取权限。
2. 在 Visual Studio Installer 中安装“使用 C++ 的桌面开发”，包含 MSVC x64 工具、Windows SDK、适用于 Windows 的 C++ CMake 工具（CMake 3.24+ 和 Ninja）以及 vcpkg。运行时使用支持 OpenGL 的独显和合适的驱动，GPU 物理需要支持 CUDA 的 NVIDIA 显卡。建议使用较短的本地目录。
3. 在 PowerShell 中执行以下命令。地形纹理通过 Git LFS 传输，约 3.4 GB。下面的命令以较低并发和较长超时拉取，避免网络较慢时克隆中断。

```powershell
git lfs install
git -c lfs.concurrenttransfers=3 -c lfs.activitytimeout=300 clone https://github.com/shyhdm/3DGameEngine.git
cd 3DGameEngine
.\Build.cmd -Run
```

普通 git clone 也可使用。已有克隆直接执行最后一行。若下载中断，进入仓库执行 `git -c lfs.concurrenttransfers=3 -c lfs.activitytimeout=300 lfs pull`，再运行构建。GitHub 的源代码 ZIP 可能只含 LFS 指针。第一次构建需要联网访问 GitHub 和 vcpkg 下载源。

## 构建选项

- `Build.cmd` 生成 Release，程序位于 `out/build/windows-release/bin/3DGameEngine.exe`。需要保留同目录的 DLL、assets 和 Licenses。
- `Build.cmd -Preset windows-debug -Jobs 2` 生成 Debug。内存不足时使用 `-Jobs 1`。
- `Build.cmd -RasterOnly -Run` 跳过 Vulkan 路径。默认按本机环境检测 Vulkan SDK 与 glslangValidator，NRD 还需要 DXC。首次安装 SDK 后重新运行构建脚本。
- 已配置 x64 开发者终端的用户也可直接运行 `cmake --preset windows-release` 和 `cmake --build --preset windows-release --target EngineHost --parallel 2`。
- 引擎运行期间会自动增量构建。手动完整构建前请先退出该克隆的编辑器，避免占用文件。

## 依赖及维护

[PhysX 5.10.0 与 V-HACD](ThirdParty/PhysX/README.md) 使用固定版本，基础库由 [vcpkg 清单](vcpkg.json) 指定。旧工作区的 CMakeCache 可能保留本机 SDK 设置，迁移时建议使用新克隆或新的构建目录。项目使用 Windows x64 的 MSVC ABI，不支持直接在 macOS 或 Linux 上构建。

完整性检查可运行 `git lfs fsck` 和 `python "AI Builder/Tests/TestPortableCheckout.py"`。Python 仅用于额外检查，不是构建脚本的依赖。
