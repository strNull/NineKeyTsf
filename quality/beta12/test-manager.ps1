# Only run a disposable copy whose LocalApplicationData lookup was removed.
[CmdletBinding()]
param([Parameter(Mandatory)][string]$WorkDirectory)
$ErrorActionPreference = 'Stop'
$scriptPath = Join-Path $PSScriptRoot '..\..\installer\InputStats.ps1'
$lookup = "[Environment]::GetFolderPath('LocalApplicationData')"
$text = [IO.File]::ReadAllText($scriptPath)
if (!$text.Contains($lookup)) { throw 'Unexpected statistics location' }
$text = $text.Replace($lookup, '$PSScriptRoot')
if ($text -match 'LocalApplicationData|LOCALAPPDATA') { throw 'Unsafe test copy' }
$work = (New-Item -ItemType Directory -Path $WorkDirectory).FullName
$copy = Join-Path $work 'Manager.ps1'
$base = Join-Path $work 'NineKeyTsfBeta'
$path = Join-Path $base 'efficiency-v1.bin'
[IO.File]::WriteAllText($copy, $text, [Text.UTF8Encoding]::new($true))

function Assert-Blocked([string]$Operation) {
    try { & $copy -Action $Operation | Out-Null } catch { return }
    throw "Unexpected success for $Operation"
}
function Get-SummaryBytes { return ,([IO.File]::ReadAllBytes($path)) }

& $copy
& $copy -Action Reset
& $copy -Action Disable
if (Test-Path -LiteralPath $base) { throw 'Disabled states created data' }
& $copy -Action Enable
$bytes = Get-SummaryBytes
$generation = [BitConverter]::ToUInt64($bytes, 8)
if ($bytes.Length -ne 128 -or [BitConverter]::ToUInt64($bytes, 0) -ne 0x31464B4E -or
    !$generation -or ($bytes[16..127] -ne 0)) { throw 'Initial header or counts' }

$mock = 10, 7, 9, 6, 1, 2, 3, 1, 11, 12, 13, 14, 15, 16
foreach ($i in 0..13) { [BitConverter]::GetBytes([uint64]$mock[$i]).CopyTo($bytes, 16 + 8 * $i) }
[IO.File]::WriteAllBytes($path, $bytes)
$report = (& $copy -Action Enable) -join "`n"
if ($report -notmatch '直接确认 7 次' -or $report -notmatch '首屏确认 9 次' -or
    $report -notmatch '>50 毫秒  +16 次' -or $report.Contains($generation.ToString()) -or
    [Convert]::ToBase64String((Get-SummaryBytes)) -ne [Convert]::ToBase64String($bytes)) {
    throw 'Reporting or idempotent enable'
}

$writer = [IO.File]::Open($path, 'Open', 'ReadWrite', 'None')
try { Assert-Blocked Reset; Assert-Blocked Disable } finally { $writer.Dispose() }
$idle = [IO.File]::Open($path, 'Open', 'ReadWrite', ([IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete))
try {
    $idle.Lock(0,128)
    try {
        Assert-Blocked Reset
        Assert-Blocked Disable
    } finally { $idle.Unlock(0,128) }
    & $copy -Action Status | Out-Null
    & $copy -Action Reset
} finally { $idle.Dispose() }
$empty = Get-SummaryBytes
if ($empty.Length -ne 128 -or [BitConverter]::ToUInt64($empty, 0) -ne 0x31464B4E -or
    [BitConverter]::ToUInt64($empty, 8) -in 0, $generation -or
    ($empty[16..127] -ne 0)) { throw 'Reset should rotate generation and clear all counters' }
$idle = [IO.File]::Open($path, 'Open', 'ReadWrite', ([IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete))
try { & $copy -Action Disable } finally { $idle.Dispose() }
if (Get-ChildItem -Force -LiteralPath $base) { throw 'Disable left data behind' }
& $copy -Action Enable
if ([BitConverter]::ToUInt64((Get-SummaryBytes),8) -eq [BitConverter]::ToUInt64($empty,8)) {
    throw 'Stale generation'
}
[IO.File]::WriteAllBytes($path, [byte[]]::new(128))
foreach ($operation in 'Status','Enable','Disable','Reset') { Assert-Blocked $operation }
if ((Get-SummaryBytes) -ne 0) { throw 'Damaged data was changed' }
[IO.File]::WriteAllBytes($path, [byte[]]::new(21))
Assert-Blocked Reset
if ((Get-SummaryBytes).Length -ne 21) { throw 'Truncated data was changed' }
Write-Output 'Statistics manager regression checks passed.'
