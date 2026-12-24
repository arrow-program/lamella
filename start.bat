@echo off
rem Start Lamella in a window. Type "poweroff" inside to shut down and save /home.
cd /d "%~dp0"
if not exist build\lamella.img python build.py || exit /b 1
set Q=tools\qemu\qemu-system-x86_64.exe
if not exist %Q% set Q=%ProgramFiles%\qemu\qemu-system-x86_64.exe
if not exist "%Q%" (echo QEMU not found. Install it from https://www.qemu.org or put it in tools\qemu & pause & exit /b 1)
"%Q%" -name Lamella -m 128 -drive file=build\lamella.img,format=raw,if=ide -nic user,model=e1000 %*
