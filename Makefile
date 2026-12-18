# GraphOS Makefile - Complete compilation and packaging system

ASM      = nasm
CC       = gcc
CXX      = g++
LD       = ld
OBJCOPY  = objcopy

# 编译标志：32位、无标准库、独立环境
CXXFLAGS = -m32 -ffreestanding -fno-exceptions -fno-rtti -nostdlib \
           -fno-pie -no-pie -fno-stack-protector -msoft-float -mno-sse -mno-sse2 -mno-mmx -Wall -Wextra -O2
#LDFLAGS  = -m elf_i386 -T linker.ld --oformat binary -nostdlib   
LDFLAGS = -m elf_i386 -T linker.ld -nostdlib

# 源文件
ASM_BOOT    = boot/boot.asm
ASM_ENTRY   = kernel/kernel_entry.asm
CPP_SOURCES = kernel/kernel.cpp kernel/vga.cpp kernel/idt.cpp \
              kernel/keyboard.cpp kernel/mouse.cpp kernel/gui.cpp \
              kernel/fs.cpp kernel/apps/application_manager.cpp kernel/apps/pacific_builtin.cpp \
 kernel/window/window_manager.cpp kernel/services/system_services.cpp kernel/memory/physical_memory.cpp kernel/memory/kernel_heap.cpp kernel/memory/memory_init.cpp kernel/loader/elf_loader.cpp kernel/loader/module_manager.cpp kernel/loader/loader_test.cpp kernel/loader/boot_modules.cpp kernel/loader/application_discovery.cpp kernel/arch/x86/gdt.cpp kernel/memory/virtual_memory.cpp kernel/process/process.cpp kernel/process/user_memory.cpp kernel/loader/user_elf_loader.cpp kernel/process/user_probe_test.cpp kernel/process/gui_ipc.cpp kernel/process/user_application.cpp kernel/loader/user_manifest.cpp

# 目标文件
OBJ_ENTRY   = build/kernel_entry.o
CPP_SOURCES += kernel/graphics/graphics_backend.cpp kernel/graphics/pci.cpp kernel/graphics/virtio_pci.cpp kernel/graphics/virtio_gpu.cpp kernel/graphics/vbe_flip.cpp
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
	@mkdir -p $(dir $@)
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
# Canonical GRUB ISO build. Application sources are built independently.
.PHONY: grub-apps

grub-apps:
	$(MAKE) -C apps/counter all
	$(MAKE) -C apps/user_probe all
	$(MAKE) -C apps/counter_user all
	$(MAKE) -C apps/color_demo all

$(ISO_IMAGE): $(KERNEL_BIN) grub-apps sdk/build/package_iso.py bootloader/grub.cfg
	python3 sdk/build/package_iso.py --kernel $(KERNEL_BIN) --grub bootloader/grub.cfg --output $@ build/applications/Counter.gapp build/applications/UserProbe.gapp build/applications/CounterUser.gapp build/applications/ColorDemo.gapp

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