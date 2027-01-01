@echo off
REM YuanxiangOS VirtualBox 启动脚本 (Windows)
REM 用途: 在 VirtualBox 中快速启动 YuanxiangOS

setlocal enabledelayedexpansion

set ISO_FILE=build\yuanxiangos.iso
set VM_NAME=YuanxiangOS-Test
set VB_PATH=C:\Program Files\Oracle\VirtualBox\VBoxManage.exe

if not exist "%VB_PATH%" (
    echo [错误] 未找到 VirtualBox
    echo 请安装 VirtualBox 或检查安装路径
    pause
    exit /b 1
)

if not exist %ISO_FILE% (
    echo [错误] ISO 文件不存在: %ISO_FILE%
    echo 请先运行: make iso
    pause
    exit /b 1
)

echo.
echo [INFO] YuanxiangOS VirtualBox 启动程序
echo ========================================
echo ISO 文件: %ISO_FILE%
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
    "%VB_PATH%" modifyvm "%VM_NAME%" --boot1 dvd --boot2 none --boot3 none --boot4 none
    
    REM 创建存储控制器
    "%VB_PATH%" storagectl "%VM_NAME%" --name "IDE Controller" --add ide
    
    echo [✓] 虚拟机创建完成
)

echo [挂载] 挂载 ISO: %ISO_FILE%
"%VB_PATH%" storageattach "%VM_NAME%" --storagectl "IDE Controller" --port 0 --device 0 --type dvddrive --medium "%cd%\%ISO_FILE%"

echo [启动] 启动虚拟机...
"%VB_PATH%" startvm "%VM_NAME%" --type gui

echo.
echo [提示] 虚拟机已启动
echo 如果看到 "Disk read error!" 错误，请参考 VIRTUALBOX_FIX.md
echo.
pause
