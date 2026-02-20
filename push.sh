#!/bin/bash

# 颜色定义
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
PURPLE='\033[0;35m'
CYAN='\033[0;36m'
NC='\033[0m' # No Color

# 打印带颜色的函数
print_info() {
    echo -e "${BLUE}[INFO]${NC} $1"
}

print_success() {
    echo -e "${GREEN}[SUCCESS]${NC} $1"
}

print_warning() {
    echo -e "${YELLOW}[WARNING]${NC} $1"
}

print_error() {
    echo -e "${RED}[ERROR]${NC} $1"
}

print_cmd() {
    echo -e "${PURPLE}[EXEC]${NC} $1"
}

set -e

echo -e "${CYAN}════════════════════════════════════════${NC}"
echo -e "${CYAN}        Git 自动提交推送脚本${NC}"
echo -e "${CYAN}════════════════════════════════════════${NC}"

# 1. 显示当前状态
print_info "当前 Git 状态："
git status

# 检查是否有变更
if git diff --quiet && git diff --cached --quiet && git ls-files --others --exclude-standard --error-unmatch . >/dev/null 2>&1; then
    print_warning "没有检测到任何变更"
    read -p "是否仍要继续？(y/n) " -n 1 -r
    echo
    if [[ ! $REPLY =~ ^[Yy]$ ]]; then
        print_info "已取消"
        exit 0
    fi
fi

echo

# 2. 获取所有修改的文件列表（包括未跟踪的文件）
print_info "获取修改的文件列表..."

# 获取已修改但未暂存的文件
modified_files=$(git ls-files --modified)
# 获取未跟踪的文件
untracked_files=$(git ls-files --others --exclude-standard)
# 获取已删除的文件
deleted_files=$(git ls-files --deleted)

# 合并所有有变动的文件
all_changed_files=()
file_status=()

# 处理已修改的文件
if [ -n "$modified_files" ]; then
    while IFS= read -r file; do
        all_changed_files+=("$file")
        file_status+=("modified")
    done <<< "$modified_files"
fi

# 处理未跟踪的文件
if [ -n "$untracked_files" ]; then
    while IFS= read -r file; do
        all_changed_files+=("$file")
        file_status+=("untracked")
    done <<< "$untracked_files"
fi

# 处理已删除的文件
if [ -n "$deleted_files" ]; then
    while IFS= read -r file; do
        all_changed_files+=("$file")
        file_status+=("deleted")
    done <<< "$deleted_files"
fi

# 显示文件列表
if [ ${#all_changed_files[@]} -eq 0 ]; then
    print_warning "没有找到任何变动的文件"
else
    echo -e "${YELLOW}变动的文件列表：${NC}"
    for i in "${!all_changed_files[@]}"; do
        case "${file_status[$i]}" in
            "modified")
                echo -e "  ${GREEN}[$((i+1))]${NC} ${all_changed_files[$i]} ${CYAN}(已修改)${NC}"
                ;;
            "untracked")
                echo -e "  ${GREEN}[$((i+1))]${NC} ${all_changed_files[$i]} ${YELLOW}(未跟踪)${NC}"
                ;;
            "deleted")
                echo -e "  ${GREEN}[$((i+1))]${NC} ${all_changed_files[$i]} ${RED}(已删除)${NC}"
                ;;
        esac
    done
fi

echo

# 3. 让用户选择要 add 的文件
print_info "添加文件到暂存区"
echo -e "${YELLOW}请输入要添加的文件序号（多个序号用空格分隔，直接回车则执行 'git add -u'）：${NC}"
read -p "> " input_numbers

if [ -z "$input_numbers" ]; then
    # 默认执行 git add -u
    cmd="git add -u"
    print_cmd "$cmd"
    eval $cmd
    print_success "执行: $cmd"
else
    # 解析用户输入的序号
    files_to_add=()
    for num in $input_numbers; do
        if [[ "$num" =~ ^[0-9]+$ ]] && [ "$num" -ge 1 ] && [ "$num" -le ${#all_changed_files[@]} ]; then
            index=$((num-1))
            files_to_add+=("${all_changed_files[$index]}")
        else
            print_error "无效序号: $num，已忽略"
        fi
    done
    
    if [ ${#files_to_add[@]} -gt 0 ]; then
        # 构建 git add 命令
        cmd="git add"
        for file in "${files_to_add[@]}"; do
            # 处理文件名中的特殊字符
            escaped_file=$(printf "%q" "$file")
            cmd="$cmd $escaped_file"
        done
        print_cmd "$cmd"
        eval $cmd
        print_success "已添加 ${#files_to_add[@]} 个文件到暂存区"
    else
        print_error "没有有效的文件序号，跳过 add 步骤"
        exit 1
    fi
fi

echo

# 4. 让用户输入提交信息
print_info "提交变更"
echo -e "${YELLOW}请输入提交信息（必填）：${NC}"
read -p "> " commit_msg

if [ -z "$commit_msg" ]; then
    print_error "提交信息不能为空"
    exit 1
fi

cmd="git commit -m \"$commit_msg\""
print_cmd "$cmd"
eval $cmd
print_success "执行: $cmd"

echo

# 5. 执行 git push
print_info "推送到远程仓库"
current_branch=$(git branch --show-current)
echo -e "${CYAN}当前分支：${NC}$current_branch"
echo -e "${YELLOW}是否推送到 origin/$current_branch？(y/n)${NC}"
read -p "> " -n 1 -r
echo
if [[ $REPLY =~ ^[Nn]$ ]]; then
    print_warning "跳过推送"
else
    cmd="git push origin $current_branch"
    print_cmd "$cmd"
    eval $cmd
    print_success "推送完成"
fi

echo
echo -e "${GREEN}════════════════════════════════════════${NC}"
echo -e "${GREEN}        脚本执行完成！${NC}"
echo -e "${GREEN}════════════════════════════════════════${NC}"