param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('Register', 'AddCurrentUser', 'RemoveCurrentUser', 'Unregister')]
    [string]$Action,
    [ValidatePattern('^NineKeyTip[-a-zA-Z0-9]*\.dll$')]
    [string]$DllName = 'NineKeyTip.dll'
)

$ErrorActionPreference = 'Stop'
if (![Environment]::Is64BitProcess) { throw 'Run this script in 64-bit PowerShell.' }
$dll = (Resolve-Path (Join-Path $PSScriptRoot "run\$DllName")).Path
if ([Diagnostics.FileVersionInfo]::GetVersionInfo($dll).ProductName -ne 'NineKeyTsf Beta') {
    throw 'Expected a NineKeyTsf Beta DLL. Rebuild before changing registration.'
}
$registrar = Join-Path $env:WINDIR 'System32\regsvr32.exe'
$arguments = switch ($Action) {
    Register          { @('/s') }
    AddCurrentUser    { @('/s', '/n', '/i:current-user') }
    RemoveCurrentUser { @('/s', '/u', '/n', '/i:current-user') }
    Unregister        { @('/s', '/u') }
}
$arguments += '"' + $dll + '"'
$start = @{
    FilePath = $registrar
    ArgumentList = $arguments
    Wait = $true
    PassThru = $true
}
if ($Action -eq 'Register' -or $Action -eq 'Unregister') { $start.Verb = 'RunAs' }
$process = Start-Process @start
if ($process.ExitCode -ne 0) { throw "$Action failed (regsvr32 exit $($process.ExitCode))." }
Write-Output "$Action succeeded."
