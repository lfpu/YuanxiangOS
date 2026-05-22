#!/bin/bash
# GraphOS 编译和测试脚本

cd /mnt/c/Users/lfpu/Projects/CPPs/GraphOS

echo "=================================="
echo "GraphOS 编译和测试 - 升强版本"
echo "=================================="
echo ""

# 清理旧编译
echo "[1/3] 清理旧编译产物..."
make clean 2>&1 | tail -5
echo ""

# 编译
echo "[2/3] 编译内核 (使用 VGA 增强和 macOS 风格 GUI)..."
make all 2>&1 | tail -20
if [ $? -ne 0 ]; then
    echo ""
    echo "❌ 编译失败！请检查错误信息"
    exit 1
fi
echo ""
echo "✅ 编译成功"
echo ""

# 生成 ISO
echo "[3/3] 生成 GRUB ISO (支持多分辨率)..."
make iso 2>&1 | tail -10
if [ $? -ne 0 ]; then
    echo ""
    echo "❌ ISO 生成失败！"
    exit 1
fi
echo ""

echo "=================================="
echo "✅ 编译完成！"
echo "=================================="
echo ""
echo "ISO 文件位置: build/graphos.iso"
echo ""
echo "运行方式:"
echo "  - QEMU:     qemu-system-i386 -cdrom build/graphos.iso -m 512M"
echo "  - QEMU GUI: qemu-system-i386 -cdrom build/graphos.iso -m 512M -display gtk"
echo "  - WSL:      VirtualBox 软盘模式"
echo ""
echo "新功能:"
echo "  ✓ 支持多分辨率 (640x480, 800x600, 1024x768)"
echo "  ✓ 圆角窗口和投影效果"
echo "  ✓ macOS 风格圆形控制按钮 (红/黄/绿)"
echo "  ✓ Finder 风格圆形图标"
echo "  ✓ 现代化调色板和渐变效果"
echo ""
