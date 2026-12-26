# Exercise the reset helper on synthetic profiles only. Do not run the installed helper.
[CmdletBinding()]
param([Parameter(Mandatory)][string]$WorkDirectory, [string]$PreviousTool, [string]$PreviousRuntime,
      [string]$NewTool, [string]$NewRuntime)
$ErrorActionPreference = 'Stop'
$original = Join-Path $PSScriptRoot '..\..\..\installer\ResetUserDictionary.ps1'
$text = [IO.File]::ReadAllText($original)
$lookup = "[Environment]::GetFolderPath('LocalApplicationData')"
$move = '[IO.Directory]::Move($path, $backup)'
if (!$text.Contains($lookup) -or !$text.Contains($move)) { throw 'Unexpected reset script' }
$text = $text.Replace($lookup, '$PSScriptRoot')
if ($text -match 'LocalApplicationData|LOCALAPPDATA') { throw 'Unsafe test copy' }
$work = (New-Item -ItemType Directory -Path $WorkDirectory).FullName
$copy = Join-Path $work 'reset.ps1'
$fail = Join-Path $work 'fail.ps1'
$utf8 = [Text.UTF8Encoding]::new($true)
[IO.File]::WriteAllText($copy, $text, $utf8)
[IO.File]::WriteAllText($fail, $text.Replace($move,
    'if ($moved.Count -eq 1) { throw "injected-after-one" }; ' + $move), $utf8)
$base = Join-Path $work 'NineKeyTsfBeta'
$profileDir = Join-Path $base 'profile'
$dbs = @('luna_pinyin.userdb','nine_key_alias.userdb')

function Assert-SyntheticDictionaries {
    foreach ($db in $dbs) {
        if ([IO.File]::ReadAllText("$profileDir\$db\CURRENT") -cne $db) { throw "Changed $db" }
    }
    if ([IO.File]::ReadAllText("$profileDir\nine_key_phrases.txt") -cne 'custom' -or
        [IO.File]::ReadAllText("$base\efficiency-v1.bin") -cne 'statistics') { throw 'Changed adjacent file' }
    if (Get-ChildItem -LiteralPath $base -Filter '*-backup-*') { throw 'Unexpected backup' }
}
function Assert-ResetFailure([string]$ScriptFile, [string]$Expected) {
    try { & $ScriptFile -Confirm:$false | Out-Null } catch {
        if ($_.Exception.Message -notlike "*$Expected*") { throw }
        return
    }
    throw "Expected failure for $Expected"
}

& $copy -Confirm:$false | Out-Null
if (Test-Path -LiteralPath $base) { throw 'Expected empty profile to remain absent' }
foreach ($db in $dbs) {
    [void][IO.Directory]::CreateDirectory("$profileDir\$db")
    [IO.File]::WriteAllText("$profileDir\$db\CURRENT", $db)
}
[IO.File]::WriteAllText("$profileDir\nine_key_phrases.txt", 'custom')
[IO.File]::WriteAllText("$base\efficiency-v1.bin", 'statistics')
& $copy -WhatIf
Assert-SyntheticDictionaries
$lease = [IO.File]::Open("$profileDir\composition.lock", 'CreateNew', 'ReadWrite', 'ReadWrite')
try {
    $lease.Lock(0,1)
    Assert-ResetFailure $copy 'Finish or cancel'
} finally { $lease.Dispose() }
Assert-SyntheticDictionaries
Assert-ResetFailure $fail 'injected-after-one'
Assert-SyntheticDictionaries
& $copy -Confirm:$false | Out-Null
$suffix = $null
foreach ($db in $dbs) {
    $saved = @(Get-ChildItem -LiteralPath $base -Directory -Filter "$db-backup-*")
    if ($saved.Count -ne 1 -or (Test-Path -LiteralPath "$profileDir\$db")) { throw "Backup failed for $db" }
    $id = $saved[0].Name.Substring($db.Length)
    if ($suffix -and $id -ne $suffix) { throw 'Unpaired backup' }
    $suffix = $id
    [IO.Directory]::Move($saved[0].FullName, "$profileDir\$db")
}
Assert-SyntheticDictionaries
Write-Output 'PASS missing profile, WhatIf, lease, rollback, paired backup and manual restore'

# Optional end-to-end check with the public alias-test.exe fixture from Beta.12.
if (!$PreviousTool -and !$PreviousRuntime -and !$NewTool -and !$NewRuntime) { return }
$paths = foreach ($item in $PreviousTool,$PreviousRuntime,$NewTool,$NewRuntime) {
    if (!$item) { throw 'Provide both tools and both prepared runtimes' }
    $path = (Resolve-Path -LiteralPath $item).Path
    if ($path -notmatch '^[a-z]:\\' -or $path -match '\\(AppData|Program Files( \(x86\))?)\\') {
        throw 'Use isolated build paths only'
    }
    $path
}
$previousTool,$previousRuntime,$newTool,$newRuntime = $paths
foreach ($tool in $previousTool,$newTool) {
    if ((Split-Path $tool -Leaf) -ne 'alias-test.exe') { throw 'Use the public alias test fixture' }
}
foreach ($run in $previousRuntime,$newRuntime) {
    if (!(Test-Path -LiteralPath "$run\user\build\nine_key_probe.schema.yaml")) { throw 'Missing test schema' }
}
$newRoot = (New-Item -ItemType Directory -Path "$work\learned").FullName
$learned = (New-Item -ItemType Directory -Path "$newRoot\NineKeyTsfBeta").FullName
[void][IO.Directory]::CreateDirectory("$learned\profile")
[IO.File]::WriteAllText("$newRoot\reset.ps1", $text, $utf8)
function Invoke-AliasProbe([string]$Exe, [string]$Runtime, [string]$Action) {
    $arg = '"{0}" {1}' -f $Runtime, $Action
    $proc = Start-Process -FilePath $Exe -ArgumentList $arg -WorkingDirectory $learned -PassThru -Wait `
        -WindowStyle Hidden -RedirectStandardError "$newRoot\last-rime.log" -RedirectStandardOutput "$newRoot\last-result.log"
    if ($proc.ExitCode) { throw "Alias test failed at $Action" }
}
foreach ($step in 'train','select','explicit') { Invoke-AliasProbe $previousTool $previousRuntime $step }
Invoke-AliasProbe $newTool $newRuntime explicit
# Recent builds share one LevelDB. Only the synthetic legacy case above has two.
if (Test-Path -LiteralPath "$learned\profile\nine_key_alias.userdb") { throw 'Unexpected legacy database' }
& "$newRoot\reset.ps1" -Confirm:$false | Out-Null
Invoke-AliasProbe $newTool $newRuntime cold
$saved = @(Get-ChildItem -LiteralPath $learned -Directory -Filter 'luna_pinyin.userdb-backup-*')
if ($saved.Count -ne 1) { throw 'Missing backup of the learned profile' }
$target = "$learned\profile\luna_pinyin.userdb"
if (Test-Path -LiteralPath $target) { [IO.Directory]::Move($target, "$learned\empty-luna_pinyin.userdb") }
[IO.Directory]::Move($saved[0].FullName, $target)
Invoke-AliasProbe $newTool $newRuntime explicit
Write-Output 'PASS previous engine training, new engine read, reset, cold, restored learned choice'
