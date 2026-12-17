[CmdletBinding()]
param([switch]$RasterOnly,[switch]$BuildOnly,[switch]$CheckOnly)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
Set-Location -LiteralPath $root
if (![Environment]::Is64BitOperatingSystem) { throw '需要 Windows x64。' }
$installer=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer'
$vswhere=Join-Path $installer 'vswhere.exe'
$components=@('Microsoft.VisualStudio.Component.VC.Tools.x86.x64','Microsoft.VisualStudio.Component.VC.CMake.Project','Microsoft.VisualStudio.Component.Vcpkg')
function Find-Compiler {
    if (Test-Path -LiteralPath $vswhere) {
        & $vswhere -latest -products '*' -version '[17.0,)' -requires @components -property installationPath
    }
}
function Refresh-Tools {
    $env:Path=[Environment]::GetEnvironmentVariable('Path','Machine')+';'+[Environment]::GetEnvironmentVariable('Path','User')+';'+$env:Path
    foreach($scope in 'Machine','User'){
        $sdk=[Environment]::GetEnvironmentVariable('VULKAN_SDK',$scope)
        if ($sdk) { $env:VULKAN_SDK=$sdk }
    }
}
function Test-Vulkan {
    return ($env:VULKAN_SDK -and (Test-Path "$env:VULKAN_SDK\Bin\glslangValidator.exe") -and (Test-Path "$env:VULKAN_SDK\Bin\dxc.exe") -and (Test-Path "$env:VULKAN_SDK\Lib\vulkan-1.lib"))
}
function Test-Lfs {
    if (!(Get-Command git.exe -ErrorAction SilentlyContinue)) { return $false }
    git lfs version | Out-Null
    return $LASTEXITCODE -eq 0
}
function Install-Tool([string]$id,[string]$options='') {
    $params=@('install','--id',$id,'--exact','--source','winget','--no-upgrade')
    if ($options) { $params+=@('--override',$options) }
    Write-Host "安装 $id"
    & winget.exe @params
    if ($LASTEXITCODE -ne 0) { throw "$id 安装没有完成。若提示重新启动，请重启后再次运行 P.cmd。" }
    Refresh-Tools
}
$missing=@()
if (!(Get-Command git.exe -ErrorAction SilentlyContinue)) { $missing+='Git' }
if (!(Test-Lfs)) { $missing+='Git LFS' }
if (!(Find-Compiler)) { $missing+='Visual Studio C++、Windows SDK、CMake、vcpkg' }
if (!$RasterOnly -and !(Test-Vulkan)) { $missing+='Vulkan SDK' }
if ($missing.Count) {
    Write-Host ('需要安装或补充的工具：'+($missing -join '，'))
    if ($CheckOnly) { return }
    if (!(Get-Command winget.exe -ErrorAction SilentlyContinue)) { throw '请先从 Microsoft Store 安装或更新应用安装程序 (App Installer)，然后再次运行 P.cmd。' }
    Write-Host '可能需要下载数 GB 文件、管理员确认和接受软件许可。安装前请保存工作并退出 Visual Studio。'
    if ((Read-Host '按 Enter 开始，输入 N 取消') -ne '') { throw '已取消。' }
    if (!(Get-Command git.exe -ErrorAction SilentlyContinue)) { Install-Tool 'Git.Git' }
    if (!(Test-Lfs)) { Install-Tool 'GitHub.GitLFS' }
    if (!(Test-Lfs)) { throw 'Git LFS 尚不可用，请重新打开 P.cmd。' }
    if (!(Find-Compiler)) {
        $existing=$null
        if (Test-Path $vswhere) { $existing=& $vswhere -latest -products Microsoft.VisualStudio.Product.Community Microsoft.VisualStudio.Product.Professional Microsoft.VisualStudio.Product.Enterprise -version '[17.0,)' -property installationPath }
        $flags='--passive --norestart --add Microsoft.VisualStudio.Workload.NativeDesktop --includeRecommended --add Microsoft.VisualStudio.Component.Vcpkg'
        if ($existing) {
            $op=Start-Process -FilePath (Join-Path $installer 'setup.exe') -ArgumentList ('modify --installPath "'+$existing+'" '+$flags) -Verb RunAs -Wait -PassThru
            if ($op.ExitCode) { throw "请检查 Visual Studio 安装器，完成安装后重新运行 P.cmd。退出码 $($op.ExitCode)" }
        } else {
            Install-Tool 'Microsoft.VisualStudio.2022.Community' ("--wait "+$flags)
        }
        if (!(Find-Compiler)) { throw '缺少 Visual Studio C++ 工具，请完成安装或重启后重试。' }
    }
    if (!$RasterOnly -and !(Test-Vulkan)) {
        try { Install-Tool 'KhronosGroup.VulkanSDK' } catch { Write-Warning $_.Exception.Message }
        if (!(Test-Vulkan)) {
            Write-Warning 'Vulkan SDK 暂不可用，将继续构建普通光栅版。'
            $RasterOnly=$true
        }
    }
}
Write-Host '开发工具检查通过。'
if ($CheckOnly) { return }
$scripts=Join-Path $root 'Assets\Scripts'
$config=[IO.File]::ReadAllText((Join-Path $scripts 'Config\Game.lua'))
foreach ($match in [regex]::Matches($config,'file\s*=\s*"(Scene/[^"]+/data/scene\.json)"')) {
    if (!(Test-Path -LiteralPath (Join-Path $scripts $match.Groups[1].Value))) {
        throw "找不到场景文件 $($match.Groups[1].Value)。请完整解压 ZIP，确保中文文件名没有乱码。"
    }
}
if (!(Test-Path -LiteralPath '.git')) { & "$PSScriptRoot\Restore-Terrain.ps1" }
& "$PSScriptRoot\Build.ps1" -Run:(!$BuildOnly) -RasterOnly:$RasterOnly
