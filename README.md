# 3D游戏引擎（实验版）

## 下载与启动（Windows 64 位）

1. 点击 [下载 ZIP](https://github.com/shyhdm/3DGameEngine-Experimental/archive/refs/heads/main.zip)，或选择 **Code → Download ZIP**。
2. 将压缩包完整解压到本地文件夹。
3. 双击 **P.cmd**，按提示确认安装，等待引擎自动启动。

首次运行需要联网下载依赖和资源，并编译引擎。以后双击 **P.cmd** 即可启动。

<details>
<summary>安装说明与开发者指南</summary>

**只想体验**：如果拿到的是免编译 ZIP，先完整解压到可写目录，再双击 `P.cmd` 或 `3DGameEngine.exe`。保留 portable.flag 和旁边所有文件，不需要 Git、Visual Studio 或 Vulkan SDK。需要 Windows x64、支持 OpenGL 和 Vulkan 的显卡及驱动，GPU 物理使用 NVIDIA CUDA。

**从 GitHub 下载源码**：选择 Code → Download ZIP，完整解压到较短的本地路径，双击 `P.cmd`。请勿在压缩包内运行。

- 使用 Windows 的 WinGet 检查和安装缺少的 Git、Git LFS、Visual Studio Community（或补齐已有 IDE 的 C++ 工具）和 Vulkan SDK。已有完整 C++ 编译工具链时不重复安装 IDE。按提示确认安装、系统权限和相关许可。如果要求重启，重启后再次双击。
- 安装 App Installer 才能使用 WinGet。安装软件、下载约 3.4 GB 的纹理和首次构建需要联网，建议预留几十 GB 空间。私有仓库需要 GitHub 读取权限。
- 没有 .git 的源码 ZIP 也支持从原仓库补齐 LFS 文件，默认并行下载 4 个地形文件，显示总进度、速度和预计剩余时间。临时网络错误会自动重试。中断后请保留原文件夹并再次双击 `P.cmd`，支持续传时会利用已下载的部分。下载后核对大小和 SHA-256。全部就绪后自动编译并启动。后续双击 P.cmd 直接启动已有版本。更新源码后可用 UtilitiesTools\Build.cmd -Run 重新构建。也可以直接运行 `out/build/windows-release/bin/3DGameEngine.exe`。
- 可选命令：`P.cmd -CheckOnly` 仅检查环境，`P.cmd -BuildOnly` 仅准备环境并构建，`P.cmd -RasterOnly` 跳过 Vulkan SDK。开发者可在 x64 开发者终端完成 Release 构建后运行 `python UtilitiesTools/PackageWindows.py 3DGameEngine-Windows-x64.zip`，从干净的构建目录打包，发布前请检查资源许可。

## Git 克隆方式

1. 安装 Git for Windows 和 Git LFS，确保当前账号有仓库读取权限。
2. 在 Visual Studio Installer 中安装“使用 C++ 的桌面开发”，包含 MSVC x64 工具、Windows SDK、适用于 Windows 的 C++ CMake 工具（CMake 3.24+ 和 Ninja）以及 vcpkg。运行时使用支持 OpenGL 的独显和合适的驱动，GPU 物理需要支持 CUDA 的 NVIDIA 显卡。建议使用较短的本地目录。
3. 在 PowerShell 中执行以下命令。地形纹理通过 Git LFS 传输，约 3.4 GB。下面的命令以较低并发和较长超时拉取，避免网络较慢时克隆中断。

```powershell
git lfs install
git -c lfs.concurrenttransfers=3 -c lfs.activitytimeout=300 clone https://github.com/shyhdm/3DGameEngine-Experimental.git
cd 3DGameEngine-Experimental
.\UtilitiesTools\Build.cmd -Run
```

普通 git clone 也可使用。已有克隆直接执行最后一行。若下载中断，进入仓库执行 `git -c lfs.concurrenttransfers=3 -c lfs.activitytimeout=300 lfs pull`，再运行构建。GitHub 的源代码 ZIP 可能只含 LFS 指针。第一次构建需要联网访问 GitHub 和 vcpkg 下载源。

## 构建选项

- `UtilitiesTools\Build.cmd` 生成 Release，程序位于 `out/build/windows-release/bin/3DGameEngine.exe`。需要保留同目录的 DLL、assets 和 Licenses。
- `UtilitiesTools\Build.cmd -Preset windows-debug -Jobs 2` 生成 Debug。内存不足时使用 `-Jobs 1`。
- `UtilitiesTools\Build.cmd -RasterOnly -Run` 跳过 Vulkan 路径。默认按本机环境检测 Vulkan SDK 与 glslangValidator，NRD 还需要 DXC。首次安装 SDK 后重新运行构建脚本。
- 已配置 x64 开发者终端的用户也可直接运行 `cmake --preset windows-release` 和 `cmake --build --preset windows-release --target EngineHost --parallel 2`。
- 引擎运行期间会自动增量构建。手动完整构建前请先退出该克隆的编辑器，避免占用文件。

## 依赖及维护

[PhysX 5.10.0 与 V-HACD](ThirdParty/PhysX/README.md) 使用固定版本，基础库由 [vcpkg 清单](vcpkg.json) 指定。旧工作区的 CMakeCache 可能保留本机 SDK 设置，迁移时建议使用新克隆或新的构建目录。项目使用 Windows x64 的 MSVC ABI，不支持直接在 macOS 或 Linux 上构建。

完整性检查可运行 `git lfs fsck` 和 `python "AI Builder/Tests/TestPortableCheckout.py"`。Python 仅用于额外检查，不是构建脚本的依赖。

</details>
