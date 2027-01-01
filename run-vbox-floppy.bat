@echo off
REM YuanxiangOS VirtualBox 软盘启动脚本 (Windows)
REM 用途: 使用软盘镜像在 VirtualBox 中启动（比 ISO 更可靠）

setlocal enabledelayedexpansion

set FLOPPY_FILE=build\os-image.bin
set VM_NAME=YuanxiangOS-Floppy
set VB_PATH=C:\Program Files\Oracle\VirtualBox\VBoxManage.exe

if not exist "%VB_PATH%" (
    echo [错误] 未找到 VirtualBox
    echo 请安装 VirtualBox 或检查安装路径
    pause
    exit /b 1
)

if not exist %FLOPPY_FILE% (
    echo [错误] 软盘镜像不存在: %FLOPPY_FILE%
    echo 请先运行: make all
    pause
    exit /b 1
)

echo.
echo [INFO] YuanxiangOS VirtualBox 软盘启动程序
echo ========================================
echo 软盘镜像: %FLOPPY_FILE%
echo VirtualBox: "%VB_PATH%"
echo.

REM 检查虚拟机是否已存在
"%VB_PATH%" list vms | findstr /i "%VM_NAME%" >nul
if errorlevel 1 (
    echo [创建] 创建虚拟机 "%VM_NAME%"...
    
    REM 创建虚拟机
    "%VB_PATH%" createvm --name "%VM_NAME%" --ostype Linux --register
    
    REM 配置虚拟机
    "%VB_PATH%" modifyvm "%VM_NAME%" --memory 64 --vram 8 --cpus 1
    "%VB_PATH%" modifyvm "%VM_NAME%" --chipset piix3 --nic1 nat
    "%VB_PATH%" modifyvm "%VM_NAME%" --boot1 floppy --boot2 none --boot3 none --boot4 none
    
    REM 创建软驱控制器
    "%VB_PATH%" storagectl "%VM_NAME%" --name "Floppy Controller" --add floppy
    
    echo [✓] 虚拟机创建完成
)

echo [挂载] 挂载软盘: %FLOPPY_FILE%
"%VB_PATH%" storageattach "%VM_NAME%" --storagectl "Floppy Controller" --port 0 --device 0 --type fdd --medium "%cd%\%FLOPPY_FILE%"

echo [启动] 启动虚拟机...
"%VB_PATH%" startvm "%VM_NAME%" --type gui

echo.
echo [提示] 虚拟机已启动
echo 使用软盘镜像通常比 ISO 更可靠！
echo.
pause
