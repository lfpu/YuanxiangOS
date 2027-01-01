# Native Windows cross-compilation for the YuanxiangOS AMD64 user ABI.
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

get_filename_component(YUANXIANGOS_SDK_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(YUANXIANGOS_LLVM_BIN "${YUANXIANGOS_SDK_ROOT}/toolchain/bin" CACHE PATH "LLVM executable directory")

if(NOT EXISTS "${YUANXIANGOS_LLVM_BIN}/clang++.exe" OR NOT EXISTS "${YUANXIANGOS_LLVM_BIN}/ld.lld.exe")
    message(FATAL_ERROR "YuanxiangOS LLVM toolchain not found: ${YUANXIANGOS_LLVM_BIN}")
endif()

set(CMAKE_CXX_COMPILER "${YUANXIANGOS_LLVM_BIN}/clang++.exe")
set(CMAKE_CXX_COMPILER_TARGET x86_64-unknown-none-elf)
set(CMAKE_AR "${YUANXIANGOS_LLVM_BIN}/llvm-ar.exe")
set(CMAKE_LINKER "${YUANXIANGOS_LLVM_BIN}/ld.lld.exe")
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES YUANXIANGOS_LLVM_BIN)
set(CMAKE_CXX_FLAGS_INIT "-ffreestanding -fno-pic -fno-pie -fno-exceptions -fno-rtti -fno-stack-protector -fno-unwind-tables -fno-asynchronous-unwind-tables -fno-threadsafe-statics -fno-use-cxa-atexit -fno-builtin -nostdlib -ffunction-sections -fdata-sections -mcmodel=large -mno-red-zone -mgeneral-regs-only")
set(CMAKE_CXX_FLAGS_DEBUG_INIT "-O0 -g")
set(CMAKE_CXX_FLAGS_RELEASE_INIT "-O2 -DNDEBUG")

# Invoke the ELF linker directly; do not inherit host CRT or library settings.
set(CMAKE_CXX_LINK_EXECUTABLE "<CMAKE_LINKER> -m elf_x86_64 -nostdlib -static --no-undefined --gc-sections --build-id=none -z noexecstack -z max-page-size=4096 <LINK_FLAGS> -o <TARGET> <OBJECTS> <LINK_LIBRARIES>")
set(CMAKE_FIND_ROOT_PATH "${YUANXIANGOS_SDK_ROOT}/sysroot")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
