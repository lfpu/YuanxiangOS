@echo off
setlocal
set "VB=C:\Program Files\Oracle\VirtualBox\VBoxManage.exe"
set "VM=YuanxiangOS64-Desktop"
set "ISO=%~dp0build\x86_64\yuanxiangos-hybrid.iso"

if not exist "%VB%" (
    echo ERROR: VirtualBox not found.
    exit /b 1
)
if not exist "%ISO%" (
    echo ERROR: Run build.bat grubiso first.
    exit /b 1
)

"%VB%" showvminfo "%VM%" --machinereadable >nul 2>&1
if errorlevel 1 (
    "%VB%" createvm --name "%VM%" --platform-architecture=x86 --ostype=Other_64 --register
    if errorlevel 1 exit /b 1
    "%VB%" modifyvm "%VM%" --memory=512 --vram=128 --cpus=1 --x86-long-mode=on --x86-pae=on --firmware=bios --graphicscontroller=vboxvga --accelerate-3d=off --boot1=dvd --boot2=none --boot3=none --boot4=none --nic1=none --mouse=ps2 --keyboard=ps2
    if errorlevel 1 exit /b 1
    "%VB%" storagectl "%VM%" --name IDE --add ide --controller PIIX4
    if errorlevel 1 exit /b 1
)

set "VM_STATE="
for /f "usebackq tokens=1,* delims==" %%A in (`call "%VB%" showvminfo "%VM%" --machinereadable`) do if "%%A"=="VMState" set "VM_STATE=%%~B"
if /i not "%VM_STATE%"=="poweroff" (
    echo ERROR: Shut down %VM% before replacing its ISO.
    exit /b 1
)

"%VB%" storageattach "%VM%" --storagectl IDE --port 1 --device 0 --type dvddrive --medium "%ISO%"
if errorlevel 1 exit /b 1
"%VB%" startvm "%VM%" --type gui
if errorlevel 1 exit /b 1
exit /b 0
