# YuanxiangOS x86-64: LattePanda Boot Guide

## 1. Target hardware

First-generation LattePanda, Intel Atom x5-Z8350, 4 GB RAM, 64 GB eMMC. The processor supports x86-64, but firmware bitness must be considered independently. YuanxiangOS now supports both IA32 and x64 UEFI boot paths into the same native AMD64 kernel.

## 2. Build the image

From the YuanxiangOS project root on Windows:

    build.bat grubiso

Output: `build/x86_64/yuanxiangos-hybrid.iso`.

The legacy 32-bit image can still be built using `build.bat grubiso32`. Do not confuse `build/yuanxiangos.iso` with the native x86-64 hybrid image.

## 3. Create a USB boot medium using Rufus

1. Connect a spare USB flash drive. All existing data on the selected USB drive may be erased.
2. Select the USB drive in Rufus. Verify the device name and capacity carefully.
3. Select `build/x86_64/yuanxiangos-hybrid.iso` as the boot image.
4. Start writing. If Rufus offers ISO mode and DD Image mode, prefer DD Image mode for the first test because it preserves the tested GPT and EFI system partition layout.
5. Wait until writing completes and safely eject the drive.

The image contains both `/EFI/BOOT/BOOTIA32.EFI` and `/EFI/BOOT/BOOTX64.EFI`. Its appended EFI system partition is 32 MiB. No external EFI executable needs to be copied manually in DD mode.

The raw-image USB layout has passed virtual USB mass-storage boot testing under both UEFI architectures in QEMU. Actual Rufus operation and physical USB firmware compatibility have not yet been verified.

## 4. First physical boot

1. Shut down the LattePanda and connect the USB drive, HDMI display and keyboard.
2. Enter the firmware boot menu or setup. Prefer the one-time boot menu instead of permanently changing boot priority.
3. Select the UEFI USB boot entry. If Secure Boot blocks the unsigned development image, disable Secure Boot temporarily if the firmware supports it.
4. Select `YuanxiangOS Pacific x86-64 - Automatic` in GRUB.
5. If the display fails, retry using 1024x768 or Safe 640x480. Mode availability depends on firmware GOP support.
6. Check whether the Pacific desktop appears and remains stable.
7. Test keyboard and mouse availability separately. A successful GRUB keyboard interaction does not establish kernel USB HID support.
8. Remove the USB drive after shutdown and verify that the existing Ubuntu installation still boots.

Do not install YuanxiangOS onto eMMC, repartition the eMMC, or overwrite Ubuntu during this initial test. This migration does not include an eMMC installer.

## 5. Important limitations

- Native USB xHCI host, USB HID and USB mass-storage runtime drivers are not implemented. PCI USB controller discovery is diagnostic only.
- PS/2 initialization is bounded by timeouts; an unavailable mouse no longer prevents desktop startup in the tested QEMU configuration.
- Intel integrated graphics uses the firmware framebuffer rather than an accelerated Intel graphics driver.
- Firmware framebuffer addresses above 4 GiB are not currently supported.
- Physical memory allocation and direct MMIO mappings remain limited to addresses below 4 GiB despite the native 64-bit execution environment.
- Wi-Fi, eMMC persistence, touchscreen, sound, ACPI power management and physical LattePanda boot remain unverified.
- The current image is a bootable development system, not a production hardware installer.

## 6. Troubleshooting

| Symptom | Interpretation and next step |
|---|---|
| USB device absent from the firmware boot menu | Check USB selection, DD write completion, firmware USB boot settings and Secure Boot. |
| GRUB appears but the kernel does not start | Record the selected menu entry and exact GRUB error. |
| Display becomes black after GRUB | Retry a lower resolution; investigate firmware framebuffer handoff and address range. |
| Desktop appears but USB keyboard/mouse stops responding | Native USB HID support is missing; test whether firmware legacy PS/2 emulation remains available. |
| Desktop appears but no network or disk is available | Relevant physical device drivers are outside the current migration scope. |

## 7. Virtual machine configuration

VirtualBox 7.2.8: Other/Unknown (64-bit), 512 MiB RAM, 128 MiB VRAM, one CPU, Long Mode and PAE enabled, VBoxVGA, PS/2 mouse and keyboard, DVD boot first. No virtual hard disk is required.

BIOS mode activates the existing VBE double-page scanout backend in the tested configuration. UEFI IA32 and x64 modes use the software framebuffer when VBE page flipping is unavailable.

Use `run-vbox64.bat` to launch the separate YuanxiangOS64-Desktop VM after building, or `build.bat vbox64` to build and launch it. Existing legacy test VM settings are not automatically changed. The new launcher script has successfully launched the independent YuanxiangOS64-Desktop VM on VirtualBox 7.2.8.

See `docs/X86_64_MIGRATION.md` for migration details, test evidence and limitations.
