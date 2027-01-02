@echo off
rem Builds VicePhysique.asi (Vice Physique, a ViceHook plugin) with MSVC.
setlocal
cd /d "%~dp0"
where cl >nul 2>&1 && goto have_cl
set "VCVARS="
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto no_vswhere
setlocal EnableDelayedExpansion
for /f "usebackq delims=" %%I in (`""!VSWHERE!" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath"`) do if exist "%%I\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=%%I\VC\Auxiliary\Build\vcvars64.bat"
endlocal & set "VCVARS=%VCVARS%"
:no_vswhere
if not defined VCVARS (echo Visual Studio's C++ compiler was not found. & exit /b 1)
call "%VCVARS%" >nul
:have_cl
if not exist src\build mkdir src\build
lib /machine:x64 /def:src\ViceHook_host.def /out:src\build\ViceHook.lib >nul
if errorlevel 1 (echo lib failed & exit /b 1)
set INC=/I src\host /I src\upstream /I src\sdk\vicehook /I src\sdk\kerosene /I src\sdk\kerosene\include
set FL=/nologo /std:c++17 /EHsc /O2 /MT /W4 /utf-8 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_CRT_SECURE_NO_WARNINGS
cl %FL% %INC% /Fo"src\build\\" /c src\host\host.cpp src\host\kero_api.cpp src\host\kero_menu.cpp
if errorlevel 1 (echo BUILD FAILED & exit /b 1)
rem the upstream DllMain is renamed at compile time so the host can own the real one
cl %FL% %INC% /Fo"src\build\\" /DDllMain=vicePhysique_DllMain /c src\upstream\vice_physique.cpp
if errorlevel 1 (echo BUILD FAILED & exit /b 1)
link /nologo /DLL src\build\host.obj src\build\kero_api.obj src\build\kero_menu.obj src\build\vice_physique.obj src\build\ViceHook.lib user32.lib /out:src\build\VicePhysique.asi
if errorlevel 1 (echo BUILD FAILED & exit /b 1)
echo Built src\build\VicePhysique.asi
