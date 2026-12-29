# Compiles the launcher's sources with each test in tests/launcher-* (and tests/common) and runs it (the test's Main is the entry point).
#   run-launcher.ps1 [-Only launcher-update] [-Instead <file>]     Instead: takes the place of the launcher's file of that name
param([string]$Only = 'launcher-*', [string]$Instead = '')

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
# the version Windows shows in the file's properties is the release's too
$program = Get-Content (Join-Path $PSScriptRoot '..\launcher\src\Program.cs') -Raw
foreach ($a in 'AssemblyVersion', 'AssemblyFileVersion') {
    if ($program -notmatch ($a + '\("' + [regex]::Escape($game) + '\.0"\)')) { throw "game/VERSION ($game) and $a differ" }
}

$launcher = @(Get-ChildItem (Join-Path $PSScriptRoot '..\launcher\src') -Filter *.cs | ForEach-Object FullName)
if ($Instead) { $launcher = @($launcher | Where-Object { (Split-Path $_ -Leaf) -ne (Split-Path $Instead -Leaf) }) + $Instead }
# (a folder as a player may have: spaces, and letters of no single Windows code page)
$out = Join-Path ([IO.Path]::GetTempPath()) ("MGSTT {0} {1}" -f (-join [char[]](0xE9, 0xE3, 0x65E5, 0xAC00)), [guid]::NewGuid())
New-Item -ItemType Directory -Path $out | Out-Null
$before = $env:MGSTT_DEV
$env:MGSTT_TEST_INSTEAD = $Instead  # (a test that reads the sources reads this one too)
$env:MGSTT_DEV = '1'  # (the launcher's test keys are nothing without it: launcher/src/Env.cs)
try {
    foreach ($dir in Get-ChildItem $PSScriptRoot -Directory -Filter $Only) {
        $tests = @(Get-ChildItem $dir.FullName, (Join-Path $PSScriptRoot 'common') -Filter *.cs | ForEach-Object FullName)
        $main = [IO.Path]::GetFileNameWithoutExtension($tests[0])
        $exe = Join-Path $out "$($dir.Name).exe"
        # (MGSTT_TESTS: the updater's local test server is allowed; build.ps1 leaves it out of a release)
        & $csc /nologo /noconfig /nostdlib+ /langversion:latest /target:exe /platform:anycpu /define:MGSTT_TESTS "/main:$main" @refs "/out:$exe" @launcher @tests
        if ($LASTEXITCODE) { throw "Compilation failed: $($dir.Name)" }
        $work = Join-Path $out "$($dir.Name)-work"
        & $exe $work  # (a test that needs a scratch folder takes it as its first argument)
        if ($LASTEXITCODE) { throw "Test failed: $($dir.Name) (exit $LASTEXITCODE)" }
        Write-Output "PASS $($dir.Name)"
    }
} finally {
    $env:MGSTT_DEV = $before
    Remove-Item $out -Recurse -Force -ErrorAction SilentlyContinue
}
