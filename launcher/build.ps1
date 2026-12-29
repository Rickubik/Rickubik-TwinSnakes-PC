# MGSTT 2.1 - builds the installer and the launcher (one source, two names). .NET Framework 4.8 (part of Windows 10/11).
#   build.ps1 [-Art <folder>]   the launcher's artwork and sounds (default: res\art)
#   build.ps1 -Tests            into bin-tests, a copy that accepts the tests' local server. Never for a release
param([string]$Art = '', [switch]$Tests)

$ErrorActionPreference = 'Stop'

$here = Split-Path -Parent $MyInvocation.MyCommand.Path

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) { throw 'Visual Studio Installer is required.' }
$vs = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -property installationPath
if (-not $vs) { throw 'MSBuild installation not found.' }
$csc = Join-Path $vs 'MSBuild\Current\Bin\Roslyn\csc.exe'
if (-not (Test-Path $csc)) { throw 'Roslyn compiler not found.' }

$fw = "$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319"

$out = Join-Path $here $(if ($Tests) { 'bin-tests' } else { 'bin' })

New-Item -ItemType Directory -Force $out | Out-Null

$refs = 'mscorlib','System','System.Core','System.Drawing','System.Windows.Forms','System.Web.Extensions','System.IO.Compression' | ForEach-Object { "/reference:$fw\$_.dll" }
# WIC through WPF's imaging (the launcher's snake reel decodes and scales there)
$refs += ('PresentationCore','WindowsBase' | ForEach-Object { "/reference:$fw\WPF\$_.dll" }) + "/reference:$fw\System.Xaml.dll"

$icon = Join-Path $here 'res\mgstt.ico'

$common = @('/nologo', '/langversion:latest', '/optimize+', '/target:winexe', '/platform:anycpu', '/deterministic', '/noconfig', '/nostdlib+', ("/pathmap:$here=.")) + $refs

if (Test-Path $icon) { $common += "/win32icon:$icon" }
if ($Tests) { $common += '/define:MGSTT_TESTS' }

$srcs = @(Get-ChildItem (Join-Path $here 'src') -Filter *.cs | ForEach-Object FullName)

# The commit it is made from, in the file's properties (product version) and in its reports; "no commit" outside git
$commit = $(try { git -C $here rev-parse --short=10 HEAD 2>$null } catch { })
if (-not $commit) { $commit = 'no commit' }
elseif (git -C $here status --porcelain --untracked-files=no -- .) { $commit += ' + local changes' }
$version = (Select-String -Path (Join-Path $here 'src\Program.cs') -Pattern 'AssemblyVersion\("(\d+\.\d+\.\d+)').Matches[0].Groups[1].Value
$info = Join-Path $out 'BuildInfo.cs'
[IO.File]::WriteAllText($info, "[assembly: System.Reflection.AssemblyInformationalVersion(`"$version ($commit)`")]`n")
$srcs += $info

# The launcher's art and sounds, embedded as resources named as their files. The art is not part of the
# repository; without it the launcher runs with its plain backdrop.
$art = if ($Art) { $Art } else { Join-Path $here 'res\art' }
if (Test-Path $art) { $common += Get-ChildItem $art -File | ForEach-Object { "/resource:$($_.FullName),$($_.Name)" } }

# the arguments go in a response file: 250 resources overflow the command line
$rsp = Join-Path $out 'csc.rsp'
(@($common | Where-Object { $_ -ne '/noconfig' }) + @("/out:$out\MGSTT.exe") + @($srcs) | ForEach-Object { '"' + ($_ -replace '"','') + '"' }) -join "`r`n" | Set-Content -Encoding UTF8 $rsp
& $csc /noconfig "@$rsp"

if ($LASTEXITCODE) { throw 'compilation failed' }

Copy-Item "$out\MGSTT.exe" "$out\Instalar-MGSTT.exe" -Force
# (the art is inside the exe: a MGSTT.res left next to it would take precedence, so it goes)
Remove-Item "$out\MGSTT.res" -ErrorAction SilentlyContinue

Get-FileHash "$out\MGSTT.exe" | Select-Object Hash, Path

