#!/bin/bash
# GraphOS 编译脚本 for Linux/macOS
# 提供便捷的编译和打包命令

set -e

# 颜色输出
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m' # No Color

# 项目信息
PROJECT_NAME="GraphOS"
PROJECT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$PROJECT_DIR/build"

# 函数：打印信息
print_info() {
    echo -e "${BLUE}[INFO]${NC} $1"
}

print_success() {
    echo -e "${GREEN}[✓]${NC} $1"
}

print_error() {
    echo -e "${RED}[✗]${NC} $1"
}

print_warn() {
    echo -e "${YELLOW}[!]${NC} $1"
}

# 函数：显示帮助
show_help() {
    cat << EOF
${GREEN}${PROJECT_NAME} 编译脚本${NC}

用法: ./build.sh [命令] [选项]

命令:
  all       - 编译所有文件（默认）
  run       - 编译并运行 QEMU (软盘模式)
  iso       - 生成 ISO 光盘镜像
  run-iso   - 生成并运行 ISO 版本
  clean     - 清除编译产物
  info      - 显示编译信息
  help      - 显示此帮助信息

选项:
  -j N      - 使用 N 个并发编译 (例如: -j4)
  -v        - 显示详细编译输出
  -d        - 添加调试符号

示例:
  ./build.sh all          # 编译所有
  ./build.sh run -j4      # 使用4个并发编译并运行
  ./build.sh iso -v       # 显示详细输出并生成 ISO
  ./build.sh clean        # 清理

EOF
}

# 函数：检查依赖
check_dependencies() {
    print_info "检查依赖工具..."
    
    local missing=0
    
    # 检查必需工具
    local required_tools=("nasm" "gcc" "g++" "ld" "make")
    for tool in "${required_tools[@]}"; do
        if ! command -v "$tool" &> /dev/null; then
            print_error "缺少工具: $tool"
            missing=$((missing + 1))
        else
            local version
            case $tool in
                nasm)
                    version=$(nasm -version 2>&1 | head -n1)
                    ;;
                gcc)
                    version=$(gcc --version 2>&1 | head -n1)
                    ;;
                g++)
                    version=$(g++ --version 2>&1 | head -n1)
                    ;;
                *)
                    version="installed"
                    ;;
            esac
            echo "  ✓ $tool: $version"
        fi
    done
    
    # 检查可选工具
    local optional_tools=("qemu-system-i386" "xorriso" "mkisofs")
    for tool in "${optional_tools[@]}"; do
        if command -v "$tool" &> /dev/null; then
            echo "  ✓ $tool: optional, 已安装"
        else
            print_warn "$tool 未安装 (可选)"
        fi
    done
    
    if [ $missing -gt 0 ]; then
        print_error "缺少 $missing 个必需工具"
        echo ""
        echo "安装缺失工具:"
        echo "  Ubuntu/Debian: sudo apt-get install build-essential nasm gcc-multilib g++-multilib"
        echo "  Fedora: sudo dnf install gcc gcc-c++ nasm glibc-devel.i686"
        echo "  macOS: brew install nasm"
        return 1
    fi
    
    print_success "所有依赖工具已检查"
}

# 函数：编译
do_build() {
    local make_flags="${MAKE_FLAGS:-}"
    
    if [ "$VERBOSE" = "1" ]; then
        make_flags="$make_flags VERBOSE=1"
    fi
    
    print_info "编译 ${PROJECT_NAME}..."
    
    if ! make $make_flags all; then
        print_error "编译失败"
        return 1
    fi
    
    print_success "编译成功！"
    
    # 显示输出文件信息
    if [ -d "$BUILD_DIR" ]; then
        echo ""
        print_info "输出文件:"
        ls -lh "$BUILD_DIR"/*.bin 2>/dev/null || true
    fi
}

# 函数：运行
do_run() {
    do_build || return 1
    
    print_info "启动 QEMU (软盘模式)..."
    echo ""
    echo "提示: 按 ESC 键关闭系统"
    echo ""
    
    make run
}

# 函数：生成 ISO
do_iso() {
    do_build || return 1
    
    print_info "生成 ISO 镜像..."
    
    if ! make iso; then
        print_error "ISO 生成失败"
        return 1
    fi
    
    if [ -f "$BUILD_DIR/graphos.iso" ]; then
        local iso_size
        iso_size=$(du -h "$BUILD_DIR/graphos.iso" | cut -f1)
        print_success "ISO 生成成功: build/graphos.iso ($iso_size)"
    fi
}

# 函数：运行 ISO
do_run_iso() {
    do_iso || return 1
    
    print_info "启动 QEMU (ISO 模式)..."
    echo ""
    
    make run-iso
}

# 函数：清理
do_clean() {
    print_info "清理编译产物..."
    
    make clean
    
    print_success "清理完成"
}

# 函数：显示编译信息
do_info() {
    make info
}

# 主函数
main() {
    # 获取命令
    local command="${1:-all}"
    shift || true
    
    # 解析选项
    VERBOSE=0
    MAKE_FLAGS=""
    
    while [[ $# -gt 0 ]]; do
        case "$1" in
            -j*)
                MAKE_FLAGS="$MAKE_FLAGS -j${1#-j}"
                shift
                ;;
            -v|--verbose)
                VERBOSE=1
                shift
                ;;
            -d|--debug)
                MAKE_FLAGS="$MAKE_FLAGS DEBUG=1"
                shift
                ;;
            *)
                print_error "未知选项: $1"
                return 1
                ;;
        esac
    done
    
    # 显示欢迎信息
    echo -e "${GREEN}╔════════════════════════════════════════╗${NC}"
    echo -e "${GREEN}║  ${PROJECT_NAME} 编译系统${NC}"
    echo -e "${GREEN}╚════════════════════════════════════════╝${NC}"
    echo ""
    
    # 进入项目目录
    cd "$PROJECT_DIR"
    
    # 执行命令
    case "$command" in
        all)
            check_dependencies || exit 1
            do_build
            ;;
        run)
            check_dependencies || exit 1
            do_run
            ;;
        iso)
            check_dependencies || exit 1
            do_iso
            ;;
        run-iso)
            check_dependencies || exit 1
            do_run_iso
            ;;
        clean)
            do_clean
            ;;
        info)
            do_info
            ;;
        help)
            show_help
            ;;
        *)
            print_error "未知命令: $command"
            echo ""
            show_help
            exit 1
            ;;
    esac
    
    local exit_code=$?
    echo ""
    
    if [ $exit_code -eq 0 ]; then
        print_success "操作完成"
    else
        print_error "操作失败 (代码: $exit_code)"
    fi
    
    exit $exit_code
}

# 运行主函数
main "$@"
