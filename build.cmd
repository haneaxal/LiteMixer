@echo off
rem ===========================================================================
rem  Builds LiteMixer.exe from the files in src\
rem  Run it from PowerShell with:   cmd /c "$PWD\build.cmd"
rem  (Quit LiteMixer from the tray first: a running exe can't be overwritten.)
rem ===========================================================================
setlocal
cd /d "%~dp0"

rem --- Find Visual Studio's C++ compiler and set up its environment ---------
if defined VSCMD_VER goto compile
pushd "%ProgramFiles(x86)%\Microsoft Visual Studio\Installer"
for /f "usebackq delims=" %%i in (`vswhere.exe -latest -products * -property installationPath 2^>nul`) do set "VSDIR=%%i"
popd
if not defined VSDIR for /d %%d in ("%ProgramFiles%\Microsoft Visual Studio\*") do for /d %%e in ("%%~d\*") do if exist "%%~e\VC\Auxiliary\Build\vcvars64.bat" set "VSDIR=%%~e"
if not defined VSDIR echo Visual Studio not found. & exit /b 1
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1

:compile
cd /d "%~dp0"
rem  /O1 /Os /GL  small, optimised code      /MT  no runtime DLLs needed
rem  /utf-8       source files are UTF-8     temporary .obj files go to obj\
if not exist obj mkdir obj

rem --- 1. The app (icon + version info come from res\LiteMixer.rc) ---------
call res\make_themes_rc.cmd
rc /nologo /fo obj\LiteMixer.res res\LiteMixer.rc || exit /b 1
cl /nologo /utf-8 /O1 /Os /GL /MT /EHsc /std:c++17 /W3 /DUNICODE /D_UNICODE src\*.cpp obj\LiteMixer.res /Foobj\ /Fe:LiteMixer.exe /link /LTCG /SUBSYSTEM:WINDOWS /OPT:REF /OPT:ICF || exit /b 1
echo Built LiteMixer.exe

rem --- 2. The installer (carries the LiteMixer.exe built above) -------------
if not exist dist mkdir dist
rc /nologo /fo obj\setup.res installer\setup.rc || exit /b 1
cl /nologo /utf-8 /O1 /Os /GL /MT /EHsc /std:c++17 /W3 installer\setup.cpp obj\setup.res /Foobj\ /Fe:dist\LiteMixer-Setup.exe /link /LTCG /SUBSYSTEM:WINDOWS /OPT:REF /OPT:ICF /MANIFEST:EMBED || exit /b 1
echo Built dist\LiteMixer-Setup.exe

rmdir /s /q obj
