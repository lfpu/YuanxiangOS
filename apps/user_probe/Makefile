CXX = g++
LD = ld
SDK = ../../sdk
OUT = ../../build/applications
TARGET = $(OUT)/UserProbe.gapp
OBJECT = $(OUT)/user_probe.o

CXXFLAGS = -m32 -std=c++17 -O2 -Wall -Wextra -ffreestanding -fno-pic -fno-pie -fno-exceptions -fno-rtti -fno-stack-protector -fno-unwind-tables -fno-asynchronous-unwind-tables -fno-threadsafe-statics -fno-use-cxa-atexit -fno-builtin -nostdlib -march=i686 -msoft-float -mno-sse -mno-sse2 -mno-mmx -I$(SDK)/include
LDFLAGS = -m elf_i386 -nostdlib -static --no-undefined --build-id=none -z noexecstack -z max-page-size=4096 -T $(SDK)/linker/user_i386.ld

.PHONY: all inspect
all: $(TARGET)

$(OBJECT): probe.cpp Makefile $(SDK)/include/graphos/syscall.h
	mkdir -p $(OUT)
	$(CXX) $(CXXFLAGS) -c probe.cpp -o $(OBJECT)

$(TARGET): $(OBJECT) $(SDK)/linker/user_i386.ld Makefile
	$(LD) $(LDFLAGS) -o $(TARGET) $(OBJECT)

inspect: $(TARGET)
	readelf -h -l -S -W $(TARGET)
	nm -u $(TARGET)
