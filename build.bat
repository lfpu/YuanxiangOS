@echo off


set "ACTION=%~1"

echo.

if "%ACTION%"=="" (
    echo GraphOS 编译系统 [Windows WSL2]
    echo.
    echo 用法: build.bat [命令]
    echo.
    echo 编译命令:
    echo   build.bat all       - 编译所有文件
    echo   build.bat clean     - 清除编译产物
    echo.
    echo 运行命令 [需要 QEMU]:
    echo   build.bat run       - 编译并运行 [QEMU软盘]
    echo   build.bat iso       - 生成 ISO 镜像
    echo   build.bat run-iso   - 生成并运行 ISO 版本 [QEMU]
    echo.
    echo VirtualBox 命令:
    echo   build.bat vbox      - 在 VirtualBox 中运行 [ISO 模式]
    echo   build.bat vbox-floppy - 在 VirtualBox 中运行 [软盘模式 - 更可靠]
    echo.
    echo 其他:
    echo   build.bat help      - 显示完整帮助
    echo.
    echo 要求: WSL2 已安装并配置
    echo.
    goto :eof
)

REM 检查 WSL2
wsl --version >nul 2>&1
if errorlevel 1 (
    echo 错误: 未检测到 WSL2
    echo 请先安装 WSL2: wsl --install -d Ubuntu
    exit /b 1
)

REM 获取项目路径
set PROJECT_PATH=%~dp0
set WSL_PATH=/mnt/c/Users/lfpu/Projects/CPPs/GraphOS

echo GraphOS 编译 - Windows WSL2 版
echo 项目路径: %PROJECT_PATH%
echo.

REM 执行命令
if "%ACTION%"=="all" (
    echo [1/1] 编译所有文件...
    wsl -d Ubuntu -e bash -c "cd %WSL_PATH% && make all"
    goto :eof
)

if "%ACTION%"=="run" (
    echo [1/2] 编译...
    wsl -d Ubuntu -e bash -c "cd %WSL_PATH% && make all"
    echo [2/2] 启动 QEMU...
    echo 提示: 在 WSL2 中运行 QEMU 显示可能需要配置 X11 转发
    echo 建议: 使用 'build.bat iso' 和 VirtualBox 代替
    goto :eof
)

if "%ACTION%"=="iso" (
    echo [1/1] 生成 ISO 镜像...
    wsl -d Ubuntu -e bash -c "cd %WSL_PATH% && make iso"
    echo.
    echo 完成！ISO 文件: build/graphos.iso
    goto :eof
)

if "%ACTION%"=="grubiso" (
    echo ========================================
    echo  GraphOS GRUB ISO 生成
    echo ========================================
    echo.

    echo [1/3] Compiling kernel...
    wsl -d Ubuntu -e bash -c "cd '%WSL_PATH%' && make build/kernel.bin && make -C apps/counter all && make -C apps/user_probe all && make -C apps/counter_user all && make -C apps/color_demo all && test -s build/applications/ColorDemo.gapp && test -s build/applications/CounterUser.gapp && test -s build/applications/UserProbe.gapp && test -s build/applications/Counter.gapp && test -s build/kernel.bin && grub-file --is-x86-multiboot build/kernel.bin"
    if errorlevel 1 exit /b 1

    echo [2/3] Packaging applications and generating GRUB configuration...
    echo [3/3] Creating and verifying GRUB ISO...
    wsl -d Ubuntu -e bash -c "cd '%WSL_PATH%' && python3 sdk/build/package_iso.py --kernel build/kernel.bin --grub bootloader/grub.cfg --output build/graphos.iso build/applications/Counter.gapp build/applications/UserProbe.gapp build/applications/CounterUser.gapp build/applications/ColorDemo.gapp"
    if errorlevel 1 exit /b 1

    echo Success: build\graphos.iso
    exit /b 0
)


if "%ACTION%"=="run-iso" (
    echo [1/2] 生成 ISO...
    wsl -d Ubuntu -e bash -c "cd %WSL_PATH% && make iso"
    echo [2/2] 启动 QEMU...
    echo 提示: QEMU 启动可能需要 X11 显示配置
    wsl -d Ubuntu -e bash -c "cd %WSL_PATH% && make run-iso"
    goto :eof
)

if "%ACTION%"=="clean" (
    echo 清除编译产物...
    wsl -d Ubuntu -e bash -c "cd %WSL_PATH% && make clean"
    goto :eof
)

if "%ACTION%"=="help" (
    echo 显示完整帮助...
    wsl -d Ubuntu -e bash -c "cd %WSL_PATH% && make help"
    goto :eof
)

if "%ACTION%"=="vbox" (
    echo [1/2] 生成 ISO...
    wsl -d Ubuntu -e bash -c "cd %WSL_PATH% && make iso"
    echo [2/2] 启动 VirtualBox [ISO 模式]...
    echo.
    echo 提示: 在 VirtualBox 中需要配置：
    echo   - 存储: 挂载 build/graphos.iso 到光驱
    echo   - 启动: CD/DVD 优先启动
    echo.
    call run-vbox.bat
    goto :eof
)

if "%ACTION%"=="vbox-floppy" (
    echo [1/1] 编译...
    wsl -d Ubuntu -e bash -c "cd %WSL_PATH% && make all"
    echo [2/2] 启动 VirtualBox [软盘模式 - 更可靠]...
    echo.
    echo 提示: 软盘模式通常比 ISO 更可靠！
    echo.
    call run-vbox-floppy.bat
    goto :eof
)

echo 未知命令: %ACTION%
echo 使用 'build.bat' 查看可用命令
exit /b 1
