<#
Convert an opt-in UTF-8 list (phrase<TAB>pinyin or abbreviation) to Rime
stabledb. Only the explicit shortcut is pinned. No installed profile lookup.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Source,
    [Parameter(Mandatory)][string]$Destination
)
$ErrorActionPreference = 'Stop'
$utf8 = [Text.UTF8Encoding]::new($false, $true)
$path = (Get-Item -LiteralPath $Source -ErrorAction Stop).FullName
$outFile = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Destination)
$map = '22233344455566677778889999'
$byCode = @{}
$lineNumber = 0
foreach ($line in [IO.File]::ReadLines($path, $utf8)) {
    ++$lineNumber
    if ([string]::IsNullOrWhiteSpace($line) -or $line.StartsWith('#')) { continue }
    $fields = $line.Split([char]9)
    if ($fields.Count -ne 2 -or $fields[0].Length -gt 64 -or
        $fields[0] -cnotmatch '^[\u3400-\u4dbf\u4e00-\u9fff]+$' -or
        $fields[1] -cnotmatch '^[a-zA-Z]{4,64}$') {
        throw "Invalid row $lineNumber. Use Chinese text, one tab and 4-64 pinyin letters."
    }
    $code = -join $(foreach ($letter in $fields[1].ToLowerInvariant().ToCharArray()) {
        $map[[int]$letter - 97]
    })
    if ($byCode.ContainsKey($code)) {
        throw "Ambiguous phone code on rows $($byCode[$code].Row) and $lineNumber. Use a longer spelling."
    }
    $byCode[$code] = @{Row=$lineNumber; Text=$fields[0]}
}
if (!$byCode.Count) { throw 'No phrases found.' }
$rows = foreach ($code in ($byCode.Keys | Sort-Object)) {
    $byCode[$code].Text + [char]9 + $code + [char]9 + '1'
}
$bytes = $utf8.GetBytes(($rows -join [Environment]::NewLine) + [Environment]::NewLine)
$stream = [IO.File]::Open($outFile, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::None)
try {
    $stream.Write($bytes, 0, $bytes.Length)
} finally {
    $stream.Dispose()
}
Write-Output "Created $($byCode.Count) local shortcuts."
