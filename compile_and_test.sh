#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"
bash compile_verify.sh
root=build/unified-runtime/compile-verification
for app in counter user_probe counter_user color_demo http_service; do
    make -C "apps/$app" ARCH=x86_64 OUT="$(pwd)/$root/applications" all
done
python3 sdk/build/package_iso.py --arch x86_64 --kernel "$root/kernel/kernel.bin" --grub bootloader/grub64.cfg --output "$root/yuanxiangos.iso" "$root/applications/Counter.xap" "$root/applications/UserProbe.xap" "$root/applications/CounterUser.xap" "$root/applications/ColorDemo.xap" "$root/applications/Terminal.xap" "$root/applications/LogViewer.xap" "$root/applications/ShellWorker.xap" "$root/applications/HTTPService.xap"
echo '[PASS] Isolated AMD64 BIOS ISO packaging'
echo "QEMU: qemu-system-x86_64 -cdrom $root/yuanxiangos.iso -m 512M"
