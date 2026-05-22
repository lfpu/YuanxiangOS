#!/bin/bash
# 编译验证脚本 - GraphOS 增强版

echo "================================"
echo "GraphOS 增强版编译验证"
echo "================================"
echo ""

# 进入项目目录
cd /mnt/c/Users/lfpu/Projects/CPPs/GraphOS || exit 1

echo "[1/4] 检查环境..."
if ! command -v gcc &> /dev/null; then
    echo "❌ 错误: 缺少 gcc"
    exit 1
fi
if ! command -v nasm &> /dev/null; then
    echo "❌ 错误: 缺少 nasm"
    exit 1
fi
echo "✅ 环境检查通过"
echo ""

echo "[2/4] 清理旧编译..."
make clean > /dev/null 2>&1
echo "✅ 清理完成"
echo ""

echo "[3/4] 编译内核..."
echo "编译中... (这可能需要 30-60 秒)"
echo ""

if make all 2>&1 | tee compile.log; then
    echo ""
    echo "✅ 编译成功！"
    echo ""
    
    # 检查生成的文件
    if [ -f build/os-image.bin ]; then
        echo "[4/4] 生成 ISO 镜像..."
        if make iso > /dev/null 2>&1; then
            echo "✅ ISO 生成成功！"
            echo ""
            echo "================================"
            echo "✨ 编译完成！"
            echo "================================"
            echo ""
            echo "文件位置:"
            ls -lh build/graphos.iso
            echo ""
            echo "运行测试:"
            echo "  qemu-system-i386 -cdrom build/graphos.iso"
            echo ""
        else
            echo "❌ ISO 生成失败"
            exit 1
        fi
    fi
else
    echo ""
    echo "❌ 编译失败！"
    echo ""
    echo "错误日志:"
    cat compile.log | grep -A 5 "error:"
    exit 1
fi
