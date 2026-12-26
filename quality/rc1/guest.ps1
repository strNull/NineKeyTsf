# Restricted to the throwaway VM. Never use this for a personal installation.
param([Parameter(Mandatory)][ValidateSet('Prepare','Previous','Upgrade','Finish')][string]$Stage)
$ErrorActionPreference = 'Stop'
if ($env:GITHUB_ACTIONS -ne 'true' -or $env:RUNNER_ENVIRONMENT -ne 'github-hosted' -or
    $env:GITHUB_REPOSITORY -ne 'strNull/NineKeyTsf' -or $env:GITHUB_REF -ne 'refs/heads/qa/rc1-acceptance' -or
    $env:RUNNER_OS -ne 'Windows' -or ![Environment]::Is64BitProcess) {
    throw 'This test requires the isolated x64 Windows runner'
}

$root = Join-Path $env:ProgramFiles 'NineKeyTsfBeta'
$reg = 'HKLM:\Software\Microsoft\Windows\CurrentVersion\Uninstall\NineKeyTsfBeta'
$com = 'HKLM:\Software\Classes\CLSID\{9D71FD1C-8852-4D83-BB9A-F06601503C44}\InprocServer32'
$stable = Join-Path $env:LOCALAPPDATA 'NineKeyTsf\profile'
$beta = Join-Path $env:LOCALAPPDATA 'NineKeyTsfBeta\profile'
$old = '2.2.0-beta.1'
$prior = Join-Path $env:RUNNER_TEMP "NineKeyTsf-$old-Setup-x64.exe"
$version = [regex]::Match((Get-Content installer\NineKeyTsf.nsi -Raw), '!define APP_VERSION "([\w.-]+)"').Groups[1].Value
$candidate = Join-Path $PWD "run\NineKeyTsf-$version-Setup-x64.exe"
$flag = Join-Path $env:RUNNER_TEMP "rc1-$env:GITHUB_RUN_ID-$env:GITHUB_RUN_ATTEMPT"
$markers = @("$stable\probe.txt","$beta\rc-sentinel.txt","$beta\luna_pinyin.userdb-backup-qa\probe.txt")
function Assert-Retention {
    foreach ($p in $markers) {
        if ([IO.File]::ReadAllText($p) -cne 'synthetic-rc1') { throw 'User data sentinel changed' }
    }
    if (Test-Path "$env:LOCALAPPDATA\NineKeyTsfBeta\efficiency-v1.bin") { throw 'Unexpected statistics' }
}
function Invoke-GuestProgram([string]$File, [string]$Options, [int]$Expected = 0) {
    $proc = Start-Process -FilePath $File -ArgumentList $Options -WindowStyle Hidden -PassThru -Wait
    Write-Host "RC_SETUP $([IO.Path]::GetFileName($File)) $Options exit=$($proc.ExitCode) expected=$Expected"
    if ($proc.ExitCode -ne $Expected) { throw 'Unexpected installer result' }
    Assert-Retention
}
function Assert-Registration([string]$Expected) {
    $info = Get-ItemProperty -LiteralPath $reg
    $dir = "$root\v$Expected"
    if ($info.DisplayVersion -ne $Expected -or $info.InstallLocation -ne $root -or
        (Get-Item -LiteralPath $com).GetValue('') -ne "$dir\NineKeyTip-ui.dll" -or
        !(Test-Path -LiteralPath "$root\Uninstall.exe")) { throw 'Registration mismatch' }
    Invoke-GuestProgram "$dir\TipSetupActions.exe" /check
    Write-Host "RC_REGISTERED version=$Expected"
}
function Remove-GuestBeta([string]$Expected) {
    Assert-Registration $Expected
    $runtime = "$root\v$Expected"
    Get-Process | ForEach-Object {
        $owner = $_
        foreach ($mod in $owner.Modules) {
            if ($mod.FileName -like "$runtime\*") {
                Write-Host "RC_IN_USE program=$($owner.ProcessName) library=$($mod.ModuleName)"
            }
        }
    }
    Invoke-GuestProgram "$root\Uninstall.exe" /S
    if ((Test-Path $reg) -or (Test-Path $com)) { throw 'Uninstall left registration in place' }
    $key = 'HKLM:\SYSTEM\CurrentControlSet\Control\Session Manager'
    $pending = @((Get-ItemProperty $key -Name PendingFileRenameOperations -ErrorAction SilentlyContinue).PendingFileRenameOperations)
    foreach ($p in ($pending -like "*\NineKeyTsfBeta*")) { Write-Host "RC_QUEUED item=$p" }
    if (Test-Path $runtime) {
        $left = @(Get-ChildItem $runtime -Recurse -File -Force)
        Write-Host "RC_REMAINS count=$($left.Count) names=$($left.Name -join ',')"
        $queued = @($pending | Where-Object { $_ -like "*\NineKeyTsfBeta\v$Expected*" })
        Write-Host "RC_REBOOT deferred=$($queued.Count)"
        foreach ($f in $left) {
            if (!($queued -like "*$($f.FullName)")) { throw 'Unscheduled runtime file remains' }
        }
        if (!$queued.Count) { throw 'Runtime left in place' }
        Write-Host '::warning::Guest has deferred cleanup. Verify on reboot before release.'
        [IO.File]::WriteAllText("$flag-reboot", $Expected)
    }
    Write-Host "RC_REMOVED version=$Expected sentinels=preserved"
}

if ($Stage -eq 'Prepare') {
    foreach ($p in $root,$reg,$com,$beta,$stable,$flag) {
        if (Test-Path -LiteralPath $p) { throw 'Expected a pristine VM' }
    }
    curl.exe -fsSL --retry 3 --max-time 240 "https://github.com/strNull/NineKeyTsf/releases/download/v$old/NineKeyTsf-$old-Setup-x64.exe" -o $prior
    if ($LASTEXITCODE -or (Get-FileHash $prior).Hash -ne '2c2284627b76043fb8b506eec0dd7f8de9d45c86a997e61657a410eedd87f570') {
        throw 'Previous installer unavailable or unexpected digest'
    }
    foreach ($p in $markers) {
        [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($p))
        [IO.File]::WriteAllText($p, 'synthetic-rc1')
    }
    [IO.File]::WriteAllText($flag, $env:GITHUB_SHA)
    Write-Host "RC_CLEAN os=$([Environment]::OSVersion.Version) session=$([Diagnostics.Process]::GetCurrentProcess().SessionId)"
    return
}
if (!(Test-Path $flag) -or [IO.File]::ReadAllText($flag) -ne $env:GITHUB_SHA) {
    throw 'No clean initial state recorded'
}
Assert-Retention
if ($Stage -eq 'Previous') {
    Invoke-GuestProgram $prior /S
    Assert-Registration $old
} elseif ($Stage -eq 'Upgrade') {
    Assert-Registration $old
    Invoke-GuestProgram $candidate /S 1
    Assert-Registration $old
    Remove-GuestBeta $old
    Invoke-GuestProgram $candidate /S
    Assert-Registration $version
    # Simulate a missing model in this VM only. Do not touch a profile.
    $model = "$root\v$version\shared\wanxiang-lts-zh-hans.gram"
    $before = (Get-ItemProperty $reg).InstallGeneration
    if (!$before) { throw 'Missing installation receipt' }
    [IO.File]::Move($model, "$model.test-held")
    try {
        Invoke-GuestProgram $candidate /S 1
        if ((Get-ItemProperty $reg).InstallGeneration -ne $before) { throw 'Failed install recorded as successful' }
    } finally { [IO.File]::Move("$model.test-held", $model) }
    Assert-Registration $version
    Invoke-GuestProgram $candidate /S
    Assert-Registration $version
    if ((Get-ItemProperty $reg).InstallGeneration -eq $before) { throw 'No new receipt' }
    Write-Host 'RC_RETRY missing-model=blocked valid-retry=passed'
    [IO.File]::WriteAllText("$flag-upgraded", $version)
} else {
    if (!(Test-Path "$flag-upgraded")) {
        if (Test-Path $reg) { Remove-GuestBeta (Get-ItemProperty $reg).DisplayVersion }
        throw 'Upgrade did not complete'
    }
    Remove-GuestBeta $version
    if (Test-Path "$flag-reboot") { throw 'Reboot cleanup requires separate verification before rollback' }
    Invoke-GuestProgram $prior /S
    Assert-Registration $old
    Remove-GuestBeta $old
    if (Test-Path "$flag-reboot") { throw 'Reboot cleanup requires separate verification' }
    Write-Host 'RC_LIFECYCLE PASS'
}
