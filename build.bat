@echo off
setlocal enabledelayedexpansion
title Build NFS5 Win11 Modern Patch (x86)

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VSDIR="

if exist "%VSWHERE%" (
    for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do (
        set "VSDIR=%%i"
    )
)

if not defined VSDIR (
    echo [ERROR] Visual Studio with C++ x86 build tools not found!
    exit /b 1
)

call "%VSDIR%\VC\Auxiliary\Build\vcvars32.bat" >nul
if errorlevel 1 (
    echo [ERROR] Failed to initialize vcvars32.bat
    exit /b 1
)

if not exist build mkdir build
if not exist dist mkdir dist

echo [1/2] Compiling nfs5_internal.dll (x86)...
cl /nologo /O2 /W4 /MT /EHsc /LD src\nfs5_internal.cpp /Fobuild\nfs5_internal.obj /Fedist\nfs5_internal.dll user32.lib gdi32.lib winmm.lib advapi32.lib ws2_32.lib iphlpapi.lib
if errorlevel 1 exit /b 1

echo [2/2] Compiling nfs5_loader.exe (x86)...
cl /nologo /O2 /W4 /MT /EHsc src\nfs5_loader.cpp /Fobuild\nfs5_loader.obj /Fedist\nfs5_loader.exe
if errorlevel 1 exit /b 1

del /q dist\*.lib dist\*.exp >nul 2>&1
copy /y scripts\Setup_Win11_LAN.bat dist\Setup_Win11_LAN.bat >nul

echo.
echo [OK] Build complete! Files in dist\:
dir /b dist\
exit /b 0
