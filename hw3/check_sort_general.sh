#!/bin/bash

# 檢查檔案內數字排序是否正確的腳本（通用版本）
# 用法: ./check_sort_general.sh <檔案名>
# 檔案格式：第一行是數字數量，第二行是用空格分隔的數字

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

# 檢查檔案中的數字數量
echo "1. 檢查數字數量..."
WORD_COUNT=$(wc -w < "$FILE")
echo "   檔案中的總字數: $WORD_COUNT"

# 檢查第一個數字（表示後面有多少個數字）
FIRST_NUM=$(head -1 "$FILE" | cut -d' ' -f1)
echo "   第一個數字（預期數量）: $FIRST_NUM"

# 檢查是否為整數（使用更兼容的方法）
case "$FIRST_NUM" in
    ''|*[!0-9-]*|-|*-)
        echo "   ❌ 錯誤: 第一個數字應該是整數"
        exit 1
        ;;
    -*)
        # 負數檢查
        if [ "$FIRST_NUM" = "-" ] || [ "${FIRST_NUM#-}" != "${FIRST_NUM#-}" ]; then
            echo "   ❌ 錯誤: 第一個數字應該是整數"
            exit 1
        fi
        ;;
esac

# 檢查第一個數字是否為非負整數（數量不能為負數）
if [ "$FIRST_NUM" -lt 0 ]; then
    echo "   ❌ 錯誤: 第一個數字（數量）不能為負數"
    exit 1
fi

# 檢查實際數字數量（排除第一個數字）
ACTUAL_COUNT=$((WORD_COUNT - 1))
echo "   實際數字數量: $ACTUAL_COUNT"

if [ "$ACTUAL_COUNT" -ne "$FIRST_NUM" ]; then
    echo "   ❌ 錯誤: 實際數字數量不正確，應該是 $FIRST_NUM 個"
    exit 1
else
    echo "   ✅ 數字數量正確"
fi

# 提取所有數字並檢查排序
echo ""
echo "2. 檢查數字排序..."
echo "   正在處理數字..."

# 將所有數字轉換為一行，每行一個數字
# 處理多行格式：第一行是數量，第二行是實際數字
NUMBERS=$(sed -n '2p' "$FILE" | tr ' ' '\n' | grep -v '^$')

# 檢查是否為數字
echo "   檢查數字格式..."
if ! echo "$NUMBERS" | grep -q '^-\?[0-9]\+$'; then
    echo "   ❌ 錯誤: 檔案包含非數字內容"
    exit 1
fi

# 檢查排序
echo "   檢查排序順序..."
SORTED_NUMBERS=$(echo "$NUMBERS" | sort -n)
ORIGINAL_NUMBERS=$(echo "$NUMBERS")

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
TOTAL_NUMBERS=$(echo "$NUMBERS" | wc -l)
MIN_NUM=$(echo "$NUMBERS" | sort -n | head -1)
MAX_NUM=$(echo "$NUMBERS" | sort -n | tail -1)

echo "   總數字數量: $TOTAL_NUMBERS"
echo "   最小值: $MIN_NUM"
echo "   最大值: $MAX_NUM"

# 檢查是否有重複數字
UNIQUE_COUNT=$(echo "$NUMBERS" | sort -n | uniq | wc -l)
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
    echo "$NUMBERS" | head -10 | nl
    echo ""
    echo "排序後的前10個數字:"
    echo "$NUMBERS" | sort -n | head -10 | nl
    exit 1
fi