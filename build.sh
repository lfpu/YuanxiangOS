#!/usr/bin/env bash
# YuanxiangOS native AMD64 build entry point for Linux and WSL.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"

action=${1:-all}
if (($#)); then shift; fi

case "$action" in
    all|all64)
        exec make -f Makefile.x86_64 "$@" all apps
        ;;
    iso|grubiso|hybrid-iso)
        exec make -f Makefile.x86_64 "$@" hybrid-iso
        ;;
    inspect|info)
        exec make -f Makefile.x86_64 "$@" inspect
        ;;
    clean)
        echo 'Global cleanup is disabled to protect deployment artifacts.' >&2
        exit 1
        ;;
    help|-h|--help)
        printf '%s\n' 'YuanxiangOS AMD64 build system' 'Usage: ./build.sh [all|all64|iso|grubiso|hybrid-iso|inspect|help] [make options]' 'Example: ./build.sh all -j4' 'Hybrid ISO: build/x86_64/yuanxiangos-hybrid.iso' 'BIOS, x64 UEFI and IA32 UEFI bootstrap remain supported.'
        ;;
    *)
        echo "Unsupported build action: $action" >&2
        exit 1
        ;;
esac
