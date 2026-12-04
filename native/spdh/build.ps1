# Builds mods/spdh/bin/SpdhMod.dll with MSVC (Visual Studio Build Tools, "Desktop development with C++").
# Usage: npm run build:spdh   (add -Test to also build the screenshot test host, shared with the IN HEAT mod)
param([switch]$Test)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) { throw 'vswhere.exe not found - install Visual Studio Build Tools with the C++ workload.' }
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'MSVC x64 tools not found - install the "Desktop development with C++" workload.' }
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
$installerDir = Split-Path -Parent $vswhere

$src = Join-Path $root 'native\spdh\src'
$imgui = Join-Path $root 'native\third_party\imgui-1.93.1'
$minhook = Join-Path $root 'native\third_party\minhook-1.3.4'
$obj = Join-Path $root 'native\build\spdh'
$out = Join-Path $root 'mods\spdh\bin'
New-Item -ItemType Directory -Force $obj, $out | Out-Null

# cl reads linker options only from the same response-file line as /link, so they go on one line.
function Invoke-Msvc([string]$rspPath, [string[]]$lines) {
  Set-Content -Path $rspPath -Value $lines -Encoding ascii
  $cmd = "set `"PATH=%PATH%;$installerDir`" && `"$vcvars`" >nul && cl @`"$rspPath`""
  cmd /c $cmd
  if ($LASTEXITCODE -ne 0) { throw "build failed (exit $LASTEXITCODE)" }
}

# MinHook is C: compile it on its own.
$cFiles = @('src\buffer.c', 'src\hook.c', 'src\trampoline.c', 'src\hde\hde64.c') | ForEach-Object { "`"$(Join-Path $minhook $_)`"" }
Invoke-Msvc (Join-Path $obj 'minhook.rsp') (@('/nologo', '/c', '/O2', '/MT', '/W3', '/DNDEBUG', "/Fo`"$obj\\`"") + $cFiles)

$cppFiles = @()
$cppFiles += Get-ChildItem $src -Filter *.cpp | ForEach-Object { "`"$($_.FullName)`"" }
$cppFiles += @('imgui.cpp', 'imgui_draw.cpp', 'imgui_tables.cpp', 'imgui_widgets.cpp',
               'backends\imgui_impl_win32.cpp', 'backends\imgui_impl_dx11.cpp', 'backends\imgui_impl_dx12.cpp') |
  ForEach-Object { "`"$(Join-Path $imgui $_)`"" }
$objs = @('buffer.obj', 'hook.obj', 'trampoline.obj', 'hde64.obj') | ForEach-Object { "`"$(Join-Path $obj $_)`"" }
$dll = Join-Path $out 'SpdhMod.dll'

Invoke-Msvc (Join-Path $obj 'spdh.rsp') (@(
  '/nologo', '/LD', '/std:c++20', '/O2', '/EHsc', '/MT', '/utf-8', '/W3', '/Zi',
  '/DNDEBUG', '/DWIN32_LEAN_AND_MEAN', '/DNOMINMAX', '/D_CRT_SECURE_NO_WARNINGS',
  "/I`"$src`"", "/I`"$imgui`"", "/I`"$(Join-Path $imgui 'backends')`"", "/I`"$(Join-Path $minhook 'include')`"", "/I`"$(Join-Path $minhook 'src')`"",
  "/Fo`"$obj\\`"", "/Fd`"$obj\\vc.pdb`"", "/Fe`"$dll`""
) + $cppFiles + $objs + @(
  (@('/link', '/DEBUG', '/INCREMENTAL:NO', '/OPT:REF', '/OPT:ICF', "/PDB:`"$(Join-Path $obj 'SpdhMod.pdb')`"", "/IMPLIB:`"$(Join-Path $obj 'SpdhMod.lib')`"",
    'd3d11.lib', 'dxgi.lib', 'd3dcompiler.lib', 'user32.lib', 'gdi32.lib', 'shell32.lib', 'ole32.lib', 'advapi32.lib') -join ' ')
))
Write-Host "Built $dll"

if ($Test) {
  $hostSrc = Join-Path $root 'native\in-heat\test\host.cpp'
  $hostExe = Join-Path $obj 'spdh-host.exe'
  Invoke-Msvc (Join-Path $obj 'host.rsp') @(
    '/nologo', '/std:c++20', '/O2', '/EHsc', '/MT', '/utf-8', '/W3', '/DNDEBUG', '/DUNICODE', '/D_UNICODE',
    "/Fo`"$obj\\`"", "/Fe`"$hostExe`"", "`"$hostSrc`"",
    ((@('/link', '/DELAYLOAD:d3d12.dll', 'delayimp.lib', 'd3d11.lib', 'd3d12.lib', 'dxgi.lib', 'user32.lib', 'gdi32.lib', 'ole32.lib', 'windowscodecs.lib')) -join ' ')
  )
  Write-Host "Built $hostExe"
}
