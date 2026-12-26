[CmdletBinding(SupportsShouldProcess = $true, ConfirmImpact = 'High')]
param()

$ErrorActionPreference = 'Stop'
$base = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'NineKeyTsfBeta'
$profile = Join-Path $base 'profile'
$dictionary = Join-Path $profile 'luna_pinyin.userdb'
if (!(Test-Path -LiteralPath $dictionary -PathType Container)) {
    Write-Output 'No learned NineKeyTsfBeta dictionary to reset.'
    return
}

foreach ($path in $base, $profile, $dictionary) {
    if ((Get-Item -LiteralPath $path).Attributes -band [IO.FileAttributes]::ReparsePoint) {
        throw "Refusing to move a redirected dictionary: $path"
    }
}
if (!$PSCmdlet.ShouldProcess($dictionary, 'Reset learned words and keep a local backup')) { return }

$lease = [IO.File]::Open((Join-Path $profile 'composition.lock'), [IO.FileMode]::OpenOrCreate,
                       [IO.FileAccess]::ReadWrite, [IO.FileShare]::ReadWrite)
try {
    try { $lease.Lock(0, 1) }
    catch [IO.IOException] { throw 'Finish or cancel the active NineKeyTsfBeta composition, then try again.' }
    $backup = Join-Path $base ('luna_pinyin.userdb-backup-' + [guid]::NewGuid().ToString('N'))
    [IO.Directory]::Move($dictionary, $backup)
    Write-Output "Dictionary reset. Backup: $backup"
} finally {
    $lease.Dispose()
}
