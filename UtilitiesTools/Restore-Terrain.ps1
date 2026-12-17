# Source ZIPs lack .git. Resolve the exact object from each pointer, never a newer branch.
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$files=@(Get-ChildItem -LiteralPath "$root\Assets\Textures\terrain" -Filter '*.tex' -File | Where-Object Length -lt 1024)
if (!$files.Count) { return }
$cache=Join-Path $root 'out\zip-lfs'
$origin='https://github.com/shyhdm/3DGameEngine-Experimental.git'
if (!(Test-Path -LiteralPath "$cache\.git")) {
    git init -q "$cache"
    if ($LASTEXITCODE) { throw 'Cannot create the temporary LFS repository.' }
}
git -C "$cache" config --local remote.origin.url $origin
if ($LASTEXITCODE) { throw 'Cannot set the LFS origin.' }
foreach ($file in $files) {
    $pointer=[IO.File]::ReadAllText($file.FullName)
    if ($pointer -notmatch '\Aversion https://git-lfs.github.com/spec/v1\r?\noid sha256:([0-9a-f]{64})\r?\nsize ([0-9]+)\s*\z') {
        throw "Invalid LFS pointer in $($file.Name). Please extract the ZIP again."
    }
    $hash=$Matches[1]; $length=[long]$Matches[2]
    Write-Host "Downloading $($file.Name) ($length bytes)"
    $temp=Join-Path $cache "$hash.tmp"
    $info=New-Object System.Diagnostics.ProcessStartInfo
    $info.FileName=(Get-Command git.exe -CommandType Application | Select-Object -First 1).Source
    $info.WorkingDirectory=$cache
    $info.Arguments='-c lfs.activitytimeout=300 -c lfs.transfer.maxretries=3 lfs smudge'
    $info.UseShellExecute=$false
    $info.RedirectStandardInput=$true
    $info.RedirectStandardOutput=$true
    $info.EnvironmentVariables.Remove('GIT_LFS_SKIP_SMUDGE')
    $sink=[IO.File]::Create($temp)
    try {
        $job=[Diagnostics.Process]::Start($info)
        try {
            $bytes=[Text.Encoding]::ASCII.GetBytes($pointer)
            $job.StandardInput.BaseStream.Write($bytes,0,$bytes.Length)
            $job.StandardInput.Close()
            $job.StandardOutput.BaseStream.CopyTo($sink)
            $job.WaitForExit()
            if ($job.ExitCode -ne 0) { throw "Git LFS could not download $($file.Name). Check GitHub access." }
        } finally { $job.Dispose() }
    } finally { $sink.Dispose() }
    $stream=[IO.File]::OpenRead($temp)
    $sha=[Security.Cryptography.SHA256]::Create()
    try { $digest=[BitConverter]::ToString($sha.ComputeHash($stream)).Replace('-','') }
    finally { $stream.Dispose(); $sha.Dispose() }
    if ((Get-Item -LiteralPath $temp).Length -ne $length -or $digest -ne $hash) {
        throw "Checksum failed for $($file.Name). Original pointer retained."
    }
    [IO.File]::Replace($temp,$file.FullName,(Join-Path $cache "$hash.pointer"))
}
