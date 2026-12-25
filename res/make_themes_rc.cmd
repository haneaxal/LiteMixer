@echo off
rem ===========================================================================
rem  Writes res\themes.rc: a list of every file in themes\<id>\, so they are
rem  compiled into the exe. build.cmd runs this; you never edit themes.rc.
rem
rem  To add a built-in theme:
rem    1. put it in themes\<id>\  (theme.litetheme + its pictures, no spaces)
rem    2. add <id> to BUILTIN in src\theme.cpp (that list sets the order)
rem ===========================================================================
cd /d "%~dp0.."
> res\themes.rc echo // Written by res\make_themes_rc.cmd - do not edit.
for /d %%d in (themes\*) do for %%f in ("%%d\*.*") do >> res\themes.rc echo %%~nxd/%%~nxf THEMEFILE "themes\\%%~nxd\\%%~nxf"
