#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"
root=build/unified-runtime/compile-verification
make -f Makefile.x86_64 -j4 OUT="$root/kernel" TRUSTED_APPS_OUT="$root/applications" LWIP_EXPERIMENTAL=1 all
python3 sdk/build/verify_elf64.py "$root/kernel/kernel.bin"
grub-file --is-x86-multiboot2 "$root/kernel/kernel.bin"
echo '[PASS] Isolated AMD64 compilation and Multiboot2 verification'
