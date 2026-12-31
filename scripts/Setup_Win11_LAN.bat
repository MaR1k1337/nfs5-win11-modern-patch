@echo off
chcp 65001 >nul
setlocal EnableExtensions
title NFS: Porsche Unleashed - Windows 11 ^& Wi-Fi LAN Setup

net session >nul 2>&1
if errorlevel 1 (
    echo [!] Please run this script as Administrator:
    echo     Right-click Setup_Win11_LAN.bat -^> "Run as administrator"
    echo.
    pause
    exit /b 1
)

set "GAMEDIR=%~dp0"
if "%GAMEDIR:~-1%"=="\" set "GAMEDIR=%GAMEDIR:~0,-1%"
set "EXE=%GAMEDIR%\Porsche.exe"

echo ============================================================
echo   NFS: Porsche Unleashed - Windows 11 ^& Wi-Fi LAN Setup
echo ============================================================
echo   Game folder: %GAMEDIR%
echo.

echo [1/4] Enabling DirectPlay (required for LAN / Wi-Fi Peer-to-Peer)...
dism /online /Enable-Feature /FeatureName:DirectPlay /All /NoRestart
echo.

echo [2/4] Adding Windows Firewall allow rules for Porsche.exe (TCP/UDP)...
netsh advfirewall firewall delete rule name="NFS5 Porsche Unleashed IN" >nul 2>&1
netsh advfirewall firewall delete rule name="NFS5 Porsche Unleashed OUT" >nul 2>&1
netsh advfirewall firewall add rule name="NFS5 Porsche Unleashed IN" dir=in action=allow program="%EXE%" enable=yes profile=any
netsh advfirewall firewall add rule name="NFS5 Porsche Unleashed OUT" dir=out action=allow program="%EXE%" enable=yes profile=any
echo.

echo [3/4] Registering dx7 driver keys in Registry (portable folder support)...
reg add "HKLM\SOFTWARE\WOW6432Node\Electronic Arts\Need For Speed - Porsche Unleashed" /v "Thrash Driver" /t REG_SZ /d "dx7" /f
reg add "HKLM\SOFTWARE\WOW6432Node\Electronic Arts\Need For Speed - Porsche Unleashed" /v "Group" /t REG_SZ /d "D3D" /f
reg add "HKLM\SOFTWARE\WOW6432Node\Electronic Arts\Need For Speed - Porsche Unleashed" /v "Hardware Acceleration" /t REG_DWORD /d 1 /f
reg add "HKLM\SOFTWARE\WOW6432Node\Electronic Arts\Need For Speed - Porsche Unleashed" /v "D3D Device" /t REG_DWORD /d 0 /f
reg add "HKLM\SOFTWARE\WOW6432Node\Electronic Arts\Need For Speed - Porsche Unleashed" /v "Triple Buffer" /t REG_DWORD /d 0 /f
reg add "HKLM\SOFTWARE\WOW6432Node\Electronic Arts\Need For Speed - Porsche Unleashed" /v "InstallPath" /t REG_SZ /d "%GAMEDIR%" /f
echo.

echo [4/4] Local IPv4 addresses (share your Wi-Fi IP with the other player):
echo ------------------------------------------------------------
powershell -NoProfile -Command "[Console]::OutputEncoding=[Text.UTF8Encoding]::new($false); Get-NetIPAddress -AddressFamily IPv4 | Where-Object { $_.IPAddress -notlike '127.*' -and $_.IPAddress -notlike '169.254.*' } | Select-Object @{n='Adapter';e={$_.InterfaceAlias}}, @{n='IPv4';e={$_.IPAddress}} | Format-Table -AutoSize"
echo ------------------------------------------------------------
echo.
echo HOW TO PLAY OVER WI-FI / LAN:
echo  1. Copy the game folder to the second PC/laptop and run Setup_Win11_LAN.bat as Admin there too.
echo  2. Turn OFF any VPN while playing so both devices are on the same local Wi-Fi subnet.
echo  3. Launch the game via nfs5_loader.exe on both machines.
echo  4. Host: Multiplayer -^> Peer-to-Peer -^> Create Game.
echo  5. Join: Multiplayer -^> Peer-to-Peer -^> Enter Host IPv4 -^> Join.
echo.
pause