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

$(OUT)/boot_info.o: ../../kernel/boot/boot_info.cpp ../../kernel/boot/boot_info.h ../../kernel/boot/boot_mode.h ../../kernel/multiboot.h Makefile | $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/gdt64.o: ../../kernel/arch/x86/gdt64.cpp ../../kernel/arch/x86/gdt.h ../../kernel/arch/x86/cpu_descriptors64.h Makefile | $(OUT)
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
	printf '%s\n' 'set timeout=0' 'set default=0' 'menuentry "YuanxiangOS x86-64 Bootstrap Probe" {' '  multiboot2 /boot/probe.elf' '  boot' '}' > $(OUT)/iso-root/boot/grub/grub.cfg
	grub-script-check $(OUT)/iso-root/boot/grub/grub.cfg
	grub-mkrescue -o $(OUT)/probe.iso $(OUT)/iso-root

clean:
	rm -rf $(OUT)

$(OUT)/interrupt_entry64.o: ../../kernel/arch/x86/interrupt_entry64.asm Makefile | $(OUT)
	$(ASM) -f elf64 -Wall -Werror -w-reloc-rel-dword $< -o $@

$(OUT)/idt64.o: ../../kernel/idt64.cpp ../../kernel/idt.h ../../kernel/arch/x86/interrupt_frame64.h Makefile | $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/process64.o: ../../kernel/process/process64.cpp ../../kernel/process/smp_execution_authority.h ../../kernel/process/smp_process_lifetime.h ../../kernel/process/smp_process_registry.h ../../kernel/process/smp_scheduler.h ../../kernel/process/wait_registry.h ../../kernel/process/tty.h ../../kernel/process/process.h ../../kernel/process/capabilities.h ../../kernel/idt.h ../../sdk/include/yuanxiangos/syscall.h Makefile | $(OUT)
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

$(OUT)/user_probe.xap: FORCE_USER_PROBE | $(OUT)
	$(MAKE) -C ../../apps/user_probe ARCH=x86_64
	cp ../../build/applications/x86_64/UserProbe.xap $@

$(OUT)/user_probe_image.o: $(OUT)/user_probe.xap
	cd $(OUT) && $(LD) -m elf_x86_64 -r -b binary user_probe.xap -o user_probe_image.o

$(OUT)/probe.elf: $(OUT)/user_probe_image.o

$(OUT)/elf_loader64.o: ../../kernel/loader/elf_loader64.cpp ../../kernel/loader/elf_loader.h ../../kernel/loader/elf64.h Makefile | $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/user_manifest64.o: ../../kernel/loader/user_manifest64.cpp ../../kernel/loader/user_manifest.h ../../kernel/loader/elf64.h Makefile | $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/relocation_probe.o: relocation_probe.asm Makefile | $(OUT)
	$(ASM) -f elf64 -Wall -Werror -w-reloc-rel-dword -w-reloc-abs-qword $< -o $@

$(OUT)/relocation_probe.xap: $(OUT)/relocation_probe.o
	$(LD) -m elf_x86_64 -shared -Bsymbolic --no-undefined -z noexecstack -z separate-code -z max-page-size=4096 --hash-style=sysv --build-id=none -e relocation_probe_entry -o $@ $<

$(OUT)/relocation_probe_image.o: $(OUT)/relocation_probe.xap
	cd $(OUT) && $(LD) -m elf_x86_64 -r -b binary relocation_probe.xap -o relocation_probe_image.o

.PHONY: FORCE_COUNTER_IMAGES
FORCE_COUNTER_IMAGES:

$(OUT)/counter_module.xap: FORCE_COUNTER_IMAGES | $(OUT)
	$(MAKE) -C ../../apps/counter ARCH=x86_64
	cp ../../build/applications/x86_64/Counter.xap $@

$(OUT)/counter_user.xap: FORCE_COUNTER_IMAGES | $(OUT)
	$(MAKE) -C ../../apps/counter_user ARCH=x86_64
	cp ../../build/applications/x86_64/CounterUser.xap $@

$(OUT)/counter_module_image.o: $(OUT)/counter_module.xap
	cd $(OUT) && $(LD) -m elf_x86_64 -r -b binary counter_module.xap -o counter_module_image.o

$(OUT)/counter_user_image.o: $(OUT)/counter_user.xap
	cd $(OUT) && $(LD) -m elf_x86_64 -r -b binary counter_user.xap -o counter_user_image.o

$(OUT)/probe.elf: $(OUT)/elf_loader64.o $(OUT)/user_manifest64.o $(OUT)/relocation_probe_image.o $(OUT)/counter_module_image.o $(OUT)/counter_user_image.o


# Link production read-only filesystem support for SystemQuery syscalls.
$(OUT)/fs.o: ../../kernel/fs.cpp ../../kernel/fs.h ../../kernel/loader/boot_modules.h Makefile | $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/boot_modules.o: ../../kernel/loader/boot_modules.cpp ../../kernel/loader/boot_modules.h Makefile | $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/boot_fs_support.o: boot_fs_support.cpp Makefile | $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/probe.elf: $(OUT)/fs.o $(OUT)/boot_modules.o $(OUT)/boot_fs_support.o

.PHONY: boot-mode-test
boot-mode-test: | $(OUT)
	$(CXX) -std=c++17 -Wall -Wextra -Werror boot_mode_test.cpp -o $(OUT)/boot_mode_test
	$(OUT)/boot_mode_test

# Link the real platform IRQ implementation rather than replacing it with
# test stubs. The independent probe retains its default PIC/PIT backend.
$(OUT)/apic_irq.o: ../../kernel/platform/apic_irq.cpp ../../kernel/platform/apic_irq.h ../../kernel/platform/apic_timer_encoding.h ../../kernel/platform/apic_timer_ownership.h Makefile | $(OUT)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(OUT)/apic_timer.o: ../../kernel/platform/apic_timer.cpp ../../kernel/platform/apic_timer.h ../../kernel/platform/clock_event.h Makefile | $(OUT)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(OUT)/probe.elf: $(OUT)/apic_irq.o $(OUT)/apic_timer.o

-include $(OUT)/apic_irq.d $(OUT)/apic_timer.d

# Shared device IRQ dispatch is now referenced by the production IDT.
$(OUT)/device_irq.o: ../../kernel/platform/device_irq.cpp ../../kernel/platform/device_irq.h ../../kernel/platform/device_irq_registry.h Makefile | $(OUT)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(OUT)/probe.elf: $(OUT)/device_irq.o
-include $(OUT)/device_irq.d

.PHONY: device-irq-tests
device-irq-tests: | $(OUT)
	$(CXX) -std=c++17 -Wall -Wextra -Werror device_irq_registry_test.cpp -o $(OUT)/device_irq_registry_test
	$(OUT)/device_irq_registry_test
	$(CXX) -std=c++17 -Wall -Wextra -Werror network_irq_mode_test.cpp -o $(OUT)/network_irq_mode_test
	$(OUT)/network_irq_mode_test

.PHONY: service-registry-test
service-registry-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror service_registry_test.cpp -o $(OUT)/service_registry_test
	$(OUT)/service_registry_test

.PHONY: capability-tests
capability-tests: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror sha256_test.cpp -o $(OUT)/sha256_test
	$(OUT)/sha256_test
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror trusted_application_test.cpp -o $(OUT)/trusted_application_test
	$(OUT)/trusted_application_test

# Production IDT dispatches MSI vectors through the shared MSI IRQ registry.
# Link the real implementation in the independent AMD64 CPU probe as well.
$(OUT)/msi_irq.o: ../../kernel/platform/msi_irq.cpp ../../kernel/platform/msi_irq.h Makefile | $(OUT)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(OUT)/probe.elf: $(OUT)/msi_irq.o
-include $(OUT)/msi_irq.d

.PHONY: service-client-test
service-client-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror service_client_test.cpp -o $(OUT)/service_client_test
	$(OUT)/service_client_test

.PHONY: service-audit-test
service-audit-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror service_audit_test.cpp -o $(OUT)/service_audit_test
	$(OUT)/service_audit_test

.PHONY: serial-management-test
serial-management-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror serial_management_test.cpp -o $(OUT)/serial_management_test
	$(OUT)/serial_management_test

.PHONY: network-health-test
network-health-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror network_health_test.cpp -o $(OUT)/network_health_test
	$(OUT)/network_health_test

.PHONY: logging-policy-test
logging-policy-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror logging_policy_test.cpp -o $(OUT)/logging_policy_test
	$(OUT)/logging_policy_test
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror log_buffer_test.cpp -o $(OUT)/log_buffer_test
	$(OUT)/log_buffer_test

.PHONY: watchdog-policy-test
watchdog-policy-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror watchdog_policy_test.cpp -o $(OUT)/watchdog_policy_test
	$(OUT)/watchdog_policy_test

.PHONY: partition-table-test
partition-table-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror partition_table_test.cpp ../../kernel/storage/partition_table.cpp ../../kernel/storage/block_device.cpp -o $(OUT)/partition_table_test
	$(OUT)/partition_table_test

.PHONY: vfs-test
vfs-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror vfs_test.cpp ../../kernel/vfs/vfs.cpp ../../kernel/vfs/descriptor_table.cpp -o $(OUT)/vfs_test
	$(OUT)/vfs_test

.PHONY: block-write-policy-test
block-write-policy-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror block_write_policy_test.cpp -o $(OUT)/block_write_policy_test
	$(OUT)/block_write_policy_test

.PHONY: fat32-test
fat32-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror fat32_test.cpp ../../kernel/storage/storage_manager.cpp ../../kernel/storage/fat32.cpp ../../kernel/storage/partition_table.cpp ../../kernel/storage/block_device.cpp ../../kernel/vfs/vfs.cpp -o $(OUT)/fat32_test
	$(OUT)/fat32_test

.PHONY: persistent-store-test
persistent-store-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror persistent_store_test.cpp ../../kernel/storage/persistent_store.cpp ../../kernel/storage/block_device.cpp -o $(OUT)/persistent_store_test
	$(OUT)/persistent_store_test

.PHONY: cpu-runtime-table-test
cpu-runtime-table-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror cpu_runtime_table_test.cpp -o $(OUT)/cpu_runtime_table_test
	$(OUT)/cpu_runtime_table_test

.PHONY: cpu-descriptors64-test
cpu-descriptors64-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror cpu_descriptors64_test.cpp -o $(OUT)/cpu_descriptors64_test
	$(OUT)/cpu_descriptors64_test

# The shared AMD64 process manager uses the real TTY lifecycle and I/O
# implementation even when built outside the production service manager.
$(OUT)/tty.o: ../../kernel/process/tty.cpp ../../kernel/process/tty.h ../../kernel/process/tty_queue.h Makefile | $(OUT)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(OUT)/probe.elf: $(OUT)/tty.o
-include $(OUT)/tty.d

.PHONY: cpu-private-resources-test
cpu-private-resources-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror cpu_private_resources_test.cpp -o $(OUT)/cpu_private_resources_test
	$(OUT)/cpu_private_resources_test

.PHONY: ap-trampoline-memory-test
ap-trampoline-memory-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror ap_trampoline_memory_test.cpp -o $(OUT)/ap_trampoline_memory_test
	$(OUT)/ap_trampoline_memory_test

.PHONY: ap-trampoline-claim-test
ap-trampoline-claim-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror ap_trampoline_claim_test.cpp -o $(OUT)/ap_trampoline_claim_test
	$(OUT)/ap_trampoline_claim_test

.PHONY: ap-boot-memory-view-test
ap-boot-memory-view-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror ap_boot_memory_view_test.cpp -o $(OUT)/ap_boot_memory_view_test
	$(OUT)/ap_boot_memory_view_test

.PHONY: ap-startup-slot-claims-test
ap-startup-slot-claims-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror ap_startup_slot_claims_test.cpp -o $(OUT)/ap_startup_slot_claims_test
	$(OUT)/ap_startup_slot_claims_test

.PHONY: ap-multi-ipi-policy-test
ap-multi-ipi-policy-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror ap_multi_ipi_policy_test.cpp -o $(OUT)/ap_multi_ipi_policy_test
	$(OUT)/ap_multi_ipi_policy_test

.PHONY: smp-sync-test smp-sync-freestanding-test
smp-sync-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror -pthread smp_sync_test.cpp -o $(OUT)/smp_sync_test
	timeout 60s $(OUT)/smp_sync_test

smp-sync-freestanding-test: | $(OUT)
	$(CXX) -m64 -std=c++17 -O2 -Wall -Wextra -Werror -ffreestanding -fno-pie -fno-pic -fno-exceptions -fno-rtti -fno-stack-protector -fno-unwind-tables -fno-asynchronous-unwind-tables -fno-threadsafe-statics -fno-use-cxa-atexit -mno-red-zone -mgeneral-regs-only -c smp_sync_freestanding_probe.cpp -o $(OUT)/smp_sync_freestanding_probe.o
	test -z "$$(nm -u $(OUT)/smp_sync_freestanding_probe.o)"
	@echo '[PASS] Freestanding AMD64 synchronization probe has no unresolved runtime dependencies'

.PHONY: cpu-local-context-test
cpu-local-context-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror -pthread cpu_local_context_test.cpp -o $(OUT)/cpu_local_context_test
	timeout 60s $(OUT)/cpu_local_context_test

.PHONY: cpu-local-access-test
cpu-local-access-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror cpu_local_access_test.cpp -o $(OUT)/cpu_local_access_test
	$(OUT)/cpu_local_access_test

.PHONY: address-space-activity-test
address-space-activity-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror -pthread address_space_activity_test.cpp -o $(OUT)/address_space_activity_test
	timeout 60s $(OUT)/address_space_activity_test

.PHONY: runtime-ipi-test
runtime-ipi-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror runtime_ipi_test.cpp -o $(OUT)/runtime_ipi_test
	$(OUT)/runtime_ipi_test

.PHONY: smp-fixture-authorization-test
smp-fixture-authorization-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror smp_fixture_authorization_test.cpp -o $(OUT)/smp_fixture_authorization_test
	$(OUT)/smp_fixture_authorization_test

.PHONY: smp-work-gate-test
smp-work-gate-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror -pthread smp_work_gate_test.cpp -o $(OUT)/smp_work_gate_test
	timeout 60s $(OUT)/smp_work_gate_test

.PHONY: smp-worker-freestanding-test
smp-worker-freestanding-test: | $(OUT)
	$(CXX) $(CXXFLAGS) -fno-threadsafe-statics -fno-use-cxa-atexit -c smp_worker_freestanding_probe.cpp -o $(OUT)/smp_worker_freestanding_probe.o
	python3 check_smp_worker_symbols.py $(OUT)/smp_worker_freestanding_probe.o

.PHONY: ap-runtime-idt64-test
ap-runtime-idt64-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror ap_runtime_idt64_test.cpp -o $(OUT)/ap_runtime_idt64_test
	$(OUT)/ap_runtime_idt64_test

.PHONY: runtime-ipi-mailbox-test
runtime-ipi-mailbox-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror -pthread runtime_ipi_mailbox_test.cpp -o $(OUT)/runtime_ipi_mailbox_test
	timeout 60s $(OUT)/runtime_ipi_mailbox_test

.PHONY: tlb-leaf-transition-test
tlb-leaf-transition-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror tlb_leaf_transition_test.cpp -o $(OUT)/tlb_leaf_transition_test
	$(OUT)/tlb_leaf_transition_test

.PHONY: smp-scheduler-test
smp-scheduler-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror -pthread smp_scheduler_test.cpp -o $(OUT)/smp_scheduler_test
	timeout 60s $(OUT)/smp_scheduler_test

.PHONY: scheduler-return64-test
scheduler-return64-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror -pthread scheduler_return64_test.cpp -o $(OUT)/scheduler_return64_test
	timeout 60s $(OUT)/scheduler_return64_test

$(OUT)/scheduler_stack_switch64.o: ../../kernel/arch/x86/scheduler_stack_switch64.asm Makefile | $(OUT)
	$(ASM) -f elf64 -Wall -Werror $< -o $@

.PHONY: scheduler-stack-switch64-test
scheduler-stack-switch64-test: $(OUT)/scheduler_stack_switch64.o $(OUT)/scheduler_stack_register_probe.o
	$(CXX) -m64 -std=c++17 -O2 -Wall -Wextra -Werror -mno-red-zone -pthread scheduler_stack_switch64_test.cpp $^ -o $(OUT)/scheduler_stack_switch64_test
	timeout 60s $(OUT)/scheduler_stack_switch64_test

$(OUT)/scheduler_stack_register_probe.o: scheduler_stack_register_probe.asm Makefile | $(OUT)
	$(ASM) -f elf64 -Wall -Werror -w-reloc-rel-dword $< -o $@

$(OUT)/scheduler_context_switch64.o: ../../kernel/arch/x86/scheduler_context_switch64.asm Makefile | $(OUT)
	$(ASM) -f elf64 -Wall -Werror $< -o $@

.PHONY: scheduler-context64-test
scheduler-context64-test: $(OUT)/scheduler_context_switch64.o
	$(CXX) -m64 -std=c++17 -O2 -Wall -Wextra -Werror -mno-red-zone -mgeneral-regs-only -pthread scheduler_context64_test.cpp $^ -o $(OUT)/scheduler_context64_test
	timeout 60s $(OUT)/scheduler_context64_test

.PHONY: scheduler-context-migration64-test
scheduler-context-migration64-test: $(OUT)/scheduler_context_switch64.o
	$(CXX) -m64 -std=c++17 -O2 -Wall -Wextra -Werror -mno-red-zone -mgeneral-regs-only -pthread scheduler_context_migration64_test.cpp $^ -o $(OUT)/scheduler_context_migration64_test
	timeout 90s $(OUT)/scheduler_context_migration64_test

.PHONY: fpu-context64-test
fpu-context64-test: | $(OUT)
	$(CXX) -m64 -std=c++17 -O2 -Wall -Wextra -Werror -mno-red-zone -mgeneral-regs-only fpu_context64_test.cpp -o $(OUT)/fpu_context64_test
	timeout 30s $(OUT)/fpu_context64_test

$(OUT)/scheduler_fpu_switch64.o: ../../kernel/arch/x86/scheduler_fpu_switch64.asm Makefile | $(OUT)
	$(ASM) -f elf64 -Wall -Werror -w-reloc-rel-dword $< -o $@

.PHONY: scheduler-fpu-switch64-test
scheduler-fpu-switch64-test: $(OUT)/scheduler_context_switch64.o $(OUT)/scheduler_fpu_switch64.o
	$(CXX) -m64 -std=c++17 -O2 -Wall -Wextra -Werror -mno-red-zone -mgeneral-regs-only -pthread scheduler_fpu_switch64_test.cpp $^ -o $(OUT)/scheduler_fpu_switch64_test
	timeout 90s $(OUT)/scheduler_fpu_switch64_test

.PHONY: ap-user-idt64-test
ap-user-idt64-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror ap_user_idt64_test.cpp -o $(OUT)/ap_user_idt64_test
	$(OUT)/ap_user_idt64_test

.PHONY: ap-user-return64-test
ap-user-return64-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror ap_user_return64_test.cpp -o $(OUT)/ap_user_return64_test
	$(OUT)/ap_user_return64_test

.PHONY: ap-user-context64-test
ap-user-context64-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror ap_user_context64_test.cpp -o $(OUT)/ap_user_context64_test
	$(OUT)/ap_user_context64_test

.PHONY: smp-timer-contract-test
smp-timer-contract-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror smp_timer_contract_test.cpp -o $(OUT)/smp_timer_contract_test
	$(OUT)/smp_timer_contract_test

.PHONY: ap-preempt-context64-test
ap-preempt-context64-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror ap_preempt_context64_test.cpp -o $(OUT)/ap_preempt_context64_test
	$(OUT)/ap_preempt_context64_test

.PHONY: ap-preempt-idt64-test
ap-preempt-idt64-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror ap_preempt_idt64_test.cpp -o $(OUT)/ap_preempt_idt64_test
	$(OUT)/ap_preempt_idt64_test

.PHONY: ap-fpu-preempt-state64-test
ap-fpu-preempt-state64-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror ap_fpu_preempt_state64_test.cpp -o $(OUT)/ap_fpu_preempt_state64_test
	$(OUT)/ap_fpu_preempt_state64_test

.PHONY: process-fpu64-test
process-fpu64-test: | $(OUT)
	$(CXX) -m64 -std=c++17 -O2 -Wall -Wextra -Werror -mno-red-zone -mgeneral-regs-only process_fpu64_test.cpp -o $(OUT)/process_fpu64_test
	timeout 30s $(OUT)/process_fpu64_test

.PHONY: smp-restricted-program64-test
smp-restricted-program64-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror smp_restricted_program64_test.cpp -o $(OUT)/smp_restricted_program64_test
	timeout 30s $(OUT)/smp_restricted_program64_test

.PHONY: smp-execution-authority-test
smp-execution-authority-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror -pthread smp_execution_authority_test.cpp -o $(OUT)/smp_execution_authority_test
	timeout 60s $(OUT)/smp_execution_authority_test

.PHONY: smp-process-lifetime-test
smp-process-lifetime-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror -pthread smp_process_lifetime_test.cpp -o $(OUT)/smp_process_lifetime_test
	timeout 60s $(OUT)/smp_process_lifetime_test

.PHONY: smp-process-registry-test
smp-process-registry-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror -pthread smp_process_registry_test.cpp -o $(OUT)/smp_process_registry_test
	timeout 60s $(OUT)/smp_process_registry_test

.PHONY: smp-service-request-test
smp-service-request-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror -pthread smp_service_request_test.cpp -o $(OUT)/smp_service_request_test
	timeout 60s $(OUT)/smp_service_request_test

.PHONY: wait-registry-test
wait-registry-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror -pthread wait_registry_test.cpp -o $(OUT)/wait_registry_test
	timeout 60s $(OUT)/wait_registry_test

.PHONY: read-completion-test
read-completion-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror read_completion_test.cpp -o $(OUT)/read_completion_test
	timeout 60s $(OUT)/read_completion_test

.PHONY: cpu-power-capabilities-test acpi-power-capabilities-test storage-completion-irq-policy-test
cpu-power-capabilities-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror cpu_power_capabilities_test.cpp -o $(OUT)/cpu_power_capabilities_test
	$(OUT)/cpu_power_capabilities_test

acpi-power-capabilities-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror acpi_power_capabilities_test.cpp ../../kernel/boot/acpi_tables.cpp -o $(OUT)/acpi_power_capabilities_test
	$(OUT)/acpi_power_capabilities_test

storage-completion-irq-policy-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror storage_completion_irq_policy_test.cpp -o $(OUT)/storage_completion_irq_policy_test
	$(OUT)/storage_completion_irq_policy_test

.PHONY: server-snapshot-test
server-snapshot-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror server_snapshot_test.cpp -o $(OUT)/server_snapshot_test
	$(OUT)/server_snapshot_test

.PHONY: server-client-test
server-client-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror server_client_test.cpp -o $(OUT)/server_client_test
	$(OUT)/server_client_test

.PHONY: listener-authority-test
listener-authority-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror listener_authority_test.cpp -o $(OUT)/listener_authority_test
	$(OUT)/listener_authority_test

.PHONY: http-parser-test
http-parser-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror http_parser_test.cpp -o $(OUT)/http_parser_test
	$(OUT)/http_parser_test

.PHONY: http-response-test
http-response-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror -I../../sdk/include http_response_test.cpp -o $(OUT)/http_response_test
	$(OUT)/http_response_test

.PHONY: http-boot-policy-test
http-boot-policy-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror http_boot_policy_test.cpp -o $(OUT)/http_boot_policy_test
	$(OUT)/http_boot_policy_test

# Phase 7.3 calendar and RTC foundations.
.PHONY: utc-calendar-test rtc-calendar-test rtc-snapshot-test acpi-rtc-capabilities-test
utc-calendar-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror utc_calendar_test.cpp -o $(OUT)/utc_calendar_test
	$(OUT)/utc_calendar_test

rtc-calendar-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror rtc_calendar_test.cpp -o $(OUT)/rtc_calendar_test
	$(OUT)/rtc_calendar_test

rtc-snapshot-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror rtc_snapshot_test.cpp -o $(OUT)/rtc_snapshot_test
	$(OUT)/rtc_snapshot_test

acpi-rtc-capabilities-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror acpi_rtc_capabilities_test.cpp ../../kernel/boot/acpi_tables.cpp -o $(OUT)/acpi_rtc_capabilities_test
	$(OUT)/acpi_rtc_capabilities_test

.PHONY: rtc-access-policy-test
rtc-access-policy-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror rtc_access_policy_test.cpp -o $(OUT)/rtc_access_policy_test
	$(OUT)/rtc_access_policy_test

.PHONY: rtc-reader-test
rtc-reader-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror rtc_reader_test.cpp -o $(OUT)/rtc_reader_test
	$(OUT)/rtc_reader_test

.PHONY: tls-bounded-heap-test
tls-bounded-heap-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror tls_bounded_heap_test.cpp -o $(OUT)/tls_bounded_heap_test
	$(OUT)/tls_bounded_heap_test

.PHONY: update-execution-boot-policy-test
update-execution-boot-policy-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror update_execution_boot_policy_test.cpp -o $(OUT)/update_execution_boot_policy_test
	$(OUT)/update_execution_boot_policy_test

.PHONY: file-open-policy-test
file-open-policy-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror file_open_policy_test.cpp -o $(OUT)/file_open_policy_test
	$(OUT)/file_open_policy_test

.PHONY: file-display-policy-test
file-display-policy-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror file_display_policy_test.cpp -o $(OUT)/file_display_policy_test
	$(OUT)/file_display_policy_test

.PHONY: terminal-scrollback-test
terminal-scrollback-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror terminal_scrollback_test.cpp -o $(OUT)/terminal_scrollback_test
	$(OUT)/terminal_scrollback_test

# Unified application runtime host acceptance. Requires matching Manifest V2
# application payloads; deliberately does not rebuild production applications.
REGISTRY_APPS ?= ../../build/unified-runtime/registry/applications
REGISTRY_HOST_SOURCES := ../../kernel/loader/application_registry.cpp ../../kernel/loader/user_manifest64.cpp ../../kernel/loader/user_elf_loader64.cpp

.PHONY: application-registry-test execution-manager-test unified-application-runtime-test
application-registry-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror application_registry_test.cpp $(REGISTRY_HOST_SOURCES) -o $(OUT)/application_registry_test
	$(OUT)/application_registry_test $(REGISTRY_APPS)/Terminal.xap $(REGISTRY_APPS)/SSHService.xap

execution-manager-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror execution_manager_test.cpp ../../kernel/process/execution_manager.cpp ../../kernel/process/tty.cpp $(REGISTRY_HOST_SOURCES) -o $(OUT)/execution_manager_test
	$(OUT)/execution_manager_test $(REGISTRY_APPS)/Terminal.xap $(REGISTRY_APPS)/SSHService.xap $(STARTUP_PROBE_APP)

unified-application-runtime-test: application-registry-test execution-manager-test

.PHONY: startup-context-test
startup-context-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror startup_context_test.cpp -o $(OUT)/startup_context_test
	$(OUT)/startup_context_test

unified-application-runtime-test: startup-context-test

.PHONY: standard-streams-test
standard-streams-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror standard_streams_test.cpp ../../kernel/process/tty.cpp -o $(OUT)/standard_streams_test
	$(OUT)/standard_streams_test

unified-application-runtime-test: standard-streams-test

STARTUP_PROBE_APP ?= ../../build/unified-runtime/startup/probe/x86_64/StartupProbe.xap

.PHONY: shell-arguments-test
shell-arguments-test: | $(OUT)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Werror shell_arguments_test.cpp -o $(OUT)/shell_arguments_test
	$(OUT)/shell_arguments_test

unified-application-runtime-test: shell-arguments-test
