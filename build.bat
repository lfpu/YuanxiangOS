@echo off
setlocal
chcp 65001 >nul

set "ACTION=%~1"
set "PROJECT_PATH=%~dp0"
set "WSL_PATH=/mnt/c/Users/lfpu/Projects/CPPs/GraphOS"
set "WSL_DISTRO=Ubuntu"
set "BUILD_JOBS=4"

echo.

REM ========================================
REM 帮助信息
REM ========================================

if "%ACTION%"=="" goto :show_help
if "%ACTION%"=="help" goto :show_help

REM ========================================
REM 检查 WSL2
REM ========================================

wsl --version >nul 2>&1
if errorlevel 1 (
    echo [ERROR] 未检测到 WSL2
    echo 请先安装 WSL2: wsl --install -d Ubuntu
    exit /b 1
)

wsl -d %WSL_DISTRO% -e true >nul 2>&1
if errorlevel 1 (
    echo [ERROR] 无法启动 WSL Ubuntu
    exit /b 1
)

echo GraphOS 编译系统 [Windows WSL2]
echo 项目路径: %PROJECT_PATH%
echo WSL 路径: %WSL_PATH%
echo 编译线程: %BUILD_JOBS%
echo.

REM ========================================
REM 命令分发
REM ========================================

if "%ACTION%"=="sshiso" goto :build_sshiso64
if "%ACTION%"=="sshhybridiso" goto :build_sshhybridiso64
if "%ACTION%"=="grubiso" goto :build_grubiso64
if "%ACTION%"=="grubiso32" goto :build_grubiso32
if "%ACTION%"=="all64" goto :build_all64
if "%ACTION%"=="vbox64" goto :run_vbox64
if "%ACTION%"=="all" goto :build_all
if "%ACTION%"=="run" goto :run_legacy
if "%ACTION%"=="iso" goto :build_iso
if "%ACTION%"=="run-iso" goto :run_iso
if "%ACTION%"=="clean" goto :clean
if "%ACTION%"=="vbox" goto :run_vbox
if "%ACTION%"=="vbox-floppy" goto :run_vbox_floppy
if "%ACTION%"=="prepare" goto :prepare_toolchain

echo [ERROR] 未知命令: %ACTION%
echo 使用 build.bat help 查看可用命令
exit /b 1


REM ========================================
REM 构建64位混合启动ISO
REM ========================================

:build_sshiso64
powershell.exe -NoProfile -File "%~dp0sdk\build\check_iso_available.ps1" -IsoPath "%~dp0build\ssh-deployment\test\graphos-private.iso"
if errorlevel 1 exit /b 1
wsl -d %WSL_DISTRO% -e bash -c "cd '%WSL_PATH%' && python3 sdk/build/build_ssh_deployment.py --name test"
if errorlevel 1 exit /b 1
exit /b 0

:build_sshhybridiso64
powershell.exe -NoProfile -File "%~dp0sdk\build\check_iso_available.ps1" -IsoPath "%~dp0build\ssh-deployment\test\graphos-hybrid-private.iso"
if errorlevel 1 exit /b 1
call :check_build_environment
if errorlevel 1 exit /b 1
call :check_efi_toolchain
if errorlevel 1 (
    call :restore_efi_toolchain
    if errorlevel 1 exit /b 1
)
wsl -d %WSL_DISTRO% -e bash -c "cd '%WSL_PATH%' && python3 sdk/build/build_ssh_deployment.py --name test --hybrid"
if errorlevel 1 exit /b 1
exit /b 0

:build_grubiso64

REM Check the destination before compiling or packaging.
powershell.exe -NoProfile -File "%~dp0sdk\build\check_iso_available.ps1" -IsoPath "%~dp0build\x86_64\graphos-hybrid.iso"
if errorlevel 1 exit /b 1

echo ========================================
echo GraphOS x86-64 Hybrid ISO Build
echo ========================================
echo.

echo [1/7] 检查基础构建环境...

call :check_build_environment

if errorlevel 1 (
    echo [ERROR] 基础构建环境检查失败
    exit /b 1
)

echo [INFO] Checking pinned lwIP network dependency...
wsl -d %WSL_DISTRO% -e bash -c "cd '%WSL_PATH%' && python3 sdk/build/ensure_lwip.py"
if errorlevel 1 (
    echo [ERROR] lwIP dependency verification or restoration failed.
    exit /b 1
)
echo [PASS] 基础构建环境正常
echo.

echo [2/7] 检查本地 EFI 工具链...

call :check_efi_toolchain

if errorlevel 1 (
    echo [INFO] EFI 工具链缺失或不完整
    echo.

    echo [3/7] 自动恢复 EFI 构建依赖...

    call :restore_efi_toolchain

    if errorlevel 1 (
        echo [ERROR] EFI 构建依赖恢复失败
        exit /b 1
    )

    echo [PASS] EFI 构建依赖恢复成功
) else (
    echo [PASS] EFI 工具链完整
    echo.
    echo [3/7] 无需下载，跳过依赖恢复
)

echo.
echo [4/7] 编译 x86-64 内核...

wsl -d %WSL_DISTRO% -e bash -c "cd '%WSL_PATH%' && make -f Makefile.x86_64 LWIP_EXPERIMENTAL=1 LWIP_USER_PROBE=0 LWIP_TCP_TEST=0 LWIP_SSH_SERVICE_FIXTURE=0 LWIP_SERVER_PROBE=0 LWIP_CRYPTO_PROBE=0 LWIP_SSH_HANDSHAKE_PROBE=0 LWIP_SSH_LOGIN_PROBE=0 LWIP_SSH_MULTI_PROBE=0 LWIP_SSH_CONFIG_PROBE=0 LWIP_SSH_UNPROVISIONED_PROBE=0 -j%BUILD_JOBS% all"

if errorlevel 1 (
    echo [ERROR] 64位内核编译失败
    exit /b 1
)

echo [PASS] 64位内核编译完成
echo.

echo [5/7] 编译 x86-64 应用程序...

wsl -d %WSL_DISTRO% -e bash -c "cd '%WSL_PATH%' && make -f Makefile.x86_64 LWIP_EXPERIMENTAL=1 LWIP_USER_PROBE=0 LWIP_TCP_TEST=0 LWIP_SSH_SERVICE_FIXTURE=0 LWIP_SERVER_PROBE=0 LWIP_CRYPTO_PROBE=0 LWIP_SSH_HANDSHAKE_PROBE=0 LWIP_SSH_LOGIN_PROBE=0 LWIP_SSH_MULTI_PROBE=0 LWIP_SSH_CONFIG_PROBE=0 LWIP_SSH_UNPROVISIONED_PROBE=0 -j%BUILD_JOBS% apps"

if errorlevel 1 (
    echo [ERROR] 64位应用程序编译失败
    exit /b 1
)

echo [PASS] 应用程序编译完成
echo.

echo [6/7] 生成 EFI 分区及混合启动 ISO...

wsl -d %WSL_DISTRO% -e bash -c "cd '%WSL_PATH%' && make -f Makefile.x86_64 LWIP_EXPERIMENTAL=1 LWIP_USER_PROBE=0 LWIP_TCP_TEST=0 LWIP_SSH_SERVICE_FIXTURE=0 LWIP_SERVER_PROBE=0 LWIP_CRYPTO_PROBE=0 LWIP_SSH_HANDSHAKE_PROBE=0 LWIP_SSH_LOGIN_PROBE=0 LWIP_SSH_MULTI_PROBE=0 LWIP_SSH_CONFIG_PROBE=0 LWIP_SSH_UNPROVISIONED_PROBE=0 -j%BUILD_JOBS% hybrid-iso"

if errorlevel 1 (
    echo [ERROR] 混合启动 ISO 打包失败
    exit /b 1
)

echo [PASS] 混合启动 ISO 打包完成
echo.

echo [7/7] 验证最终构建产物...

call :verify_iso64

if errorlevel 1 (
    echo [ERROR] 最终产物验证失败
    exit /b 1
)

echo.
echo ========================================
echo GraphOS x86-64 BUILD SUCCESS
echo ========================================
echo.
echo 内核架构: AMD64 / x86-64
echo 内核格式: ELF64
echo 引导协议: Multiboot2
echo 启动支持: Legacy BIOS
echo           UEFI x64
echo           UEFI IA32
echo.
echo 内核文件:
echo   build\x86_64\kernel.bin
echo.
echo ISO 镜像:
echo   build\x86_64\graphos-hybrid.iso
echo.

for %%F in ("%PROJECT_PATH%build\x86_64\graphos-hybrid.iso") do (
    echo ISO 大小: %%~zF Bytes
)

echo.
echo 启动 VirtualBox:
echo   build.bat vbox64
echo.
echo 使用已有 ISO 启动:
echo   run-vbox64.bat
echo.
echo ========================================

exit /b 0


REM ========================================
REM 检查基础构建环境
REM ========================================

:check_build_environment

wsl -d %WSL_DISTRO% -e bash -c "cd '%WSL_PATH%' && test -f Makefile.x86_64 && test -f linker64.ld && test -f sdk/build/build_efi_image.py && test -f sdk/build/package_iso.py && test -f bootloader/grub64.cfg && test -f bootloader/efi-bootstrap.cfg"

if errorlevel 1 (
    echo [ERROR] 缺少必要的 GraphOS 源码或构建脚本
    exit /b 1
)

wsl -d %WSL_DISTRO% -e bash -c "for tool in make gcc g++ nasm ld python3 readelf nm grub-file grub-mkstandalone grub-mkrescue grub-script-check xorriso; do command -v $tool >/dev/null || { echo Missing tool: $tool; exit 1; }; done"

if errorlevel 1 (
    echo [ERROR] 缺少必要的 WSL 编译工具
    echo.
    echo 请在 Ubuntu 中安装基础依赖:
    echo sudo apt-get install build-essential nasm binutils python3 grub-common grub2-common grub-pc-bin xorriso
    exit /b 1
)

wsl -d %WSL_DISTRO% -e bash -c "test -s /usr/lib/grub/i386-pc/boot_hybrid.img"

if errorlevel 1 (
    echo [ERROR] 缺少 GRUB BIOS 启动模块
    echo 请在 Ubuntu 中安装 grub-pc-bin
    exit /b 1
)

exit /b 0


REM ========================================
REM 检查本地 EFI 工具链
REM ========================================

:check_efi_toolchain

wsl -d %WSL_DISTRO% -e bash -c "cd '%WSL_PATH%' && test -s build/toolchain/root/usr/lib/grub/x86_64-efi/multiboot2.mod && test -s build/toolchain/root/usr/lib/grub/x86_64-efi/normal.mod && test -s build/toolchain/root/usr/lib/grub/x86_64-efi/efi_gop.mod && test -s build/toolchain/root/usr/lib/grub/x86_64-efi/modinfo.sh && test -s build/toolchain/root/usr/lib/grub/i386-efi/multiboot2.mod && test -s build/toolchain/root/usr/lib/grub/i386-efi/normal.mod && test -s build/toolchain/root/usr/lib/grub/i386-efi/efi_gop.mod && test -s build/toolchain/root/usr/lib/grub/i386-efi/modinfo.sh && test -x build/toolchain/root/usr/bin/mformat && test -x build/toolchain/root/usr/bin/mcopy && test -x build/toolchain/root/usr/bin/mmd && test -x build/toolchain/root/usr/bin/mdir && build/toolchain/root/usr/bin/mformat -V" >nul 2>&1

if errorlevel 1 exit /b 1

exit /b 0


REM ========================================
REM 自动恢复 EFI 工具链
REM ========================================

:restore_efi_toolchain

echo [INFO] 检查软件包管理工具...

wsl -d %WSL_DISTRO% -e bash -c "command -v apt-get && command -v dpkg-deb && command -v find"

if errorlevel 1 (
    echo [ERROR] 缺少 apt-get 或 dpkg-deb
    exit /b 1
)

echo.
echo [INFO] 创建本地工具链目录...

wsl -d %WSL_DISTRO% -e bash -c "cd '%WSL_PATH%' && mkdir -p build/toolchain/debs build/toolchain/root"

if errorlevel 1 (
    echo [ERROR] 无法创建工具链目录
    exit /b 1
)

REM 优先尝试恢复已有的软件包缓存

echo.
echo [INFO] 检查已有 DEB 软件包缓存...

wsl -d %WSL_DISTRO% -e bash -c "cd '%WSL_PATH%' && find build/toolchain/debs -maxdepth 1 -type f -name '*.deb' -exec dpkg-deb -x {} build/toolchain/root \;"

call :check_efi_toolchain

if not errorlevel 1 (
    echo [PASS] 已从本地软件包缓存恢复工具链
    exit /b 0
)

REM 缓存不足时，从 Ubuntu 软件源下载

echo.
echo [INFO] 正在下载 EFI 构建依赖...
echo   grub-efi-amd64-bin
echo   grub-efi-ia32-bin
echo   mtools
echo.

wsl -d %WSL_DISTRO% -e bash -c "cd '%WSL_PATH%/build/toolchain/debs' && apt-get download grub-efi-amd64-bin grub-efi-ia32-bin mtools"

if errorlevel 1 (
    echo.
    echo [ERROR] EFI 软件包下载失败
    echo 请检查 WSL 网络、代理配置及 Ubuntu 软件源
    echo 如软件包索引过旧，可在 Ubuntu 中执行:
    echo   sudo apt-get update
    exit /b 1
)

echo.
echo [INFO] 正在解压 EFI 软件包...

wsl -d %WSL_DISTRO% -e bash -c "cd '%WSL_PATH%' && find build/toolchain/debs -maxdepth 1 -type f -name '*.deb' -exec dpkg-deb -x {} build/toolchain/root \;"

if errorlevel 1 (
    echo [ERROR] EFI 软件包解压失败
    exit /b 1
)

echo.
echo [INFO] 重新验证 EFI 工具链...

call :check_efi_toolchain

if errorlevel 1 (
    echo [ERROR] EFI 工具链仍不完整
    exit /b 1
)

echo.
echo [PASS] 本地 EFI 工具链准备完成

exit /b 0


REM ========================================
REM 单独准备构建依赖
REM ========================================

:prepare_toolchain

echo ========================================
echo GraphOS Toolchain Preparation
echo ========================================
echo.

call :check_build_environment
if errorlevel 1 exit /b 1

call :check_efi_toolchain

if not errorlevel 1 (
    echo [PASS] EFI 工具链已经准备完成
    exit /b 0
)

call :restore_efi_toolchain
if errorlevel 1 exit /b 1

echo [PASS] 所有构建依赖准备完成

exit /b 0


REM ========================================
REM 验证64位内核及最终ISO
REM ========================================

:verify_iso64

echo [CHECK] 验证内核及应用文件...

wsl -d %WSL_DISTRO% -e bash -c "cd '%WSL_PATH%' && test -s build/x86_64/kernel.bin && test -s build/applications/x86_64/Counter.gapp && test -s build/applications/x86_64/UserProbe.gapp && test -s build/applications/x86_64/CounterUser.gapp && test -s build/applications/x86_64/ColorDemo.gapp && test -s build/toolchain/efi.img && test -s build/x86_64/graphos-hybrid.iso"

if errorlevel 1 (
    echo [ERROR] 缺少构建产物或文件为空
    exit /b 1
)

echo [PASS] 构建产物完整
echo.

echo [CHECK] 验证 ELF64 内核格式...

wsl -d %WSL_DISTRO% -e bash -c "cd '%WSL_PATH%' && python3 sdk/build/verify_elf64.py build/x86_64/kernel.bin"

if errorlevel 1 (
    echo [ERROR] 内核不是有效的 AMD64 ELF64 ET_EXEC
    exit /b 1
)

echo [PASS] ELF64 架构验证通过
echo.

echo [CHECK] 验证 Multiboot2 引导格式...

wsl -d %WSL_DISTRO% -e bash -c "cd '%WSL_PATH%' && grub-file --is-x86-multiboot2 build/x86_64/kernel.bin"

if errorlevel 1 (
    echo [ERROR] Multiboot2 验证失败
    exit /b 1
)

echo [PASS] Multiboot2 验证通过
echo.

echo [CHECK] 验证 ISO 引导结构...

wsl -d %WSL_DISTRO% -e bash -c "cd '%WSL_PATH%' && set -o pipefail && xorriso -indev build/x86_64/graphos-hybrid.iso -report_el_torito plain -report_system_area plain 2>&1 | tee build/x86_64/iso-boot-report.txt"

if errorlevel 1 (
    echo [ERROR] ISO 引导结构读取失败
    exit /b 1
)

wsl -d %WSL_DISTRO% -e bash -c "cd '%WSL_PATH%' && grep -Eq 'El Torito boot img.*BIOS' build/x86_64/iso-boot-report.txt && grep -Eq 'El Torito boot img.*UEFI' build/x86_64/iso-boot-report.txt && grep -q 'GPT' build/x86_64/iso-boot-report.txt"

if errorlevel 1 (
    echo [ERROR] ISO 缺少 BIOS、UEFI 或 GPT 引导结构
    exit /b 1
)

echo [PASS] ISO 混合引导结构验证通过
echo.

echo [CHECK] 计算 ISO SHA256...

wsl -d %WSL_DISTRO% -e bash -c "cd '%WSL_PATH%' && set -o pipefail && sha256sum build/x86_64/graphos-hybrid.iso | tee build/x86_64/graphos-hybrid.iso.sha256"

if errorlevel 1 (
    echo [ERROR] SHA256 计算失败
    exit /b 1
)

echo [PASS] SHA256 已保存
echo   build\x86_64\graphos-hybrid.iso.sha256

exit /b 0


REM ========================================
REM 仅编译64位内核及应用
REM ========================================

:build_all64

wsl -d %WSL_DISTRO% -e bash -c "cd '%WSL_PATH%' && python3 sdk/build/ensure_lwip.py"
if errorlevel 1 exit /b 1

echo [1/2] 编译64位内核...

wsl -d %WSL_DISTRO% -e bash -c "cd '%WSL_PATH%' && make -f Makefile.x86_64 LWIP_EXPERIMENTAL=1 LWIP_USER_PROBE=0 LWIP_TCP_TEST=0 LWIP_SSH_SERVICE_FIXTURE=0 LWIP_SERVER_PROBE=0 LWIP_CRYPTO_PROBE=0 LWIP_SSH_HANDSHAKE_PROBE=0 LWIP_SSH_LOGIN_PROBE=0 LWIP_SSH_MULTI_PROBE=0 LWIP_SSH_CONFIG_PROBE=0 LWIP_SSH_UNPROVISIONED_PROBE=0 -j%BUILD_JOBS% all"

if errorlevel 1 exit /b 1

echo [2/2] 编译64位应用...

wsl -d %WSL_DISTRO% -e bash -c "cd '%WSL_PATH%' && make -f Makefile.x86_64 LWIP_EXPERIMENTAL=1 LWIP_USER_PROBE=0 LWIP_TCP_TEST=0 LWIP_SSH_SERVICE_FIXTURE=0 LWIP_SERVER_PROBE=0 LWIP_CRYPTO_PROBE=0 LWIP_SSH_HANDSHAKE_PROBE=0 LWIP_SSH_LOGIN_PROBE=0 LWIP_SSH_MULTI_PROBE=0 LWIP_SSH_CONFIG_PROBE=0 LWIP_SSH_UNPROVISIONED_PROBE=0 -j%BUILD_JOBS% apps"

if errorlevel 1 exit /b 1

echo [PASS] GraphOS x86-64 编译完成

exit /b 0


REM ========================================
REM VirtualBox 64位启动
REM ========================================

:run_vbox64

call "%~dp0build.bat" grubiso
if errorlevel 1 exit /b 1

call "%~dp0run-vbox64.bat"
if errorlevel 1 exit /b 1

exit /b 0


REM ========================================
REM 旧版32位 GRUB ISO
REM ========================================

:build_grubiso32

echo ========================================
echo GraphOS Legacy i386 GRUB ISO
echo ========================================
echo.

echo [1/3] 编译32位内核及应用...

wsl -d %WSL_DISTRO% -e bash -c "cd '%WSL_PATH%' && make build/kernel.bin && make -C apps/counter ARCH=i386 && make -C apps/user_probe ARCH=i386 && make -C apps/counter_user ARCH=i386 && make -C apps/color_demo ARCH=i386 && test -s build/applications/ColorDemo.gapp && test -s build/applications/CounterUser.gapp && test -s build/applications/UserProbe.gapp && test -s build/applications/Counter.gapp && test -s build/kernel.bin && grub-file --is-x86-multiboot build/kernel.bin"

if errorlevel 1 (
    echo [ERROR] 32位内核或应用编译失败
    exit /b 1
)

echo [2/3] 打包独立应用程序...
echo [3/3] 生成并验证32位 GRUB ISO...

wsl -d %WSL_DISTRO% -e bash -c "cd '%WSL_PATH%' && python3 sdk/build/package_iso.py --kernel build/kernel.bin --grub bootloader/grub.cfg --output build/graphos.iso build/applications/Counter.gapp build/applications/UserProbe.gapp build/applications/CounterUser.gapp build/applications/ColorDemo.gapp"

if errorlevel 1 (
    echo [ERROR] 32位 ISO 打包失败
    exit /b 1
)

echo.
echo [PASS] Success: build\graphos.iso

exit /b 0


REM ========================================
REM 旧版构建命令
REM ========================================

:build_all

echo [1/1] 编译所有32位文件...

wsl -d %WSL_DISTRO% -e bash -c "cd '%WSL_PATH%' && make all"

if errorlevel 1 exit /b 1

exit /b 0


:run_legacy

echo [1/2] 编译旧版系统...

wsl -d %WSL_DISTRO% -e bash -c "cd '%WSL_PATH%' && make all"

if errorlevel 1 exit /b 1

echo [2/2] QEMU 启动提示
echo WSL2 中运行 QEMU 可能需要 X11 显示配置
echo 建议使用 build.bat vbox64

exit /b 0


:build_iso

echo [1/1] 生成旧版32位 ISO...

wsl -d %WSL_DISTRO% -e bash -c "cd '%WSL_PATH%' && make iso"

if errorlevel 1 exit /b 1

echo [PASS] ISO 文件: build\graphos.iso

exit /b 0


:run_iso

echo [1/2] 生成旧版32位 ISO...

wsl -d %WSL_DISTRO% -e bash -c "cd '%WSL_PATH%' && make iso"

if errorlevel 1 exit /b 1

echo [2/2] 启动 QEMU...

wsl -d %WSL_DISTRO% -e bash -c "cd '%WSL_PATH%' && make run-iso"

if errorlevel 1 exit /b 1

exit /b 0


REM ========================================
REM 清理构建产物
REM ========================================

:clean

echo ========================================
echo Cleaning GraphOS Build Artifacts
echo ========================================
echo.
echo [INFO] 清除编译产物
echo [INFO] 下次 grubiso 将自动恢复缺失的 EFI 依赖

wsl -d %WSL_DISTRO% -e bash -c "cd '%WSL_PATH%' && make clean"

if errorlevel 1 (
    echo [ERROR] 清理失败
    exit /b 1
)

echo [PASS] 清理完成

exit /b 0


REM ========================================
REM 旧版 VirtualBox ISO 启动
REM ========================================

:run_vbox

echo [1/2] 生成旧版32位 ISO...

wsl -d %WSL_DISTRO% -e bash -c "cd '%WSL_PATH%' && make iso"

if errorlevel 1 exit /b 1

echo [2/2] 启动 VirtualBox...

call "%~dp0run-vbox.bat"

if errorlevel 1 exit /b 1

exit /b 0


REM ========================================
REM 旧版 VirtualBox 软盘启动
REM ========================================

:run_vbox_floppy

echo [1/2] 编译旧版32位系统...

wsl -d %WSL_DISTRO% -e bash -c "cd '%WSL_PATH%' && make all"

if errorlevel 1 exit /b 1

echo [2/2] 启动 VirtualBox 软盘模式...

call "%~dp0run-vbox-floppy.bat"

if errorlevel 1 exit /b 1

exit /b 0


REM ========================================
REM 显示帮助
REM ========================================

:show_help

echo ========================================
echo GraphOS Build System - Windows WSL2
echo ========================================
echo.
echo 64位构建命令 [推荐]:
echo.
echo   build.bat grubiso
echo     自动恢复依赖并生成64位混合启动ISO
echo.
echo build.bat sshiso
echo Build private AMD64 BIOS ISO with provisioned SSH identity.
echo.
echo build.bat sshhybridiso
echo Build private AMD64 BIOS/UEFI ISO with provisioned SSH identity.
echo Private SSH images contain host key material. Never distribute them.
echo.
echo   build.bat all64
echo     仅编译64位内核及应用程序
echo.
echo   build.bat vbox64
echo     编译64位系统并启动VirtualBox
echo.
echo   build.bat prepare
echo     单独检查及恢复EFI构建依赖
echo.
echo 32位兼容命令:
echo.
echo   build.bat grubiso32
echo     生成旧版32位GRUB ISO
echo.
echo   build.bat all
echo     编译旧版32位系统
echo.
echo   build.bat iso
echo     生成旧版32位ISO
echo.
echo   build.bat run
echo     编译旧版系统并显示运行提示
echo.
echo   build.bat run-iso
echo     使用QEMU启动旧版ISO
echo.
echo   build.bat vbox
echo     使用VirtualBox启动旧版ISO
echo.
echo   build.bat vbox-floppy
echo     使用VirtualBox软盘模式启动旧版系统
echo.
echo 其他命令:
echo.
echo   build.bat clean
echo     清除构建产物
echo.
echo   build.bat help
echo     显示此帮助信息
echo.
echo 输出文件:
echo.
echo   64位: build\x86_64\graphos-hybrid.iso
echo   32位: build\graphos.iso
echo.
echo ========================================

exit /b 0