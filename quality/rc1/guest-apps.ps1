# Only run in the disposable GitHub Windows VM, after installing and enabling the Beta.
if ($env:GITHUB_ACTIONS -cne 'true' -or $env:RUNNER_ENVIRONMENT -cne 'github-hosted' -or
    $env:GITHUB_REPOSITORY -cne 'strNull/NineKeyTsf' -or
    $env:GITHUB_REF -cnotin @('refs/heads/qa/rc1-acceptance','refs/heads/qa/rc2-acceptance')) {
    throw 'Refusing to run outside the dedicated hosted acceptance job.'
}
$ErrorActionPreference = 'Stop'
$env:NINEKEY_RC_UI = 'BLOCKED'
if (-not [Environment]::UserInteractive -or [Diagnostics.Process]::GetCurrentProcess().SessionId -eq 0) {
    Write-Output 'RC_UI status=BLOCKED reason=no-interactive-session'
    return
}
$work = New-Item -ItemType Directory -Path (Join-Path $env:RUNNER_TEMP "guest-$([guid]::NewGuid())")
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products '*' `
    -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'Visual Studio compiler not found' }
Push-Location $work.FullName
try {
    $cpp = Join-Path $PSScriptRoot 'guest-ui.cpp'
    & cmd.exe /d /c "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cl.exe /nologo /W4 /EHsc /utf-8 /DUNICODE /D_UNICODE `"$cpp`" /link ole32.lib user32.lib uuid.lib"
    if ($LASTEXITCODE) { throw 'Cannot build desktop probe' }
    $apps = @('notepad','wordpad','chrome')
    if ($env:GITHUB_REF -ceq 'refs/heads/qa/rc2-acceptance') { $apps += 'focus' }
    $outcomes = foreach ($name in $apps) {
        $out = Join-Path $work.FullName "$name.log"
        $p = Start-Process -FilePath "$($work.FullName)\guest-ui.exe" -ArgumentList $name `
            -WindowStyle Hidden -RedirectStandardOutput $out -PassThru
        $timeout = if ($name -in @('focus','chrome')) { 50000 } else { 30000 }
        if (!$p.WaitForExit($timeout)) {
            $p.Kill()
            Write-Host "RC_UI app=$name status=BLOCKED reason=timeout"
            'BLOCKED'
            break
        }
        $p.WaitForExit()
        Get-Content -LiteralPath $out | ForEach-Object { Write-Host $_ }
        $status = switch ($p.ExitCode) { 0 {'PASS'} 2 {'BLOCKED'} default {'FAIL'} }
        Write-Host "RC_UI app=$name status=$status"
        $status
    }
    $env:NINEKEY_RC_UI = if ($outcomes -contains 'FAIL') { 'FAIL' }
        elseif ($outcomes -contains 'BLOCKED' -or $outcomes.Count -ne $apps.Count) { 'BLOCKED' } else { 'PASS' }
    Write-Output "RC_UI overall=$env:NINEKEY_RC_UI"
} finally { Pop-Location }
