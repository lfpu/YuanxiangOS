# YuanxiangOS SDK: native AMD64-only application build rules.
# Caller supplies SDK, APP_NAME and SOURCES; OUT can be overridden.
.DEFAULT_GOAL := all
CXX = g++
LD = ld
OUT ?= build
ARCH ?= x86_64

ifneq ($(ARCH),x86_64)
$(error Unsupported YuanxiangOS architecture: $(ARCH); AMD64 is required)
endif

ifeq ($(origin OUT),command line)
override OUT := $(abspath $(OUT))
else
OUT := $(abspath $(OUT)/x86_64)
endif
TARGET = $(OUT)/$(APP_NAME).xap
OBJECTS = $(addprefix $(OUT)/$(APP_NAME)-,$(SOURCES:.cpp=.o))
SDK_HEADERS = $(wildcard $(SDK)/include/yuanxiangos/*.h)
USER_LINKER := $(SDK)/linker/user_x86_64.ld
CXXFLAGS = -m64 -std=c++17 -O2 -Wall -Wextra -ffreestanding -fno-pic -fno-pie -fno-exceptions -fno-rtti -fno-stack-protector -fno-unwind-tables -fno-asynchronous-unwind-tables -fno-threadsafe-statics -fno-use-cxa-atexit -fno-builtin -nostdlib -ffunction-sections -fdata-sections -I$(SDK)/include -mcmodel=large -mno-red-zone -mgeneral-regs-only
LDFLAGS = -m elf_x86_64 -nostdlib -static --no-undefined --gc-sections --build-id=none -z noexecstack -z max-page-size=4096 -T $(USER_LINKER)

.PHONY: all inspect clean
all: $(TARGET)

$(OUT)/$(APP_NAME)-%.o: %.cpp $(SDK_HEADERS) Makefile $(SDK)/build/user_app.mk
	mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(TARGET): $(OBJECTS) $(USER_LINKER) $(SDK)/build/user_app.mk
	$(LD) $(LDFLAGS) -o $@ $(OBJECTS)

inspect: $(TARGET)
	readelf -h -l -S -W $(TARGET)
ifneq ($(APP_NAME),UserProbe)
	readelf -x .yuanxiangos.manifest $(TARGET)
endif
	nm -u $(TARGET)

clean:
	rm -f $(OBJECTS) $(OBJECTS:.o=.d) $(TARGET)

-include $(OBJECTS:.o=.d)
