# Builds resources/bin/injector.exe with MSVC (Visual Studio Build Tools, "Desktop development with C++").
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) { throw 'vswhere.exe not found - install Visual Studio Build Tools with the C++ workload.' }
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'MSVC x64 tools not found - install the "Desktop development with C++" workload.' }
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'

$out = Join-Path $root 'resources\bin'
$obj = Join-Path $root 'native\build'
New-Item -ItemType Directory -Force $out, $obj | Out-Null

$src = Join-Path $root 'native\injector\injector.cpp'
$exe = Join-Path $out 'injector.exe'
$installerDir = Split-Path -Parent $vswhere
$cmd = "set `"PATH=%PATH%;$installerDir`" && `"$vcvars`" >nul && cl /nologo /std:c++17 /O2 /EHsc /MT /W4 /WX /DUNICODE /D_UNICODE `"$src`" /Fo`"$obj\\`" /Fe`"$exe`" /link /SUBSYSTEM:CONSOLE"
cmd /c $cmd
if ($LASTEXITCODE -ne 0) { throw "injector build failed (exit $LASTEXITCODE)" }
Write-Host "Built $exe"
