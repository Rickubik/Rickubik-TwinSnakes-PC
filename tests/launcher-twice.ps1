# Builds the launcher from two copies of its folder: the same source must give the same file, wherever it is.
$ErrorActionPreference = 'Stop'
$root = Join-Path ([IO.Path]::GetTempPath()) ([guid]::NewGuid().ToString())
$hashes = @()
try {
    foreach ($place in 'one', 'another folder') {
        $copy = Join-Path $root $place
        New-Item -ItemType Directory -Force $copy | Out-Null
        Copy-Item (Join-Path $PSScriptRoot '..\launcher') $copy -Recurse
        Remove-Item (Join-Path $copy 'launcher\bin') -Recurse -Force -ErrorAction SilentlyContinue
        & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $copy 'launcher\build.ps1') | Out-Null
        if ($LASTEXITCODE) { throw "build failed in $place" }
        $hashes += (Get-FileHash (Join-Path $copy 'launcher\bin\MGSTT.exe')).Hash
    }
} finally {
    Remove-Item $root -Recurse -Force -ErrorAction SilentlyContinue
}
if ($hashes[0] -ne $hashes[1]) { throw "the two differ: $($hashes -join ' ')" }
Write-Output "PASS the same file twice: $($hashes[0])"
