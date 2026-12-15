# Launcher and installer

Shared C# source under src/. Build with PowerShell and Visual Studio Build Tools (Roslyn and .NET Framework 4.8). Run build.ps1 to produce MGSTT.exe and Instalar-MGSTT.exe. Optional artwork must be supplied separately with appropriate rights. Resource-free builds are for development and are not byte-identical to the public release.

Disc validation, save import, package integrity and updater logic are maintained alongside the UI. Preserve explicit error codes and SHA-256 verification. Never package user profiles, dumps or credentials.
