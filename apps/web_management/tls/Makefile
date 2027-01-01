.DEFAULT_GOAL := all
ROOT := ../../..
VENDOR := $(ROOT)/build/vendor/wolfssl-5.9.6
OUT := $(ROOT)/build/phase73-tls/objects
CC := gcc
CXX := g++

# Isolated feasibility build only. No production packaging target.
COMMON := -m64 -O2 -ffreestanding -fno-builtin -fno-pie -fno-pic -mno-red-zone -mgeneral-regs-only -mcmodel=large -fno-stack-protector -ffunction-sections -fdata-sections -fstack-usage
PLATFORM := -U__unix__ -U__unix -Uunix -U__linux__ -U__linux -Ulinux
CFLAGS := $(COMMON) $(PLATFORM) -std=c11 -DWOLFSSL_USER_SETTINGS -I. -I$(VENDOR) -Werror=implicit-function-declaration
CXXFLAGS := $(COMMON) $(PLATFORM) -std=c++17 -Wall -Wextra -Werror -fno-exceptions -fno-rtti -fno-threadsafe-statics -fno-use-cxa-atexit -I$(ROOT)/sdk/include

CRYPTO := sha256 random memory aes hmac wc_port ecc asn coding sp_int sp_c32 hash wolfmath kdf wc_encrypt pwdbased
OBJECTS := $(addprefix $(OUT)/,$(addsuffix .o,$(CRYPTO)))
OBJECTS += $(OUT)/yuanxiangos_random.o $(OUT)/allocator.o $(OUT)/runtime.o $(OUT)/string_runtime.o $(OUT)/time_runtime.o

# Incremental TLS protocol compilation, separate from crypto objects.
PROTOCOL := ssl internal tls tls13 wolfio keys
PROTOCOL_OBJECTS := $(addprefix $(OUT)/protocol-,$(addsuffix .o,$(PROTOCOL)))

.PHONY: protocol
protocol: $(PROTOCOL_OBJECTS)

$(OUT)/protocol-%.o: $(VENDOR)/src/%.c user_settings.h Makefile
	mkdir -p $(OUT)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

.PHONY: all
all: $(OBJECTS)

$(OUT)/%.o: $(VENDOR)/wolfcrypt/src/%.c user_settings.h Makefile
	mkdir -p $(OUT)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(OUT)/yuanxiangos_random.o: random.cpp user_settings.h Makefile
	mkdir -p $(OUT)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(OUT)/allocator.o: allocator.cpp bounded_heap.h Makefile
	mkdir -p $(OUT)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(OUT)/runtime.o: ../../ssh_service/crypto/runtime.c Makefile
	mkdir -p $(OUT)
	$(CC) $(COMMON) $(PLATFORM) -std=c11 -MMD -MP -c $< -o $@

$(OUT)/string_runtime.o: string_runtime.c Makefile
	mkdir -p $(OUT)
	$(CC) $(COMMON) $(PLATFORM) -std=c11 -Wall -Wextra -Werror -MMD -MP -c $< -o $@

$(OUT)/time_runtime.o: time_runtime.c user_settings.h Makefile
	mkdir -p $(OUT)
	$(CC) $(CFLAGS) -D_DEFAULT_SOURCE -Wall -Wextra -Werror -MMD -MP -c $< -o $@

-include $(OBJECTS:.o=.d) $(PROTOCOL_OBJECTS:.o=.d)

# Reproducible isolated Ring3 probe build. Explicit object inventory only.
WORK := $(ROOT)/build/phase73-tls
LD := ld
NM := nm
USER_LINKER := $(ROOT)/sdk/linker/user_x86_64.ld
PROBE_FLAGS := $(CXXFLAGS) -DWOLFSSL_USER_SETTINGS -I. -I$(VENDOR) -fno-unwind-tables -fno-asynchronous-unwind-tables

.PHONY: combined probe
combined: $(WORK)/combined.o
probe: $(WORK)/TLSProbe.xap

$(WORK)/combined.o: $(OBJECTS) $(PROTOCOL_OBJECTS) Makefile
	$(LD) -r -o $@ $(OBJECTS) $(PROTOCOL_OBJECTS)
	@test -z "$$($(NM) -u $@)" || { $(NM) -u $@; rm -f $@; exit 1; }

$(WORK)/probe.o: probe.cpp user_settings.h Makefile $(wildcard $(ROOT)/sdk/include/yuanxiangos/*.h)
	mkdir -p $(WORK)
	$(CXX) $(PROBE_FLAGS) -MMD -MP -c $< -o $@

$(WORK)/TLSProbe.xap: $(WORK)/probe.o $(WORK)/combined.o $(USER_LINKER) Makefile
	$(LD) -m elf_x86_64 -nostdlib -static --no-undefined --gc-sections --build-id=none -z noexecstack -z max-page-size=4096 -T $(USER_LINKER) -o $@ $(WORK)/probe.o $(WORK)/combined.o
	@test -z "$$($(NM) -u $@)" || { $(NM) -u $@; rm -f $@; exit 1; }

-include $(WORK)/probe.d

# Isolated WebManagement network acceptance application.
# Never included in the normal application inventory.
WEB_WORK := $(ROOT)/build/phase73-web-fixture
WEB_FLAGS := $(PROBE_FLAGS) -DYUANXIANGOS_WEB_MANAGEMENT_FIXTURE=1 -Wall -Wextra -Werror
WEB_LOCAL := service service_time_fixture server_context certificate_validity connection connection_driver request_driver
WEB_COMMON := credential request_parser request_dispatch response status_json
WEB_OBJECTS := $(addprefix $(WEB_WORK)/objects/,$(addsuffix .o,$(WEB_LOCAL)))
WEB_OBJECTS += $(addprefix $(WEB_WORK)/objects/web-,$(addsuffix .o,$(WEB_COMMON)))
WEB_OBJECTS += $(WEB_WORK)/objects/time_runtime.o
WEB_LIBRARY := $(filter-out $(OUT)/time_runtime.o,$(OBJECTS)) $(PROTOCOL_OBJECTS)

.PHONY: web-fixture
web-fixture: $(WEB_WORK)/WebManagement.xap

$(WEB_WORK)/objects/%.o: %.cpp Makefile
	mkdir -p $(@D)
	$(CXX) $(WEB_FLAGS) -MMD -MP -c $< -o $@

$(WEB_WORK)/objects/web-%.o: ../%.cpp Makefile
	mkdir -p $(@D)
	$(CXX) $(WEB_FLAGS) -MMD -MP -c $< -o $@

$(WEB_WORK)/objects/time_runtime.o: time_runtime.c user_settings.h Makefile
	mkdir -p $(@D)
	$(CC) $(CFLAGS) -D_DEFAULT_SOURCE -DYUANXIANGOS_WEB_MANAGEMENT_FIXTURE=1 -Wall -Wextra -Werror -MMD -MP -c $< -o $@

$(WEB_WORK)/WebManagement.xap: $(WEB_OBJECTS) $(WEB_LIBRARY) $(USER_LINKER) Makefile
	$(LD) -m elf_x86_64 -nostdlib -static --no-undefined --gc-sections --build-id=none -z noexecstack -z max-page-size=4096 -T $(USER_LINKER) -o $@ $(WEB_OBJECTS) $(WEB_LIBRARY)
	@test -z "$$($(NM) -u $@)" || { $(NM) -u $@; exit 1; }

-include $(WEB_OBJECTS:.o=.d)
