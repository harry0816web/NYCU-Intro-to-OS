#!/usr/bin/env python3
"""
生成測試用例來檢測 CFLRU 實現中的潛在問題
"""

def generate_test_case_1():
    """
    測試案例 1: 邊界初始化問題
    - Frame size = 4
    - Working region = 3, CFR = 1
    - 連續訪問 4 個不同頁面,然後再訪問第 5 個
    """
    print("=== Test Case 1: Boundary Initialization ===")
    with open("test1.txt", "w") as f:
        # 填滿 cache (4 個頁面)
        for i in range(4):
            f.write(f"R {hex(i * 0x1000)}\n")
        # 觸發第一次遷移和驅逐
        f.write(f"R {hex(4 * 0x1000)}\n")
    print("Generated test1.txt")
    print("Expected: 應該將第 1 個頁面 (LRU in WR) 遷移到 CFR,然後驅逐它")
    print()

def generate_test_case_2():
    """
    測試案例 2: CFR hit 然後立即需要遷移
    - 訪問頁面使其進入 CFR
    - 再次訪問該頁面 (CFR hit)
    - 立即訪問新頁面觸發遷移
    """
    print("=== Test Case 2: CFR Hit and Migration ===")
    with open("test2.txt", "w") as f:
        # 填滿 cache (frame=4, WR=3, CFR=1)
        for i in range(4):
            f.write(f"R {hex(i * 0x1000)}\n")
        # 頁面 0 現在在 LRU 位置,會被遷移到 CFR
        f.write(f"R {hex(4 * 0x1000)}\n")  # 驅逐頁面 0
        # 現在 cache: [4, 3, 2, 1(boundary)]
        
        # 訪問更多頁面,讓頁面 1 進入 CFR
        f.write(f"R {hex(5 * 0x1000)}\n")  # 驅逐頁面 1
        # cache: [5, 4, 3, 2(boundary)]
        
        # Hit 頁面 2 (應該從 CFR 回到 WR)
        f.write(f"R {hex(2 * 0x1000)}\n")
        # cache: [2, 5, 4, 3(boundary)] - curWorkingSize = 4, 需要遷移
    print("Generated test2.txt")
    print()

def generate_test_case_3():
    """
    測試案例 3: 所有頁面都是 dirty,沒有 clean page
    - 全部寫入操作
    - 檢查 cleanTail 為 NULL 時的受害者選擇
    """
    print("=== Test Case 3: All Dirty Pages ===")
    with open("test3.txt", "w") as f:
        # 全部寫入操作
        for i in range(5):
            f.write(f"W {hex(i * 0x1000)}\n")
    print("Generated test3.txt")
    print("Expected: 應該從 CFR 選擇 LRU dirty page")
    print()

def generate_test_case_4():
    """
    測試案例 4: 混合 read/write,測試 clean list 維護
    """
    print("=== Test Case 4: Mixed Read/Write ===")
    with open("test4.txt", "w") as f:
        # 讀取 4 個頁面
        for i in range(4):
            f.write(f"R {hex(i * 0x1000)}\n")
        # 寫入其中 2 個
        f.write(f"W {hex(1 * 0x1000)}\n")
        f.write(f"W {hex(2 * 0x1000)}\n")
        # 訪問新頁面,觸發遷移和驅逐
        for i in range(4, 10):
            f.write(f"R {hex(i * 0x1000)}\n")
    print("Generated test4.txt")
    print()

def generate_test_case_5():
    """
    測試案例 5: 邊界是頭節點的情況
    """
    print("=== Test Case 5: Boundary at Head ===")
    with open("test5.txt", "w") as f:
        # Frame = 4, 訪問 3 個頁面 (WR size = 3)
        for i in range(3):
            f.write(f"R {hex(i * 0x1000)}\n")
        # Hit 最舊的頁面,它變成 MRU
        f.write(f"R {hex(0 * 0x1000)}\n")
        # 現在 boundary 可能有問題
        # 訪問新頁面
        f.write(f"R {hex(3 * 0x1000)}\n")
    print("Generated test5.txt")
    print()

def generate_test_case_6():
    """
    測試案例 6: 大量重複訪問模式
    """
    print("=== Test Case 6: Repetitive Access Pattern ===")
    with open("test6.txt", "w") as f:
        # 訪問 0-7 的頁面
        for i in range(8):
            f.write(f"R {hex(i * 0x1000)}\n")
        # 重複訪問 0-3 (working set)
        for _ in range(100):
            for i in range(4):
                f.write(f"R {hex(i * 0x1000)}\n")
        # 突然訪問新頁面
        for i in range(8, 12):
            f.write(f"R {hex(i * 0x1000)}\n")
    print("Generated test6.txt")
    print()

def generate_test_case_7():
    """
    測試案例 7: CFR hit 後立即 dirty write
    """
    print("=== Test Case 7: CFR Hit then Write ===")
    with open("test7.txt", "w") as f:
        # 填滿 cache
        for i in range(4):
            f.write(f"R {hex(i * 0x1000)}\n")
        # 訪問新頁面,讓頁面 0 進入 CFR
        f.write(f"R {hex(4 * 0x1000)}\n")
        # Hit 頁面 0 (從 CFR)
        f.write(f"R {hex(0 * 0x1000)}\n")
        # 寫入頁面 0
        f.write(f"W {hex(0 * 0x1000)}\n")
        # 訪問更多新頁面
        for i in range(5, 10):
            f.write(f"R {hex(i * 0x1000)}\n")
    print("Generated test7.txt")
    print()

def generate_stress_test():
    """
    壓力測試: 隨機訪問模式
    """
    print("=== Stress Test: Random Access ===")
    import random
    random.seed(42)
    
    with open("stress_test.txt", "w") as f:
        # 10000 次隨機訪問
        for _ in range(10000):
            op = random.choice(['R', 'W'])
            page = random.randint(0, 100)
            f.write(f"{op} {hex(page * 0x1000)}\n")
    print("Generated stress_test.txt")
    print()

def main():
    print("生成 CFLRU 測試用例...\n")
    
    generate_test_case_1()
    generate_test_case_2()
    generate_test_case_3()
    generate_test_case_4()
    generate_test_case_5()
    generate_test_case_6()
    generate_test_case_7()
    generate_stress_test()
    
    print("="*50)
    print("所有測試用例已生成!")
    print("\n建議執行方式:")
    print("1. 使用小的 frame size (如 4) 來測試邊界情況")
    print("2. 添加調試輸出來追蹤:")
    print("   - boundary 位置")
    print("   - curWorkingSize 值")
    print("   - cleanList 狀態")
    print("   - 每次驅逐的受害者是誰")

if __name__ == "__main__":
    main()