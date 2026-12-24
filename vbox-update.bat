@echo off
rem Replace the OS in the VirtualBox VM with build\lamella.img, keeping /home.  usage: vbox-update.bat [VM name]
python "%~dp0tools\vboxupdate.py" %*
pause
