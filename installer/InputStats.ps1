# 本地输入效率统计。默认只查看，使用 -Action Enable 开启。
[CmdletBinding()]
param([ValidateSet('Status','Enable','Disable','Reset')][string]$Action = 'Status')

$ErrorActionPreference = 'Stop'
$local = [Environment]::GetFolderPath('LocalApplicationData')
if ($local -notmatch '^[a-z]:\\' -or [IO.DriveInfo]::new($local.Substring(0, 1)).DriveType -ne 'Fixed') {
    throw '本地应用数据目录不可用。'
}
$base = Join-Path $local 'NineKeyTsfBeta'
$path = Join-Path $base 'efficiency-v1.bin'
$magic = [uint64]0x31464B4E

foreach ($folder in $local, $base) {
    if ((Test-Path -LiteralPath $folder) -and
        ((Get-Item -Force -LiteralPath $folder).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw '统计目录已重定向，未执行操作。'
    }
}

function New-EmptySummary([string]$Destination) {
    # The generation separates pending writes before and after a reset.
    $bytes = [byte[]]::new(128)
    [BitConverter]::GetBytes($magic).CopyTo($bytes, 0)
    do { $generation = [BitConverter]::ToUInt64([guid]::NewGuid().ToByteArray(), 0) } while (!$generation)
    [BitConverter]::GetBytes($generation).CopyTo($bytes, 8)
    $output = [IO.File]::Open($Destination, 'CreateNew', 'Write', 'None')
    try { $output.Write($bytes, 0, $bytes.Length) } finally { $output.Dispose() }
}

if (!(Test-Path -LiteralPath $path)) {
    if ($Action -ne 'Enable') {
        Write-Output '本地输入效率统计已关闭。使用 -Action Enable 开启。'
        return
    }
    [void][IO.Directory]::CreateDirectory($base)
    New-EmptySummary $path
    Write-Output '已开启本地统计。已打开的应用可能需要重新启动。仅汇总次数和耗时分布，使用 -Action Disable 关闭并清除。'
    return
}

$item = Get-Item -Force -LiteralPath $path
if ($item.PSIsContainer -or $item.LinkType -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
    throw '统计文件路径指向目录或链接，未执行操作。'
}
# Coordinate with the TIP even while a focused application has an idle handle.
$share = [IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete
try { $stream = [IO.File]::Open($path, 'Open', 'Read', $share) }
catch [IO.IOException] { throw '暂时无法访问统计文件，请稍后重试。' }
try {
    $bytes = [byte[]]::new(128)
    $stream.Lock(0, 128)
    if ($stream.Length -ne 128 -or $stream.Read($bytes, 0, 128) -ne 128) {
        throw '统计文件长度异常，未执行操作。'
    }
    $values = foreach ($i in 0..15) { [BitConverter]::ToUInt64($bytes, 8 * $i) }
    if ($values[0] -ne $magic -or !$values[1]) { throw '统计文件格式异常，未执行操作。' }

    if ($Action -eq 'Disable') {
        [IO.File]::Delete($path)
        Write-Output '已关闭统计并清除汇总数据。'
        return
    }
    if ($Action -eq 'Reset') {
        $temporary = Join-Path $base ([IO.Path]::GetRandomFileName())
        New-EmptySummary $temporary
        try {
            # Windows PowerShell converts $null into an empty backup name.
            [IO.File]::Replace($temporary, $path, [NullString]::Value)
        } finally {
            if ([IO.File]::Exists($temporary)) { [IO.File]::Delete($temporary) }
        }
        Write-Output '统计已清零，仍保持开启。'
        return
    }
} finally {
    $stream.Dispose()
}

Write-Output '本地输入效率统计已开启。只汇总次数和耗时分布，无法判断上屏文字是否符合原意。'
Write-Output "中文确认 $($values[2]) 次，其中改码后确认 $($values[9]) 次。"
if ($values[2]) {
    Write-Output ('直接确认 {0} 次，占 {1:P1}。首屏确认 {2} 次，占 {3:P1}。' -f
        $values[3], ($values[3] / $values[2]), $values[4], ($values[4] / $values[2]))
    Write-Output '首屏确认允许移动高亮，排除翻页、改码、选拼音和分段。直接确认还要求未移动高亮就采用首选。'
}
Write-Output "候选导航 $($values[5]) 次，翻页 $($values[6]) 次，进入拼音区 $($values[7]) 次，主动取消（Esc 或删空）$($values[8]) 次。"
Write-Output '已确认或主动取消的组合中，普通编码键的耗时分布如下。'
$labels = '≤2', '>2 且 ≤5', '>5 且 ≤10', '>10 且 ≤20', '>20 且 ≤50', '>50'
foreach ($i in 0..5) { Write-Output "$($labels[$i]) 毫秒  $($values[10 + $i]) 次" }
Write-Output '使用 -Action Reset 清零，或使用 -Action Disable 关闭并清除汇总数据。'
