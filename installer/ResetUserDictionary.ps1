[CmdletBinding(SupportsShouldProcess = $true, ConfirmImpact = 'High')]
param()

$ErrorActionPreference = 'Stop'
$base = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'NineKeyTsfBeta'
$profile = Join-Path $base 'profile'
$dictionaries = @('luna_pinyin.userdb', 'nine_key_alias.userdb') | ForEach-Object { Join-Path $profile $_ }
if (!($dictionaries | Where-Object { Test-Path -LiteralPath $_ -PathType Container })) {
    Write-Output 'No learned NineKeyTsfBeta dictionary to reset.'
    return
}

foreach ($path in $base, $profile) {
    if ((Get-Item -LiteralPath $path).Attributes -band [IO.FileAttributes]::ReparsePoint) {
        throw "Refusing to move a redirected dictionary: $path"
    }
}
if (!$PSCmdlet.ShouldProcess($profile, 'Reset learned words and abbreviations and keep local backups')) { return }

$lease = [IO.File]::Open((Join-Path $profile 'composition.lock'), [IO.FileMode]::OpenOrCreate,
                       [IO.FileAccess]::ReadWrite, [IO.FileShare]::ReadWrite)
try {
    try { $lease.Lock(0, 1) }
    catch [IO.IOException] { throw 'Finish or cancel the active NineKeyTsfBeta composition, then try again.' }
    $present = $dictionaries | Where-Object { Test-Path -LiteralPath $_ -PathType Container }
    foreach ($path in $present) {
        if ((Get-Item -LiteralPath $path).Attributes -band [IO.FileAttributes]::ReparsePoint) {
            throw "Refusing to move a redirected dictionary: $path"
        }
    }
    $suffix = '-backup-' + [guid]::NewGuid().ToString('N')
    $moved = @{}
    try {
        foreach ($path in $present) {
            $backup = Join-Path $base ((Split-Path $path -Leaf) + $suffix)
            [IO.Directory]::Move($path, $backup)
            $moved[$path] = $backup
        }
    } catch {
        foreach ($path in $moved.Keys) { [IO.Directory]::Move($moved[$path], $path) }
        throw
    }
    foreach ($backup in $moved.Values) { Write-Output "Dictionary reset. Backup: $backup" }
} finally {
    $lease.Dispose()
}
