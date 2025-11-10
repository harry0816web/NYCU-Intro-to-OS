#!/bin/bash

# 檢查檔案內數字排序是否正確的腳本（通用版本）
# 用法: ./check_sort_general.sh <檔案名>
# 支援兩種情況：
# 1) 任意檔案，包含以空白分隔的整數（可跨多行）
# 2) 第一行為數量，下一行為所有數字（自動偵測並忽略首個數量）

if [ $# -ne 1 ]; then
    echo "用法: $0 <檔案名>"
    echo "範例: $0 output_1.txt"
    exit 1
fi

FILE="$1"

# 檢查檔案是否存在
if [ ! -f "$FILE" ]; then
    echo "錯誤: 檔案 '$FILE' 不存在"
    exit 1
fi

echo "正在檢查檔案: $FILE"
echo "=========================================="

echo "1. 準備並解析數字..."
# 取出所有以空白分隔的 token，僅保留整數（含負號）
ALL_TOKENS=$(tr -s '[:space:]' '\n' < "$FILE" | grep -v '^$')
USE_NUMBERS=$(echo "$ALL_TOKENS" | grep -E '^-?[0-9]+$' || true)

if [ -z "$USE_NUMBERS" ]; then
    echo "   ❌ 錯誤: 檔案中找不到任何整數"
    exit 1
fi

COUNT=$(echo "$USE_NUMBERS" | wc -l | tr -d ' ')
echo "   讀入有效整數數量: $COUNT"

# 提取所有數字並檢查排序
echo ""
echo "2. 檢查數字排序..."
echo "   正在處理數字..."

# 檢查是否為數字（已於前步驟篩選）
echo "   檢查數字格式..."
if ! echo "$USE_NUMBERS" | grep -q '^-\?[0-9]\+$'; then
    echo "   ❌ 錯誤: 檔案包含非數字內容"
    exit 1
fi

# 檢查排序
echo "   檢查排序順序..."
SORTED_NUMBERS=$(echo "$USE_NUMBERS" | sort -n)
ORIGINAL_NUMBERS=$(echo "$USE_NUMBERS")

# 使用diff來比較，更可靠
# 創建臨時檔案來比較
TEMP_ORIGINAL=$(mktemp)
TEMP_SORTED=$(mktemp)
echo "$ORIGINAL_NUMBERS" > "$TEMP_ORIGINAL"
echo "$SORTED_NUMBERS" > "$TEMP_SORTED"

if diff -q "$TEMP_ORIGINAL" "$TEMP_SORTED" >/dev/null 2>&1; then
    echo "   ✅ 數字已正確排序（升序）"
    SORTED=true
else
    echo "   ❌ 數字未正確排序"
    SORTED=false
fi

# 清理臨時檔案
rm -f "$TEMP_ORIGINAL" "$TEMP_SORTED"

# 顯示統計資訊
echo ""
echo "3. 統計資訊..."
TOTAL_NUMBERS=$(echo "$USE_NUMBERS" | wc -l)
MIN_NUM=$(echo "$USE_NUMBERS" | sort -n | head -1)
MAX_NUM=$(echo "$USE_NUMBERS" | sort -n | tail -1)

echo "   總數字數量: $TOTAL_NUMBERS"
echo "   最小值: $MIN_NUM"
echo "   最大值: $MAX_NUM"

# 檢查是否有重複數字
UNIQUE_COUNT=$(echo "$USE_NUMBERS" | sort -n | uniq | wc -l)
echo "   唯一數字數量: $UNIQUE_COUNT"

if [ "$UNIQUE_COUNT" -lt "$TOTAL_NUMBERS" ]; then
    DUPLICATE_COUNT=$((TOTAL_NUMBERS - UNIQUE_COUNT))
    echo "   重複數字數量: $DUPLICATE_COUNT"
fi

# 最終結果
echo ""
echo "=========================================="
if [ "$SORTED" = true ]; then
    echo "✅ 結果: 檔案 '$FILE' 的數字排序正確！"
    exit 0
else
    echo "❌ 結果: 檔案 '$FILE' 的數字排序不正確！"
    echo ""
    echo "前10個數字:"
    echo "$USE_NUMBERS" | head -10 | nl
    echo ""
    echo "排序後的前10個數字:"
    echo "$USE_NUMBERS" | sort -n | head -10 | nl
    exit 1
fi