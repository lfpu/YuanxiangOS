.DEFAULT_GOAL := all
OUT := ../../build/x86_64-probe
ASM := nasm
CXX := g++
LD := ld
CXXFLAGS := -ffunction-sections -fdata-sections -m64 -std=c++17 -O2 -Wall -Wextra -Werror -ffreestanding -fno-pie -fno-pic -fno-exceptions -fno-rtti -fno-stack-protector -fno-unwind-tables -fno-asynchronous-unwind-tables -mno-red-zone -mgeneral-regs-only

.PHONY: all inspect iso clean
all: $(OUT)/probe.elf

$(OUT):
	mkdir -p $@

$(OUT)/bootstrap.o: bootstrap.asm Makefile | $(OUT)
	$(ASM) -f elf64 -Wall -Werror -w-reloc-abs-dword -w-reloc-rel-dword $< -o $@

$(OUT)/probe.o: probe.cpp Makefile | $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/boot_info.o: ../../kernel/boot/boot_info.cpp ../../kernel/boot/boot_info.h ../../kernel/multiboot.h Makefile | $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/gdt64.o: ../../kernel/arch/x86/gdt64.cpp ../../kernel/arch/x86/gdt.h Makefile | $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/physical_memory.o: ../../kernel/memory/physical_memory.cpp ../../kernel/memory/physical_memory.h ../../kernel/multiboot.h Makefile | $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/kernel_heap.o: ../../kernel/memory/kernel_heap.cpp ../../kernel/memory/kernel_heap.h Makefile | $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/virtual_memory64.o: ../../kernel/memory/virtual_memory64.cpp ../../kernel/memory/virtual_memory.h ../../kernel/memory/paging64.h ../../kernel/memory/physical_memory.h ../../kernel/boot/boot_info.h Makefile | $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/probe.elf: $(OUT)/bootstrap.o $(OUT)/probe.o $(OUT)/boot_info.o $(OUT)/gdt64.o $(OUT)/physical_memory.o $(OUT)/kernel_heap.o $(OUT)/virtual_memory64.o $(OUT)/interrupt_entry64.o $(OUT)/idt64.o $(OUT)/process64.o $(OUT)/gui_ipc64.o $(OUT)/user_memory.o $(OUT)/user_elf_loader64.o $(OUT)/mouse.o linker.ld
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 --build-id=none --gc-sections -T linker.ld -o $@ $(filter %.o,$^)
	grub-file --is-x86-multiboot2 $@

inspect: all
	readelf -h -l -W $(OUT)/probe.elf
	nm -u $(OUT)/probe.elf

iso: all
	mkdir -p $(OUT)/iso-root/boot/grub
	cp $(OUT)/probe.elf $(OUT)/iso-root/boot/probe.elf
	printf '%s\n' 'set timeout=0' 'set default=0' 'menuentry "GraphOS x86-64 Bootstrap Probe" {' '  multiboot2 /boot/probe.elf' '  boot' '}' > $(OUT)/iso-root/boot/grub/grub.cfg
	grub-script-check $(OUT)/iso-root/boot/grub/grub.cfg
	grub-mkrescue -o $(OUT)/probe.iso $(OUT)/iso-root

clean:
	rm -rf $(OUT)

$(OUT)/interrupt_entry64.o: ../../kernel/arch/x86/interrupt_entry64.asm Makefile | $(OUT)
	$(ASM) -f elf64 -Wall -Werror -w-reloc-rel-dword $< -o $@

$(OUT)/idt64.o: ../../kernel/idt64.cpp ../../kernel/idt.h ../../kernel/arch/x86/interrupt_frame64.h Makefile | $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/process64.o: ../../kernel/process/process64.cpp ../../kernel/process/process.h ../../kernel/idt.h ../../sdk/include/graphos/syscall.h Makefile | $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/gui_ipc64.o: ../../kernel/process/gui_ipc64.cpp ../../kernel/process/gui_ipc.h Makefile | $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/user_memory.o: ../../kernel/process/user_memory.cpp ../../kernel/process/user_memory.h Makefile | $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/user_elf_loader64.o: ../../kernel/loader/user_elf_loader64.cpp ../../kernel/loader/user_elf_loader.h ../../kernel/loader/elf64.h Makefile | $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/mouse.o: ../../kernel/mouse.cpp ../../kernel/mouse.h Makefile | $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

.PHONY: FORCE_USER_PROBE
FORCE_USER_PROBE:

$(OUT)/user_probe.gapp: FORCE_USER_PROBE | $(OUT)
	$(MAKE) -C ../../apps/user_probe ARCH=x86_64
	cp ../../build/applications/x86_64/UserProbe.gapp $@

$(OUT)/user_probe_image.o: $(OUT)/user_probe.gapp
	cd $(OUT) && $(LD) -m elf_x86_64 -r -b binary user_probe.gapp -o user_probe_image.o

$(OUT)/probe.elf: $(OUT)/user_probe_image.o

$(OUT)/elf_loader64.o: ../../kernel/loader/elf_loader64.cpp ../../kernel/loader/elf_loader.h ../../kernel/loader/elf64.h Makefile | $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/user_manifest64.o: ../../kernel/loader/user_manifest64.cpp ../../kernel/loader/user_manifest.h ../../kernel/loader/elf64.h Makefile | $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/relocation_probe.o: relocation_probe.asm Makefile | $(OUT)
	$(ASM) -f elf64 -Wall -Werror -w-reloc-rel-dword -w-reloc-abs-qword $< -o $@

$(OUT)/relocation_probe.gapp: $(OUT)/relocation_probe.o
	$(LD) -m elf_x86_64 -shared -Bsymbolic --no-undefined -z noexecstack -z separate-code -z max-page-size=4096 --hash-style=sysv --build-id=none -e relocation_probe_entry -o $@ $<

$(OUT)/relocation_probe_image.o: $(OUT)/relocation_probe.gapp
	cd $(OUT) && $(LD) -m elf_x86_64 -r -b binary relocation_probe.gapp -o relocation_probe_image.o

.PHONY: FORCE_COUNTER_IMAGES
FORCE_COUNTER_IMAGES:

$(OUT)/counter_module.gapp: FORCE_COUNTER_IMAGES | $(OUT)
	$(MAKE) -C ../../apps/counter ARCH=x86_64
	cp ../../build/applications/x86_64/Counter.gapp $@

$(OUT)/counter_user.gapp: FORCE_COUNTER_IMAGES | $(OUT)
	$(MAKE) -C ../../apps/counter_user ARCH=x86_64
	cp ../../build/applications/x86_64/CounterUser.gapp $@

$(OUT)/counter_module_image.o: $(OUT)/counter_module.gapp
	cd $(OUT) && $(LD) -m elf_x86_64 -r -b binary counter_module.gapp -o counter_module_image.o

$(OUT)/counter_user_image.o: $(OUT)/counter_user.gapp
	cd $(OUT) && $(LD) -m elf_x86_64 -r -b binary counter_user.gapp -o counter_user_image.o

$(OUT)/probe.elf: $(OUT)/elf_loader64.o $(OUT)/user_manifest64.o $(OUT)/relocation_probe_image.o $(OUT)/counter_module_image.o $(OUT)/counter_user_image.o
