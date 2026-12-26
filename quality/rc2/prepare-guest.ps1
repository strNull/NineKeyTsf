# Run only inside the disposable Windows acceptance job. No binaries leave this VM.
$ErrorActionPreference = 'Stop'
if ($env:GITHUB_ACTIONS -cne 'true' -or $env:RUNNER_ENVIRONMENT -cne 'github-hosted' -or
    $env:GITHUB_REPOSITORY -cne 'strNull/NineKeyTsf' -or $env:GITHUB_REF -cne 'refs/heads/qa/rc2-acceptance' -or
    $env:RUNNER_OS -cne 'Windows' -or ![Environment]::Is64BitProcess) {
    throw 'Requires the dedicated GitHub-hosted RC.2 Windows job'
}
$root = Join-Path $env:RUNNER_TEMP ('rc2-' + [guid]::NewGuid().ToString('N').Substring(0,8))
$cache = New-Item -ItemType Directory "$root\cache"
function Get-LabArchive([string]$url, [string]$file) {
    Write-Host "RC_FETCH $file"
    & curl.exe -fsSL --retry 2 --retry-max-time 150 --connect-timeout 15 --max-time 120 $url -o "$cache\$file"
    if ($LASTEXITCODE) { throw "Failed to obtain $file" }
}
# The Python builder verifies every digest before unpacking anything.
foreach ($line in Get-Content "$PSScriptRoot\engine\sources.tsv") {
    $dest, $repo, $rev, $sha = $line -split "`t"
    Get-LabArchive "https://codeload.github.com/$repo/tar.gz/$rev" "$rev.tar.gz"
}
Get-LabArchive 'https://archives.boost.io/release/1.92.0/source/boost_1_92_0.tar.bz2' 'boost_1_92_0.tar.bz2'
Get-LabArchive 'https://github.com/rime/librime/releases/download/1.19.0/rime-deps-1.19.0-Windows-msvc-x64.7z' 'deps.7z'
$vc = "$env:ProgramFiles\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat"
Write-Host 'RC_FETCH complete'
$env:VSLANG = '1033'
cmd.exe /d /c "call ""$vc"" && python -u -B -X utf8 ""$PSScriptRoot\engine\build.py"" ""$cache"" ""$root\b"" --jobs 3 <nul"
$code = $LASTEXITCODE
if ($code) {
    throw "Lab build failed with $code"
}
$lab = "$root\b\candidate\rime.dll"
$official = 'deps\rime\dist\lib\rime.dll'
if ((Get-FileHash $official).Hash -ne '7AAB70F90D28F668A92C7F6F769787F6D02ED6A485B50DF49E66DCDEF9CB5A71') {
    throw 'Unexpected starting runtime'
}
Copy-Item -LiteralPath $lab -Destination $official -Force
if ((Get-FileHash $lab).Hash -ne (Get-FileHash $official).Hash) { throw 'Runtime mismatch' }
foreach ($name in 'installer\NineKeyTsf.nsi','data\nine_key_probe.schema.yaml') {
    $path = (Resolve-Path -LiteralPath $name).Path
    $original = [IO.File]::ReadAllText($path)
    if (!$original.Contains('"2.2.0-rc.1"')) { throw "Recheck the lab version in $name" }
    [IO.File]::WriteAllText($path, $original.Replace('"2.2.0-rc.1"','"2.2.0-rc.2-lab"'), [Text.UTF8Encoding]::new($false))
}
Write-Host "RC_LAB library=$((Get-FileHash $official).Hash) storage=empty-only"
