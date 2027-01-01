@echo off
setlocal
cd /d "%~dp0"
set "TEMP=%CD%"
set "TMP=%CD%"
g++ -std=c++17 -Wall -Wextra -Os -s -mwindows -municode -static worker.cpp -o TrayClock.exe -lole32 -loleaut32 -lgdi32 -luuid -ldwrite -ldwmapi

if errorlevel 1 exit /b 1
"%SystemRoot%\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /optimize+ /target:winexe /resource:TrayClock.exe,Worker /out:Tray30.exe Tray30.cs
