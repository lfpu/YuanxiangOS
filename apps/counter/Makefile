CXX = g++
LD = ld
READELF = readelf
SDK = ../../sdk/include
OUT = ../../build/applications
TARGET = $(OUT)/Counter.gapp
OBJECT = $(OUT)/counter.o

CXXFLAGS = -m32 -std=c++17 -O2 -Wall -Wextra -ffreestanding -fPIC \
           -fvisibility=hidden -fno-exceptions -fno-rtti -fno-stack-protector \
           -fno-unwind-tables -fno-asynchronous-unwind-tables \
           -fno-threadsafe-statics -fno-use-cxa-atexit -fno-builtin \
           -nostdlib -march=i686 -msoft-float -mno-sse -mno-sse2 -mno-mmx -I$(SDK)

LDFLAGS = -m elf_i386 -shared -Bsymbolic --no-undefined \
          -z noexecstack -z separate-code -z max-page-size=4096 \
          --hash-style=sysv --build-id=none -e graphos_module_query

ARCH ?= i386
ifeq ($(ARCH),x86_64)
OUT := $(OUT)/x86_64
CXXFLAGS := $(filter-out -m32 -march=i686 -msoft-float -mno-sse -mno-sse2 -mno-mmx,$(CXXFLAGS)) -m64 -mno-red-zone -mgeneral-regs-only
LDFLAGS := $(subst elf_i386,elf_x86_64,$(LDFLAGS))
else ifneq ($(ARCH),i386)
$(error Unsupported GraphOS architecture: $(ARCH))
endif

.PHONY: all inspect

all: $(TARGET)

$(OBJECT): counter.cpp counter.h $(wildcard $(SDK)/graphos/*.h)
	mkdir -p $(OUT)
	$(CXX) $(CXXFLAGS) -c counter.cpp -o $(OBJECT)

$(TARGET): $(OBJECT) Makefile
	$(LD) $(LDFLAGS) -o $(TARGET) $(OBJECT)

inspect: $(TARGET)
	$(READELF) -h -l -d -r -W $(TARGET)
	nm -u $(TARGET)
