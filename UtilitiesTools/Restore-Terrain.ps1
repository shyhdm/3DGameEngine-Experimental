# ZIP archives contain pointers but no Git history. Restore only the exact pinned objects.
[CmdletBinding()]
param([ValidateRange(1,6)][int]$Parallelism=4)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$files=@(Get-ChildItem -LiteralPath "$root\Assets\Textures\terrain" -Filter '*.tex' -File | Where-Object Length -lt 1024)
if (!$files.Count) { return }
$cache=Join-Path $root 'out\zip-lfs'
$origin='https://github.com/shyhdm/3DGameEngine-Experimental.git'
$items=foreach ($file in $files) {
    $pointer=[IO.File]::ReadAllText($file.FullName)
    if ($pointer -notmatch '\Aversion https://git-lfs.github.com/spec/v1\r?\noid sha256:([0-9a-f]{64})\r?\nsize ([0-9]+)\s*\z') {
        throw "Invalid LFS pointer in $($file.Name). Please extract the ZIP again."
    }
    $hash=$Matches[1]
    [pscustomobject]@{
        File=$file; Pointer=$pointer; Hash=$hash; Size=[long]$Matches[2]
        Temp=Join-Path $cache "$($file.Name).tmp"
        ObjectPath=Join-Path $cache ".git\lfs\objects\$($hash.Substring(0,2))\$($hash.Substring(2,2))\$hash"
    }
}
if (!(Test-Path -LiteralPath "$cache\.git")) {
    git init -q "$cache"
    if ($LASTEXITCODE) { throw 'Cannot create the temporary LFS repository.' }
}
git -C "$cache" config --local remote.origin.url $origin
if ($LASTEXITCODE) { throw 'Cannot set the LFS origin.' }
$git=(Get-Command git.exe -CommandType Application | Select-Object -First 1).Source

# A killed LFS process can leave an OID + random digits instead of the normal .part.
# Only promote a closed file from this ZIP's private cache. LFS verifies the full hash.
function Restore-Partial($item) {
    $dir="$cache\.git\lfs\incomplete"
    $target="$dir\$($item.Hash).part"
    if ([IO.File]::Exists($item.ObjectPath) -or [IO.File]::Exists($target)) { return }
    $parts=Get-ChildItem -LiteralPath $dir -File -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -match "^$($item.Hash)[0-9]+$" -and $_.Length -gt 0 -and $_.Length -lt $item.Size } |
        Sort-Object Length -Descending
    foreach ($part in $parts) {
        try {
            [IO.File]::Open($part.FullName,'Open','Read','None').Dispose()
            [IO.File]::Move($part.FullName,$target)
            return
        } catch [IO.IOException] { continue }
    }
}

# Keep transfer retries, credentials and partial HTTP range requests inside Git LFS.
function Start-Transfer($item) {
    Restore-Partial $item
    $info=New-Object System.Diagnostics.ProcessStartInfo
    $info.FileName=$git
    $info.WorkingDirectory=$cache
    $info.Arguments='-c lfs.storage=lfs -c lfs.activitytimeout=300 -c lfs.transfer.maxretries=3 lfs smudge'
    $info.UseShellExecute=$false
    $info.RedirectStandardInput=$true
    $info.RedirectStandardOutput=$true
    $info.RedirectStandardError=$true
    $info.EnvironmentVariables.Remove('GIT_LFS_SKIP_SMUDGE')
    $proc=$null
    $sink=[IO.File]::Create($item.Temp)
    try {
        $proc=[Diagnostics.Process]::Start($info)
        $errors=$proc.StandardError.ReadToEndAsync()
        $copy=$proc.StandardOutput.BaseStream.CopyToAsync($sink)
        $bytes=[Text.Encoding]::ASCII.GetBytes($item.Pointer)
        $proc.StandardInput.BaseStream.Write($bytes,0,$bytes.Length)
        $proc.StandardInput.Close()
        return @{Item=$item; Process=$proc; Sink=$sink; Copy=$copy; Errors=$errors}
    } catch {
        $sink.Dispose()
        if ($proc) { $proc.Dispose() }
        throw
    }
}

function Complete-Transfer($transfer) {
    $item=$transfer.Item
    $transfer.Copy.GetAwaiter().GetResult() | Out-Null
    $transfer.Sink.Dispose()
    if ($transfer.Process.ExitCode -ne 0) {
        throw "Git LFS failed for $($item.File.Name). $($transfer.Errors.Result)"
    }
    $stream=[IO.File]::OpenRead($item.Temp)
    $sha=[Security.Cryptography.SHA256]::Create()
    try { $digest=[BitConverter]::ToString($sha.ComputeHash($stream)).Replace('-','') }
    finally { $stream.Dispose(); $sha.Dispose() }
    if ((Get-Item -LiteralPath $item.Temp).Length -ne $item.Size -or $digest -ne $item.Hash) {
        throw "Checksum failed for $($item.File.Name). Original pointer retained."
    }
    [IO.File]::Replace($item.Temp,$item.File.FullName,"$($item.Temp).pointer")
}

# Count each object once, even while smudge copies the finished cache file to stdout.
function Get-ReceivedBytes {
    $partial=@{}
    foreach ($part in Get-ChildItem -LiteralPath "$cache\.git\lfs\incomplete" -File -ErrorAction SilentlyContinue) {
        if ($part.Name -match '^([0-9a-f]{64})') {
            # Directory listings on Windows can lag behind writes. Query the open file.
            try {
                $reader=[IO.File]::Open($part.FullName,'Open','Read','ReadWrite, Delete')
                try { $length=$reader.Length } finally { $reader.Dispose() }
            } catch [IO.IOException] { $length=$part.Length }
            $partial[$Matches[1]]=[Math]::Max([long]$partial[$Matches[1]],$length)
        }
    }
    [long]$received=0
    foreach ($item in $items) {
        if ([IO.File]::Exists($item.ObjectPath)) { $received+=$item.Size }
        else { $received+=[Math]::Min($item.Size,[long]$partial[$item.Hash]) }
    }
    return $received
}

$queue=[Collections.Queue]::new()
foreach ($item in ($items | Sort-Object Size -Descending)) { $queue.Enqueue($item) }
$active=[Collections.ArrayList]::new()
$total=($items | Measure-Object Size -Sum).Sum
$lock=$null
$done=0
$lastBytes=Get-ReceivedBytes
$clock=[Diagnostics.Stopwatch]::StartNew()
$lastTime=0
Write-Host ("地形纹理：{0} 个文件，{1:N1} MB，最多 {2} 个并行下载。" -f $files.Count,($total/1e6),$Parallelism)
try {
    $lock=[IO.File]::Open("$cache\download.lock",'OpenOrCreate','Write','None')
    while ($queue.Count -or $active.Count) {
        while ($queue.Count -and $active.Count -lt $Parallelism) {
            $item=$queue.Peek()
            if ($active | Where-Object { $_.Item.Hash -eq $item.Hash }) { break }
            [void]$active.Add((Start-Transfer $queue.Dequeue()))
        }
        foreach ($transfer in $active.ToArray()) {
            if ($transfer.Copy.IsFaulted) { throw $transfer.Copy.Exception }
            if (!$transfer.Process.HasExited) { continue }
            Complete-Transfer $transfer
            $transfer.Process.Dispose()
            $active.Remove($transfer)
            $done++
        }
        $now=$clock.Elapsed.TotalSeconds
        if ($now-$lastTime -ge 1) {
            $bytes=Get-ReceivedBytes
            $speed=[Math]::Max(0.0,(($bytes-$lastBytes)/($now-$lastTime)))
            $eta=if ($bytes -ge $total) {'校验中'} elseif ($speed -gt 0) {"约 $([Math]::Ceiling(($total-$bytes)/$speed)) 秒"} else {'等待传输'}
            $line='地形 {0,5:N1}%  {1:N1}/{2:N1} MB  {3:N2} MB/s  {4}  已校验 {5}/{6}' -f (100*$bytes/$total),($bytes/1e6),($total/1e6),($speed/1e6),$eta,$done,$files.Count
            if ([Console]::IsOutputRedirected) { Write-Host $line }
            else { Write-Host -NoNewline ([char]13 + $line.PadRight(85)) }
            $lastBytes=$bytes
            $lastTime=$now
        }
        if ($active.Count) { Start-Sleep -Milliseconds 150 }
    }
    Write-Host ("{0}地形纹理 100%：{1} 个文件已校验，耗时 {2:N1} 秒。" -f [Environment]::NewLine,$done,$clock.Elapsed.TotalSeconds)
} finally {
    foreach ($transfer in $active) {
        $transfer.Sink.Dispose()
        $transfer.Process.Dispose()
    }
    if ($lock) { $lock.Dispose() }
}
