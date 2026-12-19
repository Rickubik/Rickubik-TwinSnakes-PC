# Compiles the launcher's sources with each test in tests/launcher-* and runs it (the test's Main is the entry point).
$ErrorActionPreference = 'Stop'

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) { throw 'Visual Studio Installer is required.' }
$vs = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -property installationPath
if (-not $vs) { throw 'MSBuild installation not found.' }
$csc = Join-Path $vs 'MSBuild\Current\Bin\Roslyn\csc.exe'
if (-not (Test-Path $csc)) { throw 'Roslyn compiler not found.' }

$fw = "$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319"
$refs = 'mscorlib', 'System', 'System.Core', 'System.Drawing', 'System.Windows.Forms', 'System.Web.Extensions', 'System.IO.Compression' |
    ForEach-Object { "/reference:$fw\$_.dll" }
$refs += ('PresentationCore', 'WindowsBase' | ForEach-Object { "/reference:$fw\WPF\$_.dll" }) + "/reference:$fw\System.Xaml.dll"

# the game's version and the launcher's are one release
$game = (Get-Content (Join-Path $PSScriptRoot '..\game\VERSION') -Raw).Trim()
$updater = Get-Content (Join-Path $PSScriptRoot '..\launcher\src\Updater.cs') -Raw
if ($updater -notmatch ('CurrentVersion = "' + [regex]::Escape($game) + '"')) { throw "game/VERSION ($game) and Updater.CurrentVersion differ" }

$launcher = @(Get-ChildItem (Join-Path $PSScriptRoot '..\launcher\src') -Filter *.cs | ForEach-Object FullName)
$out = Join-Path ([IO.Path]::GetTempPath()) ([guid]::NewGuid().ToString())
New-Item -ItemType Directory -Path $out | Out-Null
try {
    foreach ($dir in Get-ChildItem $PSScriptRoot -Directory -Filter 'launcher-*') {
        $tests = @(Get-ChildItem $dir.FullName -Filter *.cs | ForEach-Object FullName)
        $main = [IO.Path]::GetFileNameWithoutExtension($tests[0])
        $exe = Join-Path $out "$($dir.Name).exe"
        & $csc /nologo /noconfig /nostdlib+ /langversion:latest /target:exe /platform:anycpu "/main:$main" @refs "/out:$exe" @launcher @tests
        if ($LASTEXITCODE) { throw "Compilation failed: $($dir.Name)" }
        $work = Join-Path $out "$($dir.Name)-work"
        & $exe $work  # (a test that needs a scratch folder takes it as its first argument)
        if ($LASTEXITCODE) { throw "Test failed: $($dir.Name) (exit $LASTEXITCODE)" }
        Write-Output "PASS $($dir.Name)"
    }
} finally {
    Remove-Item $out -Recurse -Force -ErrorAction SilentlyContinue
}
