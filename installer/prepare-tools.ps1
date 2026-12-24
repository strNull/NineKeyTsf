$ErrorActionPreference = 'Stop'
$root = Join-Path $PSScriptRoot '..\deps\installer-tools'
New-Item -ItemType Directory -Path $root -Force | Out-Null
$archive = Join-Path $root 'nsis-3.11.zip'
if (!(Test-Path $archive)) {
    curl.exe -fLsS --retry 2 --max-time 60 'https://downloads.sourceforge.net/project/nsis/NSIS%203/3.11/nsis-3.11.zip' -o $archive
    if ($LASTEXITCODE -ne 0) { throw 'NSIS download failed.' }
}
$sha = [Security.Cryptography.SHA256]::Create()
$stream = [IO.File]::OpenRead((Resolve-Path $archive))
try {
    $hash = [BitConverter]::ToString($sha.ComputeHash($stream)).Replace('-', '')
    if ($hash -ne 'C7D27F780DDB6CFFB4730138CD1591E841F4B7EDB155856901CDF5F214394FA1') {
        throw 'NSIS archive hash mismatch.'
    }
} finally {
    $stream.Dispose()
    $sha.Dispose()
}
Add-Type -AssemblyName System.IO.Compression.FileSystem
if (!(Test-Path (Join-Path $root 'nsis-3.11\makensis.exe'))) {
    [IO.Compression.ZipFile]::ExtractToDirectory((Resolve-Path $archive), (Resolve-Path $root))
}
