


# YuanxiangOS 编译和打包指南

## 目录
1. [环境设置](#环境设置)
2. [编译流程](#编译流程)
3. [运行系统](#运行系统)
4. [生成ISO](#生成iso)
5. [常见问题](#常见问题)


# qemu 调试：
PS C:\Program Files\qemu> qemu-system-i386 -cdrom C:\Users\lfpu\Projects\CPPs\GraphOS\build\yuanxiangos.iso -m 32M -no-reboot -no-shutdown -d int -D C:\Users\lfpu\Projects\CPPs\GraphOS\build\log.txt

---

## 环境设置

### 要求的工具

#### Windows (推荐使用WSL2或MinGW)

使用 **WSL2 (Windows Subsystem for Linux 2)** 最简单:

```bash
# 在 Windows 11 中启用 WSL2
wsl --install -d Ubuntu

# 在 WSL2 中安装依赖
sudo apt-get update
sudo apt-get install -y \
    build-essential \
    gcc-multilib g++-multilib \
    nasm \
    qemu-system-x86 \
    xorriso
```

#### Linux (Ubuntu/Debian)

```bash
sudo apt-get update
sudo apt-get install -y \
    build-essential \
    gcc-multilib g++-multilib \
    nasm \
    qemu-system-x86 \
    xorriso
```

#### macOS

```bash
# 使用 Homebrew
brew install nasm qemu xorriso

# 对于跨编译工具链 (可选)
brew tap SergioBenitez/osxct
brew install i386-elf-gcc i386-elf-ld i386-elf-binutils
```

### 验证安装

```bash
# 检查各工具版本
nasm -version
gcc -v
g++ -v
ld -v
qemu-system-i386 --version
xorriso --version
```

---

## 编译流程

### 方法 1: 完整编译 (推荐)

在项目根目录运行:

```bash
# 清理之前的编译产物（可选）
make clean

# 编译所有文件
make all
```

**输出说明:**

```
[NASM] 编译引导加载程序...
  ✓ build/boot.bin
[NASM] 编译内核入口...
  ✓ build/kernel_entry.o
[CXX] 编译 kernel/kernel.cpp...
  ✓ build/kernel.o
[CXX] 编译 kernel/vga.cpp...
  ✓ build/vga.o
[CXX] 编译 kernel/idt.cpp...
  ✓ build/idt.o
[CXX] 编译 kernel/keyboard.cpp...
  ✓ build/keyboard.o
[CXX] 编译 kernel/mouse.cpp...
  ✓ build/mouse.o
[CXX] 编译 kernel/gui.cpp...
  ✓ build/gui.o
[LD] 链接内核...
  ✓ build/kernel.bin
[BUILD] 创建磁盘镜像...
  ✓ 合并引导和内核
✓ YuanxiangOS 已成功编译
```

### 方法 2: 查看编译信息

```bash
make info
```

显示所有源文件和编译选项。

### 方法 3: 增量编译

Makefile 支持增量编译 - 只有修改过的文件会重新编译:

```bash
# 修改某个文件后
make all
# 只会重新编译该文件及其依赖项
```

---

## 运行系统

### 方法 1: 运行磁盘镜像 (软盘模式)

```bash
make run
```

这将在 QEMU 中启动YuanxiangOS，使用软盘镜像:
- 分辨率: 320×200 像素
- 色深: 256 色
- 按 ESC 键退出 (优雅关闭)

### 方法 2: 在 QEMU 中调试

```bash
# 带调试符号编译（可选修改 Makefile）
qemu-system-i386 -fda build/os-image.bin -m 32M -s -S

# 在另一个终端使用 GDB
i386-elf-gdb
(gdb) target remote localhost:1234
(gdb) symbol-file build/kernel.bin
(gdb) break main
(gdb) continue
```

### QEMU 快捷键

- `Ctrl+Alt+G` - 释放鼠标/键盘焦点
- `Ctrl+Alt+1` - 切换到虚拟机
- `Ctrl+Alt+2` - 切换到 QEMU 监视器
- `Ctrl+Alt+F` - 全屏
- `Ctrl+C` - 退出 QEMU

---

## 生成ISO

### 生成 ISO 光盘镜像

```bash
# 方法 1: 直接生成 ISO（推荐）
make iso

# 方法 2: 先清理再生成
make clean && make iso
```

**输出:**

```
[ISO] 生成 ISO 光盘镜像...
  ✓ 准备 ISO 内容
  使用 xorriso 创建 ISO...
  ✓ build/yuanxiangos.iso 已生成
  大小: 1.5M

可以用以下方式使用:
  1. QEMU: qemu-system-i386 -cdrom build/yuanxiangos.iso
  2. VirtualBox: 在虚拟机中挂载此 ISO 文件
  3. 刻录: growisofs -dvd-compat -Z /dev/dvd=build/yuanxiangos.iso
```

### 运行 ISO 版本

```bash
# 方法 1: 使用 Makefile
make run-iso

# 方法 2: 直接用 QEMU
qemu-system-i386 -cdrom build/yuanxiangos.iso -m 32M

# 方法 3: 使用 VirtualBox
# 创建新虚拟机 → 设置 → 存储 → 添加光驱 → 选择 build/yuanxiangos.iso
```

### ISO 文件大小优化

```bash
# 查看 ISO 大小
ls -lh build/yuanxiangos.iso

# 创建压缩版本（可选）
gzip build/yuanxiangos.iso
```

---

## 常见问题

### Q1: "nasm: not found" 错误

**解决方案:**

```bash
# Ubuntu/Debian
sudo apt-get install nasm

# macOS
brew install nasm

# 验证安装
nasm -version
```

### Q2: "gcc: error: unrecognized command line option '-m32'"

**原因:** 缺少32位支持库

**解决方案:**

```bash
# Ubuntu/Debian
sudo apt-get install gcc-multilib g++-multilib

# Fedora/RHEL
sudo dnf install glibc-devel.i686 libstdc++-devel.i686

# macOS
# 通常自动支持，如有问题运行:
xcode-select --install
```

### Q3: "qemu-system-i386: not found"

**解决方案:**

```bash
# Ubuntu/Debian
sudo apt-get install qemu-system-x86

# macOS
brew install qemu

# 验证安装
qemu-system-i386 --version
```

### Q4: "xorriso: not found" (生成 ISO 时)

**解决方案:**

```bash
# Ubuntu/Debian
sudo apt-get install xorriso

# macOS
brew install xorriso

# Fedora/RHEL
sudo dnf install xorriso
```

### Q5: 编译错误 "undefined reference to `..."

**原因:** 链接文件顺序问题或缺少函数实现

**解决方案:**

1. 检查 `kernel/linker.ld` 配置
2. 确保所有 `.cpp` 文件在 Makefile 的 `CPP_SOURCES` 中
3. 验证所有函数都有实现（不只是声明）

### Q6: "permission denied" 运行 make 时

**解决方案:**

```bash
# 确保有执行权限
chmod +x Makefile

# 或者使用
bash make all
```

### Q7: QEMU 窗口显示问题

**解决方案:**

```bash
# 使用 VNC 显示
qemu-system-i386 -fda build/os-image.bin -vnc :0

# 或使用 SDL 显示
qemu-system-i386 -fda build/os-image.bin -display sdl

# 或使用 curses（终端）
qemu-system-i386 -fda build/os-image.bin -display curses
```

### Q8: 如何将 ISO 刻录到光盘？

**Linux:**

```bash
# 使用 growisofs（需要支持的 DVD 刻录机）
growisofs -dvd-compat -Z /dev/dvd=build/yuanxiangos.iso

# 使用 ddrescue
sudo ddrescue build/yuanxiangos.iso /dev/dvd
```

**macOS:**

```bash
# 使用命令行
hdiutil burn build/yuanxiangos.iso

# 或右键点击 ISO → 刻录 "yuanxiangos.iso"
```

**Windows (使用 WSL2):**

```bash
# 首先导出文件到 Windows
cp build/yuanxiangos.iso /mnt/c/Users/<username>/Downloads/

# 然后在 Windows 中：
# 右键点击 ISO → 刻录光盘映像
```

### Q9: VirtualBox 中启动 ISO

1. 打开 VirtualBox
2. 新建虚拟机 → Linux → Other Linux (32-bit)
3. 内存: 32-64 MB
4. 存储: 不需要虚拟磁盘（从 ISO 启动）
5. 设置 → 存储 → 控制器：IDE → 添加光驱
6. 选择 `build/yuanxiangos.iso`
7. 启动虚拟机

### Q10: 如何修改内核并重新编译？

```bash
# 编辑源文件
nano kernel/kernel.cpp

# 运行编译
make

# 直接测试
make run

# 或生成新 ISO
make iso
```

---

## 编译配置说明

### Makefile 变量

| 变量 | 说明 | 默认值 |
|------|------|--------|
| `ASM` | 汇编器 | nasm |
| `CXX` | C++ 编译器 | g++ |
| `LD` | 链接器 | ld |
| `CXXFLAGS` | C++ 编译标志 | -m32 -ffreestanding ... |
| `LDFLAGS` | 链接器标志 | -m elf_i386 ... |

### 编译标志说明

```makefile
-m32              # 编译 32 位代码
-ffreestanding    # 独立环境（无标准库）
-fno-exceptions   # 禁用 C++ 异常
-fno-rtti         # 禁用运行时类型信息
-nostdlib         # 不链接标准库
-fno-pie          # 不使用 PIE
-no-pie           # 关闭 PIE
-fno-stack-protector  # 禁用栈保护
-Wall -Wextra     # 编译器警告
-O2               # 二级优化
```

---

## 输出文件说明

编译后在 `build/` 目录生成的文件：

```
build/
├── boot.bin           # 引导加载程序 (512 字节)
├── kernel_entry.o    # 内核入口汇编目标文件
├── kernel.o          # 主内核目标文件
├── vga.o            # VGA 驱动目标文件
├── idt.o            # IDT 中断系统目标文件
├── keyboard.o       # 键盘驱动目标文件
├── mouse.o          # 鼠标驱动目标文件
├── gui.o            # GUI 框架目标文件
├── kernel.bin       # 链接后的内核 (~50-100 KB)
├── os-image.bin     # 完整磁盘镜像 (1.44 MB)
├── yuanxiangos.iso      # ISO 光盘镜像 (1.44 MB)
└── iso-root/        # ISO 生成的临时文件
```

---

## 高级编译选项

### 启用调试信息

编辑 Makefile，修改 `CXXFLAGS`:

```makefile
CXXFLAGS = -m32 -ffreestanding ... -g  # 添加 -g 标志
```

然后重新编译：

```bash
make clean
make all
make run
```

### 更改优化级别

```makefile
-O0   # 无优化（调试）
-O2   # 默认优化
-O3   # 最高优化
-Os   # 优化大小
```

### 跨平台编译工具链

对于 Windows 交叉编译（在 Windows 上为 Linux 生成 ISO）：

```bash
# 安装 i386-elf 工具链
sudo apt-get install i386-elf-gcc i386-elf-ld i386-elf-binutils

# 更新 Makefile
CXX = i386-elf-g++
LD = i386-elf-ld
```

---

## 性能和优化

### 编译时间优化

```bash
# 使用并行编译（4 个并发）
make -j4 all

# 查看详细编译命令
make clean
make all VERBOSE=1
```

### 文件大小优化

```bash
# 在 linker.ld 中移除调试符号
# 或使用 strip 命令
i386-elf-strip build/kernel.bin

# 查看二进制大小
size build/kernel.bin
```

---

## 总结

### 快速开始 (3步)

```bash
# 1. 编译
make all

# 2. 运行
make run

# 3. 生成 ISO
make iso
```

### 完整工作流

```bash
# 开发循环
1. 编辑代码
2. make all        # 编译
3. make run        # 测试
4. 修复问题
5. 重复步骤 1-3

# 发布
6. make clean
7. make all
8. make iso        # 生成最终 ISO
```

祝编译顺利！🎉


## AMD64 Desktop and Headless startup

The AMD64 GRUB images now include both Desktop and Headless entries. Existing build commands remain unchanged:

- `build.bat grubiso`: general-purpose BIOS/UEFI hybrid ISO.
- `build.bat sshiso`: explicitly provisioned private BIOS SSH ISO.
- `build.bat sshhybridiso`: explicitly provisioned private BIOS/UEFI SSH ISO.

Desktop remains the default. Select `YuanxiangOS x86-64 - Headless` in GRUB to disable Pacific presentation and graphical input initialization. Kernel diagnostics are available through COM1 at 115200 baud, 8N1. SSH remains disabled without explicit private deployment configuration.

The optional `yuanxiangos.runtime_probe=1` parameter is intended exclusively for runtime diagnostics. Do not enable it in ordinary deployment configurations.

See docs/YUANXIANGOS_PHASE1_ACCEPTANCE.md for test coverage and remaining limitations.
