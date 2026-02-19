#!/bin/bash

# 设置颜色输出
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m' # No Color

# 基础目录
BASE_DIR=/home/o2309/miniob
TEST_DIR=$BASE_DIR/test/case
TEST_FILES_DIR=$TEST_DIR/test

# 打印带颜色的信息
print_info() {
    echo -e "${GREEN}[INFO]${NC} $1"
}

print_warn() {
    echo -e "${YELLOW}[WARN]${NC} $1"
}

print_error() {
    echo -e "${RED}[ERROR]${NC} $1"
}

print_step() {
    echo -e "${BLUE}[STEP]${NC} $1"
}

# 清屏
clear

# 步骤1: 进入测试目录
print_step "进入测试目录..."
if [ ! -d "$TEST_DIR" ]; then
    print_error "测试目录 $TEST_DIR 不存在！"
    exit 1
fi

cd "$TEST_DIR" || {
    print_error "无法进入目录 $TEST_DIR"
    exit 1
}
print_info "当前目录: $(pwd)"

# 步骤2: 显示所有测试文件
echo ""
print_step "扫描测试文件..."
echo "========================================"

# 检查测试文件目录是否存在
if [ ! -d "$TEST_FILES_DIR" ]; then
    print_error "测试文件目录 $TEST_FILES_DIR 不存在！"
    exit 1
fi

# 获取所有.test文件
mapfile -t TEST_FILES < <(find "$TEST_FILES_DIR" -maxdepth 1 -name "*.test" -type f | sort)

if [ ${#TEST_FILES[@]} -eq 0 ]; then
    print_error "在 $TEST_FILES_DIR 中没有找到任何 .test 文件！"
    exit 1
fi

# 显示测试文件列表
print_info "找到 ${#TEST_FILES[@]} 个测试文件："
for i in "${!TEST_FILES[@]}"; do
    # 提取文件名（不带路径）
    filename=$(basename "${TEST_FILES[$i]}")
    echo "  $((i+1)). $filename"
done
echo "========================================"

# 步骤3: 输入匹配并选择测试文件
while true; do
    echo ""
    print_step "请输入测试文件名的匹配关键词或文件编号（例如输入 'update' 或数字 '1'）："
    read -p "关键词/编号: " keyword

    # 去除首尾空格
    keyword=$(echo "$keyword" | xargs)

    if [ -z "$keyword" ]; then
        print_warn "输入不能为空，请重新输入"
        continue
    fi

    # 检查输入是否为数字（编号选择）
    if [[ "$keyword" =~ ^[0-9]+$ ]]; then
        # 是数字，检查是否在有效范围内
        if [ "$keyword" -ge 1 ] && [ "$keyword" -le ${#TEST_FILES[@]} ]; then
            # 数字有效，直接选择对应文件
            index=$((keyword - 1))
            selected_file="${TEST_FILES[$index]}"
            selected_filename=$(basename "$selected_file")
            print_info "通过编号选择文件: $selected_filename"
            break
        else
            print_warn "编号 $keyword 超出范围（1-${#TEST_FILES[@]}），请重新输入"
            continue
        fi
    fi

    # 不是数字，按原有逻辑进行字符串匹配
    # 查找匹配的文件
    matched_files=()
    matched_filenames=()
    
    for file in "${TEST_FILES[@]}"; do
        filename=$(basename "$file")
        # 使用通配符匹配（不区分大小写）
        if [[ "${filename,,}" == *"${keyword,,}"* ]]; then
            matched_files+=("$file")
            matched_filenames+=("$filename")
        fi
    done

    match_count=${#matched_files[@]}

    if [ $match_count -eq 0 ]; then
        print_warn "没有找到包含 '$keyword' 的测试文件，请重新输入"
        continue
    elif [ $match_count -eq 1 ]; then
        selected_file="${matched_files[0]}"
        selected_filename="${matched_filenames[0]}"
        print_info "找到 1 个匹配的文件: $selected_filename"
        break
    else
        print_warn "找到 $match_count 个匹配的文件："
        for i in "${!matched_filenames[@]}"; do
            echo "  $((i+1)). ${matched_filenames[$i]}"
        done
        echo ""
        print_info "请输入更精确的关键词重新匹配"
        # 继续循环，让用户重新输入
    fi
done

# 步骤4: 确认选择的测试文件
echo ""
print_info "已选择测试文件: $selected_filename"
echo "========================================"

# 步骤5: 执行测试
print_step "执行测试..."
echo ""

# 构建并显示命令
TEST_CMD="python3 miniob_test.py --test-cases=${selected_filename%.test} --report-only"
print_info "执行命令: $TEST_CMD"
echo "----------------------------------------"

# 检查miniob_test.py是否存在
if [ ! -f "miniob_test.py" ]; then
    print_warn "在当前目录找不到 miniob_test.py"
    # 尝试在上级目录查找
    if [ -f "$BASE_DIR/test/miniob_test.py" ]; then
        print_info "在 $BASE_DIR/test/ 找到 miniob_test.py"
        TEST_CMD="python3 $BASE_DIR/test/miniob_test.py --test-cases=$selected_filename --report-only"
    elif [ -f "$BASE_DIR/miniob_test.py" ]; then
        print_info "在 $BASE_DIR/ 找到 miniob_test.py"
        TEST_CMD="python3 $BASE_DIR/miniob_test.py --test-cases=$selected_filename --report-only"
    else
        print_error "找不到 miniob_test.py 文件！"
        exit 1
    fi
fi

# 执行测试命令
eval $TEST_CMD

# 保存退出状态
EXIT_CODE=$?

# 步骤6: 测试完成后的处理
echo ""
echo "========================================"
if [ $EXIT_CODE -eq 0 ]; then
    print_info "测试执行成功！"
else
    print_warn "测试执行失败，退出码: $EXIT_CODE"
fi

exit $EXIT_CODE