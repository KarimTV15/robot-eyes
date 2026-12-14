<#
.SYNOPSIS
  Configures, builds and tests the Robot Eyes desktop emulator and test suite
  on Windows with the MSVC toolchain (Visual Studio 2022 or its Build Tools).

.EXAMPLE
  .\build.ps1                 # Release build + all tests
  .\build.ps1 -SkipTests      # build only
  .\build.ps1 -SdlDir ..\libs\SDL2-2.32.10   # use SDL2 instead of the Win32 backend
  .\build.ps1 -Clean
#>
param(
  [ValidateSet('Release', 'Debug', 'RelWithDebInfo')][string]$Config = 'Release',
  [string]$SdlDir = '',
  [switch]$Clean,
  [switch]$SkipTests,
  [string]$TestFilter = ''
)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$buildDir = Join-Path $root "build\$($Config.ToLower())"

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) { throw 'vswhere.exe not found: install Visual Studio 2022 or the Build Tools with the C++ workload.' }
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'No Visual Studio installation with the C++ tools was found.' }
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'

if ($Clean -and (Test-Path $buildDir)) { Remove-Item -Recurse -Force $buildDir }

$cmakeArgs = @('-S', "`"$root`"", '-B', "`"$buildDir`"", '-G', 'Ninja', "-DCMAKE_BUILD_TYPE=$Config")
if ($SdlDir) {
  $SdlDir = (Resolve-Path $SdlDir).Path
  $sdlCmake = Join-Path $SdlDir 'cmake'
  $cmakeArgs += "-DSDL2_DIR=`"$sdlCmake`""
  $cmakeArgs += '-DROBOTEYES_EMULATOR_BACKEND=SDL2'
}

$steps = @("call `"$vcvars`" >nul 2>nul","cmake $($cmakeArgs -join ' ')", "cmake --build `"$buildDir`" --parallel 8")
if (-not $SkipTests) {
  $ctest = "ctest --test-dir `"$buildDir`" --output-on-failure"
  if ($TestFilter) { $ctest += " -R $TestFilter" }
  $steps += $ctest
}
$cmd = $steps -join ' && '
cmd /c $cmd
if ($LASTEXITCODE -ne 0) { throw "Build or tests failed (exit code $LASTEXITCODE)." }
Write-Host "OK: $buildDir" -ForegroundColor Green
