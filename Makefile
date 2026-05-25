# GraphOS Makefile - Complete compilation and packaging system

ASM      = nasm
CC       = gcc
CXX      = g++
LD       = ld
OBJCOPY  = objcopy

# 编译标志：32位、无标准库、独立环境
CXXFLAGS = -m32 -ffreestanding -fno-exceptions -fno-rtti -nostdlib \
           -fno-pie -no-pie -fno-stack-protector -Wall -Wextra -O2
#LDFLAGS  = -m elf_i386 -T linker.ld --oformat binary -nostdlib   
LDFLAGS = -m elf_i386 -T linker.ld -nostdlib

# 源文件
ASM_BOOT    = boot/boot.asm
ASM_ENTRY   = kernel/kernel_entry.asm
CPP_SOURCES = kernel/kernel.cpp kernel/vga.cpp kernel/idt.cpp \
              kernel/keyboard.cpp kernel/mouse.cpp kernel/gui.cpp \
              kernel/fs.cpp

# 目标文件
OBJ_ENTRY   = build/kernel_entry.o
CPP_OBJECTS = $(patsubst kernel/%.cpp, build/%.o, $(CPP_SOURCES))
ALL_OBJECTS = $(OBJ_ENTRY) $(CPP_OBJECTS)

# 最终产物
BOOT_BIN    = build/boot.bin
KERNEL_BIN  = build/kernel.bin
OS_IMAGE    = build/os-image.bin
ISO_IMAGE   = build/graphos.iso

.PHONY: all clean run run-iso iso build_dir help

all: $(OS_IMAGE)
	@echo "✓ GraphOS 已成功编译"
	@echo "  Boot 部分: $(BOOT_BIN)"
	@echo "  内核: $(KERNEL_BIN)"
	@echo "  磁盘镜像: $(OS_IMAGE)"
	@echo ""
	@echo "使用 'make run' 在 QEMU 中运行"
	@echo "使用 'make iso' 生成 ISO 文件"

help:
	@echo "GraphOS 编译系统"
	@echo ""
	@echo "目标:"
	@echo "  make all      - 编译所有文件（默认）"
	@echo "  make run      - 在 QEMU 中运行（软盘镜像）"
	@echo "  make iso      - 生成 ISO 光盘镜像"
	@echo "  make run-iso  - 在 QEMU 中运行 ISO 版本"
	@echo "  make clean    - 清除编译产物"
	@echo "  make help     - 显示此帮助信息"

build_dir:
	@mkdir -p build

# ========== 编译引导扇区 ==========
$(BOOT_BIN): $(ASM_BOOT) build_dir
	@echo "[NASM] 编译引导加载程序..."
	@$(ASM) -f bin $(ASM_BOOT) -o $@
	@echo "  ✓ $(BOOT_BIN)"

# ========== 编译汇编入口 ==========
$(OBJ_ENTRY): $(ASM_ENTRY) build_dir
	@echo "[NASM] 编译内核入口..."
	@$(ASM) -f elf32 $(ASM_ENTRY) -o $@
	@echo "  ✓ $(OBJ_ENTRY)"

# ========== 编译 C++ 目标文件 ==========
build/%.o: kernel/%.cpp build_dir
	@echo "[CXX] 编译 $<..."
	@$(CXX) $(CXXFLAGS) -c $< -o $@
	@echo "  ✓ $@"

# ========== 链接内核 ==========
$(KERNEL_BIN): $(ALL_OBJECTS)
	@echo "[LD] 链接内核..."
	@$(LD) $(LDFLAGS) -o $@ $^
	@echo "  ✓ $(KERNEL_BIN)"
	@ls -lh $@

# ========== 合并为磁盘镜像 ==========
$(OS_IMAGE): $(BOOT_BIN) $(KERNEL_BIN)
	@echo "[BUILD] 创建磁盘镜像..."
	@cat $(BOOT_BIN) $(KERNEL_BIN) > $@
	@echo "  ✓ 合并引导和内核"
	@ls -lh $@

# ========== 生成 ISO 光盘镜像 (VirtualBox 兼容) ==========
$(ISO_IMAGE): $(OS_IMAGE)
	@echo "[ISO] 生成可启动 ISO 镜像..."
	@mkdir -p build/iso-root
	@cp $(OS_IMAGE) build/iso-root/
	@echo "  ✓ 准备 ISO 内容"
	
	@# 方法：使用 xorriso/mkisofs 创建可启动 ISO
	@if command -v xorriso >/dev/null 2>&1; then \
		echo "  [xorriso] 创建 ISO..."; \
		xorriso -as mkisofs \
			-R -J \
			-b $(notdir $(OS_IMAGE)) \
			-no-emul-boot \
			-c boot.cat \
			-o $@ \
			build/iso-root/ >/dev/null 2>&1; \
		if [ $$? -eq 0 ]; then \
			echo "  ✓ $(ISO_IMAGE) 已生成"; \
		else \
			echo "  ⚠ xorriso 第一次尝试失败，使用简化模式"; \
			xorriso -as mkisofs -R -J \
				-b $(notdir $(OS_IMAGE)) \
				-no-emul-boot \
				-o $@ \
				build/iso-root/ 2>/dev/null; \
		fi; \
	elif command -v mkisofs >/dev/null 2>&1; then \
		echo "  [mkisofs] 创建 ISO..."; \
		mkisofs -R -J \
			-b $(notdir $(OS_IMAGE)) \
			-no-emul-boot \
			-c boot.cat \
			-o $@ \
			build/iso-root/; \
	else \
		echo "  ✗ 错误：未找到 xorriso 或 mkisofs"; \
		echo "  Ubuntu/Debian: sudo apt-get install xorriso"; \
		echo "  macOS: brew install cdrtools"; \
		exit 1; \
	fi
	@if [ -f $@ ]; then ls -lh $@; fi

# ========== 制作 ISO ==========
iso: $(ISO_IMAGE)
	@echo ""
	@echo "✓ ISO 光盘镜像已生成！"
	@echo "  文件: $(ISO_IMAGE)"
	@echo "  大小: $$(ls -lh $(ISO_IMAGE) | awk '{print $$5}')"
	@echo ""
	@echo "可以用以下方式使用:"
	@echo "  1. QEMU: qemu-system-i386 -cdrom $(ISO_IMAGE)"
	@echo "  2. VirtualBox: 在虚拟机中挂载此 ISO 文件"
	@echo "  3. 刻录: growisofs -dvd-compat -Z /dev/dvd=$(ISO_IMAGE)"

# ========== 在 QEMU 中运行磁盘镜像 ==========
run: $(OS_IMAGE)
	@echo "启动 QEMU (软盘模式)..."
	@qemu-system-i386 -fda $(OS_IMAGE) -m 32M -name "GraphOS" -display gtk 2>/dev/null || \
	qemu-system-i386 -fda $(OS_IMAGE) -m 32M -name "GraphOS"

# ========== 在 QEMU 中运行 ISO ==========
run-iso: $(ISO_IMAGE)
	@echo "启动 QEMU (ISO 模式)..."
	@qemu-system-i386 -cdrom $(ISO_IMAGE) -m 32M -name "GraphOS-ISO" -display gtk 2>/dev/null || \
	qemu-system-i386 -cdrom $(ISO_IMAGE) -m 32M -name "GraphOS-ISO"

# ========== VirtualBox 支持 ==========
# Windows 版本
ifeq ($(OS),Windows_NT)
run-vbox: $(ISO_IMAGE)
	@echo "启动 VirtualBox (ISO 模式)..."
	@bash run-vbox.bat || cmd /c run-vbox.bat

run-vbox-floppy: $(OS_IMAGE)
	@echo "启动 VirtualBox (软盘模式 - 更可靠)..."
	@bash run-vbox-floppy.bat || cmd /c run-vbox-floppy.bat
endif

# ========== 清理编译产物 ==========
clean:
	@echo "清理编译产物..."
	@rm -rf build
	@echo "✓ 完成"

# ========== 显示源文件 ==========
info:
	@echo "GraphOS 编译信息"
	@echo ""
	@echo "引导程序:"
	@echo "  $(ASM_BOOT)"
	@echo ""
	@echo "内核源文件:"
	@echo "  汇编: $(ASM_ENTRY)"
	@echo "  C++: $(CPP_SOURCES)"
	@echo ""
	@echo "编译工具链:"
	@echo "  汇编器: $(ASM)"
	@echo "  C++ 编译器: $(CXX)"
	@echo "  链接器: $(LD)"
	@echo ""
	@echo "编译标志:"
	@echo "  CXXFLAGS: $(CXXFLAGS)"
	@echo "  LDFLAGS: $(LDFLAGS)"