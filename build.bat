@echo off
setlocal
cd /d "%~dp0"

rem ---- set up the MSVC environment if this isn't a dev prompt ------------
if not defined VCToolsInstallDir (
    for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find VC\Auxiliary\Build\vcvars64.bat`) do call "%%i"
)

rem ---- raylib from vcpkg. VCPKG_ROOT is used if raylib is installed there
rem      (note: vcvars sets it to Visual Studio's own vcpkg); else the default.
if not exist "%VCPKG_ROOT%\installed\x64-windows\include\raylib.h" set "VCPKG_ROOT=C:\Users\koenv\vcpkg"
set "VCPKG=%VCPKG_ROOT%\installed\x64-windows"

rem ---- compile + link -----------------------------------------------------
cl /nologo /std:c++latest /EHsc /O2 /W4 pong.cpp ^
   /I "%VCPKG%\include" ^
   /link /LIBPATH:"%VCPKG%\lib" raylib.lib
if errorlevel 1 exit /b 1

rem ---- the exe loads raylib.dll (which loads glfw3.dll) at startup --------
if not exist raylib.dll copy "%VCPKG%\bin\raylib.dll" . >nul
if not exist glfw3.dll  copy "%VCPKG%\bin\glfw3.dll"  . >nul

echo.
echo Build OK: pong.exe
endlocal
