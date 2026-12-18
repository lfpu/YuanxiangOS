# GraphOS SDK: standalone i686 GUI application build rules.
# Caller supplies SDK, APP_NAME and SOURCES; OUT can be overridden.
.DEFAULT_GOAL := all
CXX = g++
LD = ld
OUT ?= build
TARGET = $(OUT)/$(APP_NAME).gapp
OBJECTS = $(addprefix $(OUT)/$(APP_NAME)-,$(SOURCES:.cpp=.o))
SDK_HEADERS = $(wildcard $(SDK)/include/graphos/*.h)
CXXFLAGS = -m32 -std=c++17 -O2 -Wall -Wextra -ffreestanding -fno-pic -fno-pie -fno-exceptions -fno-rtti -fno-stack-protector -fno-unwind-tables -fno-asynchronous-unwind-tables -fno-threadsafe-statics -fno-use-cxa-atexit -fno-builtin -nostdlib -march=i686 -msoft-float -mno-sse -mno-sse2 -mno-mmx -ffunction-sections -fdata-sections -I$(SDK)/include
LDFLAGS = -m elf_i386 -nostdlib -static --no-undefined --gc-sections --build-id=none -z noexecstack -z max-page-size=4096 -T $(SDK)/linker/user_i386.ld

.PHONY: all inspect clean
all: $(TARGET)

$(OUT)/$(APP_NAME)-%.o: %.cpp $(SDK_HEADERS) Makefile $(SDK)/build/user_app.mk
	mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(TARGET): $(OBJECTS) $(SDK)/linker/user_i386.ld $(SDK)/build/user_app.mk
	$(LD) $(LDFLAGS) -o $@ $(OBJECTS)

inspect: $(TARGET)
	readelf -h -l -S -W $(TARGET)
	readelf -x .graphos.manifest $(TARGET)
	nm -u $(TARGET)

clean:
	rm -f $(OBJECTS) $(OBJECTS:.o=.d) $(TARGET)

-include $(OBJECTS:.o=.d)
