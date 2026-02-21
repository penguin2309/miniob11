#!/bin/bash

# 设置颜色输出
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BROWN='\033[0;33m'     # 橙色/棕色
BLUE='\033[0;34m'
PURPLE='\033[0;35m'    # 紫色
CYAN='\033[0;36m'      # 青色
BOLD='\033[1m'
NC='\033[0m' # No Color

# 目标目录
TARGET_DIR=~/miniob

# 保存起始目录
START_DIR=$(pwd)

# 打印带颜色的信息
print_info() {
    echo -e "${BOLD}${GREEN}[INFO] $1${NC}"
}

print_warn() {
    echo -e "${BOLD}${YELLOW}[WARN] $1${NC}"
}

print_error() {
    echo -e "${BOLD}${RED}[ERROR] $1${NC}"
}

# 步骤0: 确认当前目录是否正确
print_info "检查当前目录..."
if [ "$START_DIR" != "$TARGET_DIR" ]; then
    print_warn "当前目录不是 $TARGET_DIR"
    print_info "尝试切换到目标目录..."
    cd "$TARGET_DIR" || {
        print_error "无法切换到目录 $TARGET_DIR"
        exit 1
    }
    print_info "已切换到 $TARGET_DIR"
else
    print_info "已经在正确的目录 $TARGET_DIR 中"
fi

# 步骤1: 执行编译脚本
print_info "开始执行 build.sh..."
if [ ! -f "build.sh" ]; then
    print_error "在当前目录下找不到 build.sh 文件！"
    exit 1
fi

# 执行build.sh并捕获输出
print_info "正在编译..."
bash build.sh debug -DWITH_UNIT_TESTS=OFF --make -j4

# 检查编译是否成功
if [ $? -ne 0 ]; then
    print_error "编译失败！"
    exit 1
fi

print_info "编译成功！"

# 步骤2: 进入build_debug目录并运行程序
if [ ! -d "build_debug" ]; then
    print_error "找不到 build_debug 目录！编译可能没有生成该目录。"
    exit 1
fi

print_info "进入 build_debug 目录..."
cd build_debug || {
    print_error "无法进入 build_debug 目录"
    exit 1
}

# 检查可执行文件是否存在
if [ ! -f "./bin/observer" ]; then
    print_error "找不到可执行文件 ./bin/observer"
    # 尝试返回原目录
    cd "$START_DIR"
    exit 1
fi

# 检查配置文件是否存在
if [ ! -f "../etc/observer.ini" ]; then
    print_warn "配置文件 ../etc/observer.ini 不存在，将尝试直接运行"
fi

# 运行程序
print_info "启动 observer 程序..."
print_info "执行命令: ./bin/observer -f ../etc/observer.ini -P cli"
echo -e "${BLUE}========================================${NC}"
print_info "observer 命令行已启动"
print_info "你可以输入 SQL 语句进行查询"
print_info "输入 'exit' 退出程序"
echo -e "${BLUE}========================================${NC}"
echo ""

./bin/observer -f ../etc/observer.ini -P cli

# 保存程序退出状态
EXIT_CODE=$?

# 程序退出后的处理
echo ""
echo -e "${BROWN}========================================${NC}"
if [ $EXIT_CODE -eq 0 ]; then
    print_info "observer 程序正常退出"
else
    print_warn "observer 程序退出，退出码: $EXIT_CODE"
fi
echo -e "${BROWN}========================================${NC}"
exit $EXIT_CODE