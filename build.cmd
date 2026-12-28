@echo off
rem Builds Longer burnout smoke and tests it on this PC. Copies nothing to the game.
rem   build.cmd [the game's own .exe]   with it, the game's own code is part of the test
setlocal
cd /d "%~dp0"
set "VS="
for /f "usebackq delims=" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%I"
if not defined VS (echo Visual Studio with "Desktop development with C++" was not found. & exit /b 1)
set "PATH=%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%PATH%"
cmake -S . -B build -G "Visual Studio 18 2026" -A x64 >build_log.txt 2>&1 || (type build_log.txt & exit /b 1)
cmake --build build --config Release >>build_log.txt 2>&1 || (type build_log.txt & exit /b 1)
del build_log.txt
echo === The mod's own code
build\Release\smoke_tests.exe || exit /b 1
if not "%~1"=="" (
  echo === The game's own code on the changed values
  build\Release\smoke_tests.exe --blend "%~1" || exit /b 1
)
echo === The finished .dll
build\Release\smoke_tests.exe --dll build\Release\LongerBurnoutSmoke.dll || exit /b 1
echo Done: build\Release\LongerBurnoutSmoke.dll
