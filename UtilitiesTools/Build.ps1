[CmdletBinding()]
param(
    [ValidateSet('windows-release','windows-debug')][string]$Preset='windows-release',
    [ValidateRange(1,64)][int]$Jobs=2,
    [switch]$Run,
    [switch]$RasterOnly
)
$ErrorActionPreference='Stop'
$projectRoot=Split-Path -Parent $PSScriptRoot
Push-Location -LiteralPath $projectRoot
try {
    $vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
    if (!(Test-Path -LiteralPath $vswhere)) { throw 'Install Visual Studio with Desktop development with C++.' }
    $vs=& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 Microsoft.VisualStudio.Component.VC.CMake.Project -property installationPath
    if (!$vs) { throw 'Install the MSVC x64 tools and C++ CMake tools for Windows.' }
    & (Join-Path $vs 'Common7/Tools/Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
    if (!(Test-Path -LiteralPath "$vs/VC/vcpkg/scripts/buildsystems/vcpkg.cmake")) { throw 'Install the vcpkg component using Visual Studio Installer.' }
    foreach ($tool in 'cmake','ninja','cl','git') { Get-Command $tool -ErrorAction Stop | Out-Null }
    $small=Get-ChildItem -LiteralPath 'Assets/Textures/terrain' -Filter '*.tex' | Where-Object Length -lt 1024
    if ($small) {
        git lfs version
        if ($LASTEXITCODE) { throw 'Install Git LFS and run git lfs install.' }
        git -c lfs.concurrenttransfers=3 -c lfs.activitytimeout=300 lfs pull
        if ($LASTEXITCODE) { throw 'Git LFS pull failed. Check repository access and retry.' }
    }
    $options=@()
    if ($RasterOnly) { $options+='-DCMAKE_DISABLE_FIND_PACKAGE_Vulkan=ON' }
    else { $options+='-DCMAKE_DISABLE_FIND_PACKAGE_Vulkan=OFF' }
    cmake --preset $Preset @options
    if ($LASTEXITCODE) { throw 'CMake configure failed.' }
    cmake --build --preset $Preset --target EngineHost --parallel $Jobs
    if ($LASTEXITCODE) { throw 'Build failed.' }
    $exe=Join-Path $projectRoot "out/build/$Preset/bin/3DGameEngine.exe"
    Write-Host "Built $exe"
    if ($Run) { Start-Process -FilePath $exe -WorkingDirectory (Split-Path $exe) }
} finally {
    Pop-Location
}
