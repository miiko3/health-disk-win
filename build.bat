@echo off
setlocal
taskkill /IM HealthDiskWin.exe /F >nul 2>&1
if exist HealthDiskWin.exe (
 move /Y HealthDiskWin.exe "HealthDiskWin.locked.%RANDOM%.exe" >nul 2>&1
)
set VCVARS="C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
call %VCVARS% >nul || exit /b 1
cd /d "%~dp0"
rc /nologo /fo src\app.res src\app.rc || exit /b 1
rc /nologo /fo src\smartctl.res src\smartctl.rc || exit /b 1
rc /nologo /fo src\icons8.res src\icons8.rc || exit /b 1
cl /nologo /O1 /GL /Gy /Gw /MD /W3 /DUNICODE /D_UNICODE /Fe:HealthDiskWin.exe src\main.cpp src\app.res src\smartctl.res src\icons8.res /link user32.lib advapi32.lib kernel32.lib gdi32.lib msimg32.lib /OPT:REF /OPT:ICF /LTCG /SUBSYSTEM:WINDOWS || exit /b 1
echo BUILD OK: %CD%\HealthDiskWin.exe
