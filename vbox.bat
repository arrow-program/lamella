@echo off
rem Create (first time) and start a VirtualBox VM for Lamella.  usage: vbox.bat [VM name]
setlocal
set VB="%ProgramFiles%\Oracle\VirtualBox\VBoxManage.exe"
set N=%~1
if "%N%"=="" set N=Lamella
set D=%USERPROFILE%\VirtualBox VMs\%N%
if not exist %VB% (echo VirtualBox not found & pause & exit /b 1)
%VB% showvminfo "%N%" >nul 2>nul && goto run
if /i "%N%"=="Lamella" %VB% showvminfo KasaneOS >nul 2>nul && goto old
if not exist "%~dp0build\lamella.img" (echo build\lamella.img not found. Run: python build.py & pause & exit /b 1)
%VB% createvm --name "%N%" --basefolder "%USERPROFILE%\VirtualBox VMs" --ostype Other_64 --register || goto err
%VB% modifyvm "%N%" --memory 64 --vram 32 --graphicscontroller vmsvga --chipset piix3 --firmware bios --ioapic on --rtc-use-utc on --nic1 nat --nictype1 82540EM --cableconnected1 on --audio-enabled off --usb-xhci on --firmware-logo-fade-in off --firmware-logo-fade-out off --firmware-logo-display-time 0 --firmware-boot-menu disabled || goto err
%VB% convertfromraw "%~dp0build\lamella.img" "%D%\lamella.vdi" --format VDI || goto err
rem The disk file only grows as it is used. The system takes the whole disk by itself
%VB% modifymedium disk "%D%\lamella.vdi" --resize 8192 || goto err
%VB% storagectl "%N%" --name IDE --add ide || goto err
%VB% storageattach "%N%" --storagectl IDE --port 0 --device 0 --type hdd --medium "%D%\lamella.vdi" || goto err
:run
%VB% startvm "%N%" || goto err
exit /b 0
:old
echo The VM still has the old name "KasaneOS". Run vbox-update.bat once: it renames the VM to Lamella and keeps /home.
pause
exit /b 1
:err
echo Failed. See the message above.
pause
exit /b 1
