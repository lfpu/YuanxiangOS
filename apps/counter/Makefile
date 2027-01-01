CXX = g++
LD = ld
READELF = readelf
SDK = ../../sdk/include
OUT = ../../build/applications
TARGET = $(OUT)/Counter.xap
OBJECT = $(OUT)/counter.o

ARCH ?= x86_64
ifneq ($(ARCH),x86_64)
$(error Unsupported YuanxiangOS architecture: $(ARCH); AMD64 is required)
endif

OUT := $(OUT)/x86_64
CXXFLAGS = -m64 -std=c++17 -O2 -Wall -Wextra -ffreestanding -fPIC \
    -fvisibility=hidden -fno-exceptions -fno-rtti -fno-stack-protector \
    -fno-unwind-tables -fno-asynchronous-unwind-tables \
    -fno-threadsafe-statics -fno-use-cxa-atexit -fno-builtin \
    -nostdlib -I$(SDK) -mno-red-zone -mgeneral-regs-only

LDFLAGS = -m elf_x86_64 -shared -Bsymbolic --no-undefined \
    -z noexecstack -z separate-code -z max-page-size=4096 \
    --hash-style=sysv --build-id=none -e yuanxiangos_module_query

.PHONY: all inspect

all: $(TARGET)

$(OBJECT): counter.cpp counter.h $(wildcard $(SDK)/yuanxiangos/*.h)
	mkdir -p $(OUT)
	$(CXX) $(CXXFLAGS) -c counter.cpp -o $(OBJECT)

$(TARGET): $(OBJECT) Makefile
	$(LD) $(LDFLAGS) -o $(TARGET) $(OBJECT)

inspect: $(TARGET)
	$(READELF) -h -l -d -r -W $(TARGET)
	nm -u $(TARGET)
