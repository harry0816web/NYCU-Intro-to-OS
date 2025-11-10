#include <sys/mman.h>
#include <stdbool.h>
#include <math.h>
#include <limits.h>
#include <stddef.h>
#include <stdio.h>
#include <unistd.h>

struct malloc_header {
    size_t size;    // size of the whole block (+ header size)
    bool free;      // true if the block is free, false if it is allocated
    // bool 是 1 byte，但下一個成員 prev 需要 8-byte 對齊, compiler會自動補 7 bytes padding。
    struct malloc_header* prev;
    struct malloc_header* next;
};


bool first_alloc = true;
void* pool_base; 
size_t pool_size = 20000;
struct malloc_header* free_list[11];

// x log2
static int calculate_level(size_t size) {
    if (size < 32) {
        return 0;
    }
    size_t quotient = size / 32;
    int level = 0;
    while (quotient > 1) {
        quotient >>= 1;
        level++;
    }
    return level + 1; 
}

static void uint_to_string(size_t num, char* buf, int* len) {
    char temp[32];
    int idx = 0;
    
    if (num == 0) {
        temp[idx++] = '0';
    } else {
        while (num > 0 && idx < 31) {
            temp[idx++] = '0' + (num % 10);
            num /= 10;
        }
    }
    
    *len = 0;
    for (int i = idx - 1; i >= 0; i--) {
        buf[(*len)++] = temp[i];
    }
    buf[*len] = '\0';
}

void remove_from_free_list(struct malloc_header* block) {
    if (block == NULL) return;
    
    int level = calculate_level(block->size);
    if (level >= 11) level = 10;
    if (free_list[level] == block) {
        free_list[level] = block->next;
        if (block->next != NULL) {
            block->next->prev = NULL;
        }
    } else if (block->prev != NULL || block->next != NULL) {
        if (block->prev != NULL) {
            block->prev->next = block->next;
        }
        if (block->next != NULL) {
            block->next->prev = block->prev;
        }
    }

    block->prev = NULL;
    block->next = NULL;
}

// add to tail of level free list
void push_to_free_list(struct malloc_header* block, int level) {
    if (block == NULL || level < 0 || level > 10) return;
    
    if (free_list[level] == NULL) {
        // level empty -> add to head
        free_list[level] = block;
        block->prev = NULL;
        block->next = NULL;
    } else {
        // find tail
        struct malloc_header* tail = free_list[level];
        while (tail->next != NULL) {
            tail = tail->next;
        }
        tail->next = block;
        block->prev = tail;
        block->next = NULL;
    }
}

void init_free_list() {
    pool_base = mmap(NULL, pool_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (pool_base == MAP_FAILED) {
        return;
    }
    
    // init free_list
    for (int i = 0; i < 11; i++) {
        free_list[i] = NULL;
    }
    // init first block (whole pool)
    struct malloc_header* first_block = (struct malloc_header*)pool_base;
    first_block->size = pool_size;
    first_block->free = true;
    first_block->prev = NULL;
    first_block->next = NULL;
    free_list[10] = first_block;
    first_alloc = false;
}
/*
[0,32)
[32,64)
[64,128)
[128,256)
[256,512)
[512,1024)
[1024,2048)
[2048,4096)
[4096,8192)
[8192,16384)
[16384,32768)
*/
void* find_free_block(size_t total_rounded_size) {
    // if looking for 64 bytes -> total 96 bytes => level 3 [64, 128)
    int required_size = total_rounded_size - 32;
    int level = calculate_level(required_size);
    
    while (level < 11 && free_list[level] == NULL) {
        level++;
    }
    if (level == 11) {
        return NULL;
    }

    // find level -> find best-fit block
    struct malloc_header* current = free_list[level];
    int diff = INT_MAX;
    struct malloc_header* best_fit = NULL;
    while (current != NULL) {
        if (current->free && current->size >= total_rounded_size && current->size - total_rounded_size < diff) {
            diff = current->size - total_rounded_size;
            best_fit = current;
        }
        current = current->next;
    }

    if (best_fit == NULL) {
        return NULL;
    }
    
    return best_fit;
}

void split_and_push(struct malloc_header* current, size_t total_size) {
    struct malloc_header* new_block = (struct malloc_header*)((char*)current + total_size);
    new_block->size = current->size - total_size;
    new_block->free = true;
    // 更新 current 的大小（因為被 split 了）
    current->size = total_size;
    // add to proper level free list
    int level = calculate_level(new_block->size);
    if (level > 10) level = 10; 
    push_to_free_list(new_block, level);
}

//merge and push to new proper level free list
void merge_block(struct malloc_header* block1, struct malloc_header* block2, struct malloc_header* block3) {
    // 從各自的 free_list 中移除這些 blocks
    remove_from_free_list(block1);
    remove_from_free_list(block2);
    if (block3 != NULL) {
        remove_from_free_list(block3);
    }
    
    // 合併大小：block1 吸收 block2 和 block3
    if (block3 != NULL) {
        block1->size += block2->size + block3->size;
    } else {
        block1->size += block2->size;
    }
    
    // 計算合併後的新 level
    int new_level = calculate_level(block1->size);
    if (new_level >= 11) new_level = 10; // 確保不超出範圍（最大 level 是 10）
    
    // 將合併後的 block1 加入新的 level
    push_to_free_list(block1, new_level);
    
    // 清除 block2 和 block3 的指針（它們已經被合併，不再需要）
    block2->prev = NULL;
    block2->next = NULL;
    if (block3 != NULL) {
        block3->prev = NULL;
        block3->next = NULL;
    }
}

void* find_max_free_block() {
    size_t max_size = 0;
    struct malloc_header* max_free_block = NULL;
    
    // 遍歷所有 level 的所有 block，找到最大的 free block
    for(int i = 0; i < 11; i++) {
        struct malloc_header* current = free_list[i];
        while(current != NULL) {
            if(current->free && current->size > max_size) {
                max_size = current->size;
                max_free_block = current;
            }
            current = current->next;
        }
    }
    
    return max_free_block;
}
void* malloc(size_t size) {
    if (first_alloc) {
        init_free_list();
        first_alloc = false;
    }
    
    if(size == 0) {
        struct malloc_header* max_free_block = find_max_free_block();
        // output size - header size
        size_t max_size = (max_free_block != NULL) ? max_free_block->size - sizeof(struct malloc_header) : 0;
        char output[64];
        char num_str[32];
        int num_len = 0;
        
        // 手動構建輸出字符串（避免使用 sprintf）
        const char* prefix = "Max Free Chunk Size = ";
        int pos = 0;
        while (prefix[pos] != '\0') {
            output[pos] = prefix[pos];
            pos++;
        }
        uint_to_string(max_size, num_str, &num_len);
        for (int i = 0; i < num_len; i++) {
            output[pos++] = num_str[i];
        }
        output[pos++] = '\n';
        
        write(STDOUT_FILENO, output, pos);
        return NULL;
    }

    // header_size must be 32 bytes
    size_t rounded_size = size + (size % 32 > 0 ? 32 - size % 32 : 0);
    size_t header_size = sizeof(struct malloc_header);
    size_t total_rounded_size = rounded_size + header_size;

    // find a free block
    struct malloc_header* current = find_free_block(total_rounded_size);
    if (current == NULL) {
        return NULL;
    }

    // !!remove from free list!!
    remove_from_free_list(current);

    // split the block if it is too large
    if (current->size > total_rounded_size) {
        split_and_push(current, total_rounded_size);
    }
    current->free = false;
    
    void* result = (void*)(current + 1);
    return result;
}

void free(void* ptr) {
    if (ptr == NULL) {
        return;
    }
    
    // trun void* to char* (1byte) to get the address of the block (-32 bytes)
    size_t header_size = sizeof(struct malloc_header);
    struct malloc_header* header = (struct malloc_header*)((char*)ptr - header_size);
    
    // 防止 double free
    if (header->free) {
        return;
    }
    
    header->free = true;
    
    // coalesce the block - 找到物理記憶體中相鄰的區塊
    struct malloc_header* prev_block = NULL;
    struct malloc_header* next_block = NULL;
    
    // 檢查前一個區塊
    char* current_addr = (char*)header;
    if (current_addr != (char*)pool_base) {
        // 遍歷所有 free_list 找到前一個區塊
        for (int i = 0; i < 11; i++) {
            struct malloc_header* current = free_list[i];
            while (current != NULL) {
                char* block_end = (char*)current + current->size;
                if (block_end == current_addr && current->free) {
                    prev_block = current;
                    break;
                }
                current = current->next;
            }
            if (prev_block != NULL) break;
        }
    }
    
    // 檢查下一個區塊
    char* current_end = (char*)header + header->size;
    if (current_end < (char*)pool_base + pool_size) {
        struct malloc_header* next_header = (struct malloc_header*)current_end;
        if ((char*)next_header >= (char*)pool_base && 
            (char*)next_header < (char*)pool_base + pool_size &&
            next_header->free) {
            next_block = next_header;
        }
    }
    
    bool prev_free = (prev_block != NULL);
    bool next_free = (next_block != NULL);
    
    if(prev_free && next_free) {
        // 合併三個 blocks
        merge_block(prev_block, header, next_block);        
    } else if (prev_free) {
        // 只合併 prev 和 current
        merge_block(prev_block, header, NULL);
    } else if (next_free) {
        // 只合併 current 和 next
        merge_block(header, next_block, NULL);
    } else {
        // 沒有相鄰的 free block，直接將當前 block 加入 free_list
        int level = calculate_level(header->size);
        if (level >= 11) level = 10; // 確保不超出範圍（最大 level 是 10）
        push_to_free_list(header, level);
    }
}