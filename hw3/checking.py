def is_sorted(numbers):
    for i in range(len(numbers) - 1):
        if numbers[i] > numbers[i + 1]:
            return False, i  # 返回 False 和第一個錯誤的位置
    return True, -1  # 返回 True 和 -1 表示沒有錯誤

def main():
    for num in range(1, 9):
        try:
            with open(f"output_{num}.txt", "r") as file:
                # 讀取並轉換為整數列表
                lines = file.readlines()
                numbers = list(map(int, lines[1].split()))
                # 檢查是否排序
                is_sorted_result, error_pos = is_sorted(numbers)
                if is_sorted_result:
                    print(f"output_{num}.txt: pass")
                else:
                    print(f"output_{num}.txt: fail (位置 {error_pos}: {numbers[error_pos]} > {numbers[error_pos + 1]})")
        except Exception as e:
            print(f"output_{num}.txt: fail (error: {e})")


if __name__ == "__main__":
    main()