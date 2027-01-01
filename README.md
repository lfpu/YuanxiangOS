# YuanxiangOS - Simple Graphical Operating System

YuanxiangOS is a freestanding C++17 and x86 assembly operating system targeting lightweight server and graphical workloads. Its current AMD64 architecture supports Pacific Desktop and Headless modes, with BIOS, UEFI x64 and UEFI IA32 boot paths. The original i386 graphical system remains available as a legacy target.

## Current AMD64 development status

- Layered hardware, kernel, driver, service, management and application architecture.
- Ring3 applications, bounded system-call interfaces, process isolation, VFS and read-only storage support.
- Server Manager, explicitly provisioned SSH and opt-in lightweight HTTP services.
- Isolated HTTPS management and signed executable A/B update experiments with independent acceptance evidence.
- Phase 7.5 regression completed: 72 host test targets, 12 ordinary QEMU runtime scenarios and 6 SSH/service-management scenarios passed.
- Production HTTPS and Update remain disabled. Production scheduling remains BSP-only; full OS A/B boot, hardware-backed rollback protection and physical-device deployment remain outside the completed acceptance scope.

### Current documentation

- docs/YUANXIANGOS_LAYERED_ARCHITECTURE.md
- [Build instructions](BUILD.md)
- docs/YUANXIANGOS_SDK.md
- docs/YUANXIANGOS_PHASE72_ACCEPTANCE.md
- docs/YUANXIANGOS_PHASE73_ACCEPTANCE.md
- docs/YUANXIANGOS_PHASE74_ACCEPTANCE.md
- docs/YUANXIANGOS_PHASE75_ACCEPTANCE.md

The existing formal AMD64 hybrid ISO is retained at `build/x86_64/yuanxiangos-hybrid.iso`. Current independent regression images are under `build/phase75-regression/`. Never distribute experimental trust roots or private SSH deployment images, and never overwrite an existing hardware installation without explicit authorization.

The following sections document the historical i386 graphical system and its original quick-start procedure.

## 🚀 Quick Start

**VirtualBox 启动 (Windows)**:
```bash
build.bat vbox-floppy
```

**QEMU 启动 (Linux/macOS)**:
```bash
make all && make run
```

📖 **详细指南**: 见 [QUICK_START.md](QUICK_START.md) 和 [BOOT_VBOX_README.md](BOOT_VBOX_README.md)

## 📋 最新修复 (VirtualBox 启动)

✅ **已修复**: "Disk read error!" 错误  
✅ **改进**: boot.asm 磁盘读取逻辑  
✅ **新增**: VirtualBox 快速启动脚本  
✅ **优化**: ISO 生成配置  
✅ **文档**: 完整的故障排查指南

详见: [PROJECT_COMPLETION.md](PROJECT_COMPLETION.md)

## Project Structure

```
YuanxiangOS/
├── boot/
│   └── boot.asm              # 16-bit real mode bootloader
├── kernel/
│   ├── kernel_entry.asm      # 32-bit kernel entry with ISR/IRQ handlers
│   ├── kernel.cpp            # Main kernel initialization and event loop
│   ├── idt.h/cpp             # Interrupt Descriptor Table and PIC remapping
│   ├── vga.h/cpp             # VGA driver (320x200x256 mode)
│   ├── keyboard.h/cpp        # PS/2 keyboard driver
│   ├── mouse.h/cpp           # PS/2 mouse driver
│   ├── gui.h/cpp             # Basic GUI framework
│   └── port.h                # I/O port operations
└── README.md                 # This file
```

## Features

### Boot Loader (boot.asm)
- 16-bit real mode bootloader (512 bytes)
- Loads kernel from disk using BIOS INT 13h
- Sets up minimal GDT (Global Descriptor Table)
- Transitions from real mode to 32-bit protected mode
- Jumps to kernel entry point at 0x1000

### Kernel Entry (kernel_entry.asm)
- Complete ISR (Interrupt Service Request) handlers for exceptions 0-14
- IRQ (Hardware Interrupt) handlers for IRQ0-15 (mapped to INT32-47)
- Proper CPU context saving (general registers, segment registers)
- Exception and interrupt dispatching to C handlers

### Interrupt Descriptor Table (idt.cpp/h)
- IDT setup with 256 entries
- PIC (Programmable Interrupt Controller) remapping
- IRQ0-7 mapped to INT32-39 (Master PIC)
- IRQ8-15 mapped to INT40-47 (Slave PIC)
- Supports registering custom IRQ handlers
- Safe bounds checking on all operations

### VGA Graphics Driver (vga.cpp/h)
- VGA Mode 13h: 320×200 pixels, 256 colors
- Double buffering for flicker-free graphics
- Primitive drawing functions:
  - `set_pixel()` - Draw single pixel
  - `fill_rect()` - Fill rectangle with color
  - `draw_rect()` - Draw rectangle outline
  - `draw_line()` - Bresenham line algorithm
  - `draw_circle()` - Midpoint circle algorithm
  - `fill_circle()` - Filled circle
  - `draw_char()` - Character rendering with 8×8 font
  - `draw_string()` - String rendering with text wrapping
- Custom palette setup for GUI colors
- Boundary checking on all drawing operations

### Keyboard Driver (keyboard.cpp/h)
- PS/2 keyboard support via IRQ1
- Scancode to ASCII conversion
- Modifier key tracking (SHIFT, CTRL, ALT)
- CAPS LOCK support
- Customizable keyboard event handlers
- US keyboard layout

### Mouse Driver (mouse.cpp/h)
- PS/2 mouse support via IRQ12
- Movement tracking with screen boundary clamping
- Button state tracking (left, right, middle)
- Signed displacement handling
- Custom mouse event handlers

### GUI Framework (gui.cpp/h)
- Desktop environment with taskbar
- Window management system
- Button widget with hover/pressed states
- Window rendering with title bar and close button
- Mouse cursor rendering
- Event dispatching for mouse and keyboard
- Customizable event handlers

### Main Kernel (kernel.cpp)
- Subsystem initialization order:
  1. IDT setup and enable interrupts
  2. VGA initialization
  3. Keyboard driver setup
  4. Mouse driver setup
  5. GUI framework initialization
- Event-driven architecture
- Main loop with timer-based refresh
- Graceful shutdown on ESC key press

## Improvements Made

### Code Quality Enhancements
1. **Bounds Checking**: All drawing and I/O operations validate input parameters
2. **Error Handling**: Safe IRQ handler registration with validation
3. **Resource Protection**: Buffer overflow prevention in string and pixel operations
4. **Assembly Safety**: Proper context saving in interrupt handlers
5. **Type Safety**: Used proper types for pixel coordinates and colors

### Safety Improvements
- Added bounds checking to `VGA::set_pixel()`, `VGA::fill_rect()`, `VGA::draw_rect()`
- Added safe string handling in `VGA::draw_string()` with text wrapping
- Added IRQ validation in `register_irq_handler()` and `irq_common_handler()`
- Added character validation in `VGA::draw_char()`
- Added IDT entry bounds checking in `IDT::set_gate()`

### Architectural Improvements
1. **ISR/IRQ Separation**: Distinct entry points for exceptions vs hardware interrupts
2. **Event-Driven Design**: Keyboard and mouse events processed through handlers
3. **Double Buffering**: Smooth graphics without flicker
4. **PIC Remapping**: Proper interrupt vector mapping (0-7 → 32-39, 8-15 → 40-47)
5. **Hardware Abstraction**: Clean interfaces for each driver

### Documentation
- Added detailed comments throughout codebase
- Clear exception and interrupt naming
- Documented PS/2 protocol handling
- Explained VGA mode setup procedure

## Compilation Notes

This project requires:
- Cross-compiler for i386-elf target (GCC with binutils)
- NASM assembler for assembly files
- Proper linker script to layout code correctly
- Bootloader signature (0xAA55) at end of boot sector

## Running the OS

To test with QEMU:
```bash
qemu-system-i386 -fda yuanxiangos.img
```

Or with VirtualBox, create a 1.44MB floppy image containing the compiled kernel.

## Future Enhancements

Possible improvements for a more complete OS:
1. Memory management (paging, virtual memory)
2. Multitasking and process scheduling
3. File system support
4. Network drivers
5. More complete GUI with window manager
6. Shell/command interpreter
7. Device drivers (serial, parallel, etc.)
8. Exception handling and error recovery
9. Debug logging system
10. Performance optimizations

## Notes

- This is an educational OS - not suitable for production use
- Some hardware assumptions (assumes x86 compatible CPU)
- Limited error recovery in critical sections
- Single-threaded execution
- No privilege levels/security boundaries

## License

Educational project - feel free to use for learning purposes.


## Current AMD64 Architecture and Roadmap

The earlier sections describe the historical i386 implementation. The current primary YuanxiangOS architecture is native AMD64 with Pacific Desktop, GRUB Multiboot2 BIOS/UEFI boot, Ring 3 processes, virtual memory, lwIP networking and an independently loaded SSH service.

The authoritative architecture audit and planned L0-L6 evolution are documented in docs/YUANXIANGOS_LAYERED_ARCHITECTURE.md.

YuanxiangOS now has an independent AMD64 Core Runtime with optional Pacific Desktop and Headless startup. Select YuanxiangOS x86-64 - Headless in the GRUB menu to run without the desktop. QEMU BIOS/UEFI and VirtualBox boot regressions have passed, together with QEMU SSH Exec and PTY tests. See docs/YUANXIANGOS_PHASE1_ACCEPTANCE.md for the verified scope and remaining acceptance work. The broader L0-L6 architecture remains under development.

Current AMD64 build commands:

- `build.bat all64`: AMD64 kernel and application build.
- `build.bat grubiso`: general-purpose BIOS/UEFI hybrid ISO.
- `build.bat sshiso`: private BIOS SSH deployment ISO.
- `build.bat sshhybridiso`: private BIOS/UEFI SSH deployment ISO.

See [BUILD.md](BUILD.md), docs/YUANXIANGOS_SSH_DEPLOYMENT.md, and docs/YUANXIANGOS_SDK.md for operational instructions.
