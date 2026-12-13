# MGSTT 2.1 - compila o instalador e o launcher (um fonte, dois nomes). .NET Framework 4.8 (já vem no Windows 10/11).

$ErrorActionPreference = 'Stop'

$here = Split-Path -Parent $MyInvocation.MyCommand.Path

$csc = 'C:\Program Files\Microsoft Visual Studio\18\Enterprise\MSBuild\Current\Bin\Roslyn\csc.exe'

if (-not (Test-Path $csc)) { $csc = (Get-ChildItem 'C:\Program Files\Microsoft Visual Studio' -Recurse -Filter csc.exe -ErrorAction SilentlyContinue | Where-Object FullName -match 'Roslyn' | Select-Object -First 1).FullName }

$fw = "$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319"

$out = Join-Path $here 'bin'

New-Item -ItemType Directory -Force $out | Out-Null

$refs = 'mscorlib','System','System.Core','System.Drawing','System.Windows.Forms','System.Web.Extensions' | ForEach-Object { "/reference:$fw\$_.dll" }
# WIC through WPF's imaging (the launcher's snake reel decodes and scales there)
$refs += ('PresentationCore','WindowsBase' | ForEach-Object { "/reference:$fw\WPF\$_.dll" }) + "/reference:$fw\System.Xaml.dll"

$icon = Join-Path $here 'res\mgstt.ico'

$common = @('/nologo', '/langversion:latest', '/optimize+', '/target:winexe', '/platform:anycpu', '/deterministic', '/noconfig', '/nostdlib+', ("/pathmap:$here=.")) + $refs

if (Test-Path $icon) { $common += "/win32icon:$icon" }

$srcs = Get-ChildItem (Join-Path $here 'src') -Filter *.cs | ForEach-Object FullName

# the launcher's art and sounds (visual v8): resources named as their files

# (the art is private: not in the repository; without it the launcher runs with its plain backdrop)
$art = Join-Path $here 'res\reel-v8'
# (13/12) a arte volta para dentro do exe: com ela num MGSTT.res ao lado, o VirusTotal subiu de 3/69 para 5/69
if (Test-Path $art) { $common += Get-ChildItem $art -File | ForEach-Object { "/resource:$($_.FullName),$($_.Name)" } }

# the arguments go in a response file: 250 resources overflow the command line
$rsp = Join-Path $out 'csc.rsp'
(@($common | Where-Object { $_ -ne '/noconfig' }) + @("/out:$out\MGSTT.exe") + @($srcs) | ForEach-Object { '"' + ($_ -replace '"','') + '"' }) -join "`r`n" | Set-Content -Encoding UTF8 $rsp
& $csc /noconfig "@$rsp"

if ($LASTEXITCODE) { throw 'falha ao compilar' }

Copy-Item "$out\MGSTT.exe" "$out\Instalar-MGSTT.exe" -Force
# (a arte já está no exe: um MGSTT.res antigo ao lado teria preferência, então sai)
Remove-Item "$out\MGSTT.res" -ErrorAction SilentlyContinue

Get-FileHash "$out\MGSTT.exe" | Select-Object Hash, Path

