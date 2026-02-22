#include <sys/mman.h>
#include <stdbool.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>

struct malloc_header {
    size_t size;    // size of the whole block (+ header size)
    bool free;      // true if the block is free, false if it is allocated
    struct malloc_header* prev;
    struct malloc_header* next;
};

bool first_alloc = true;
void* pool_base; 
size_t pool_size = 20000;
struct malloc_header* free_list[11];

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
    
    // 遍历所有 level 来找 block
    for (int level = 0; level < 11; level++) {
        if (free_list[level] == block) {
            free_list[level] = block->next;
            if (block->next != NULL) {
                block->next->prev = NULL;
            }
            block->prev = NULL;
            block->next = NULL;
            return;
        }
        
        // 在 current level 中查找
        struct malloc_header* current = free_list[level];
        while (current != NULL) {
            if (current->next == block) {
                current->next = block->next;
                if (block->next != NULL) {
                    block->next->prev = current;
                }
                block->prev = NULL;
                block->next = NULL;
                return;
            }
            current = current->next;
        }
    }
    
    // if block is not in free_list, still clear its pointers
    block->prev = NULL;
    block->next = NULL;
}

void push_to_free_list(struct malloc_header* block, int level) {
    if (block == NULL || level < 0 || level > 10) return;
    
    // init
    block->prev = NULL;
    block->next = NULL;
    
    if (free_list[level] == NULL) {
        free_list[level] = block;
    } else {
        struct malloc_header* tail = free_list[level];
        while (tail->next != NULL) {
            tail = tail->next;
        }
        tail->next = block;
        block->prev = tail;
    }
}

void init_free_list() {
    pool_base = mmap(NULL, pool_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (pool_base == MAP_FAILED) {
        return;
    }
    
    for (int i = 0; i < 11; i++) {
        free_list[i] = NULL;
    }
    
    struct malloc_header* first_block = (struct malloc_header*)pool_base;
    first_block->size = pool_size;
    first_block->free = true;
    first_block->prev = NULL;
    first_block->next = NULL;
    free_list[10] = first_block;
    first_alloc = false;
}

void* find_free_block(size_t total_rounded_size) {
    int start_level = calculate_level(total_rounded_size);
    
    int diff = INT_MAX;
    struct malloc_header* best_fit = NULL;
    
    for (int level = start_level; level < 11; level++) {
        if (free_list[level] == NULL) {
            continue;
        }
        
        struct malloc_header* current = free_list[level];
        while (current != NULL) {
            if (current->free && current->size >= total_rounded_size) {
                int current_diff = current->size - total_rounded_size;
                if (current_diff < diff) {
                    diff = current_diff;
                    best_fit = current;
                }
            }
            current = current->next;
        }
        
        if (best_fit != NULL && diff == 0) {
            break;
        }
    }
    
    return best_fit;
}

// 修正：不在這裡 remove，由 malloc 統一處理
void split_and_push(struct malloc_header* current, size_t total_size) {
    size_t remaining = current->size - total_size;
    
    // 更新 current 的 size
    current->size = total_size;
    
    // 如果剩餘空間足夠，創建新 block
    if (remaining >= sizeof(struct malloc_header)) {
        struct malloc_header* new_block = (struct malloc_header*)((char*)current + total_size);
        new_block->size = remaining;
        new_block->free = true;
        new_block->prev = NULL;
        new_block->next = NULL;
        
        int level = calculate_level(new_block->size);
        if (level > 10) level = 10; 
        push_to_free_list(new_block, level);
    }
}

void merge_block(struct malloc_header* block1, struct malloc_header* block2, struct malloc_header* block3) {
    remove_from_free_list(block1);
    if (block2 != NULL) {
        block2->prev = NULL;
        block2->next = NULL;
        remove_from_free_list(block2);
    }
    if (block3 != NULL) {
        block3->prev = NULL;
        block3->next = NULL;
        remove_from_free_list(block3);
    }
    
    if (block3 != NULL) {
        block1->size += block2->size + block3->size;
    } else {
        block1->size += block2->size;
    }
    
    int new_level = calculate_level(block1->size);
    if (new_level >= 11) new_level = 10;
    
    push_to_free_list(block1, new_level);
    
    if (block2 != NULL) {
        block2->prev = NULL;
        block2->next = NULL;
    }
    if (block3 != NULL) {
        block3->prev = NULL;
        block3->next = NULL;
    }
}

void* find_max_free_block() {
    size_t max_size = 0;
    struct malloc_header* max_free_block = NULL;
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
    }
    
    if(size == 0) {
        struct malloc_header* max_free_block = find_max_free_block();
        size_t max_size = (max_free_block != NULL) ? max_free_block->size - sizeof(struct malloc_header) : 0;
        char output[64];
        char num_str[32];
        int num_len = 0;
        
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
        
        if (pool_base != NULL && pool_base != MAP_FAILED) {
            munmap(pool_base, pool_size);
            pool_base = NULL;
            first_alloc = true;
            for (int i = 0; i < 11; i++) {
                free_list[i] = NULL;
            }
        }
        
        return NULL;
    }

    size_t rounded_size = size + (size % 32 > 0 ? 32 - size % 32 : 0);
    size_t header_size = sizeof(struct malloc_header);
    size_t total_rounded_size = rounded_size + header_size;

    struct malloc_header* current = find_free_block(total_rounded_size);
    if (current == NULL) {
        return NULL;
    }

    // 先從 free_list 移除
    remove_from_free_list(current);

    // 判斷是否需要 split
    if (current->size > total_rounded_size && 
        (current->size - total_rounded_size) >= sizeof(struct malloc_header)) {
        split_and_push(current, total_rounded_size);
    } else {
        // 不 split，直接使用整個 block
        current->size = current->size; // 保持原 size
    }
    
    current->free = false;
    
    return (void*)(current + 1);
}

void free(void* ptr) {
    if (ptr == NULL || pool_base == NULL) {
        return;
    }
    
    size_t header_size = sizeof(struct malloc_header);
    struct malloc_header* header = (struct malloc_header*)((char*)ptr - header_size);
    
    if (header->free) {
        return;
    }
    
    header->free = true;
    struct malloc_header* prev_block = NULL;
    struct malloc_header* next_block = NULL;
    
    // 安全地查找前一個 block
    char* current_addr = (char*)header;
    if (current_addr > (char*)pool_base) {
        struct malloc_header* current = (struct malloc_header*)pool_base;
        while ((char*)current < current_addr) {
            if ((char*)current + sizeof(struct malloc_header) > (char*)pool_base + pool_size) {
                break;
            }
            
            char* block_end = (char*)current + current->size;
            
            // 安全檢查：確保 block_end 不超出範圍
            if (block_end > (char*)pool_base + pool_size) {
                break;
            }
            
            if (block_end == current_addr) {
                if (current->free) {  // 只有 free 的才能 merge
                    prev_block = current;
                }
                break;
            }
            
            if (block_end > current_addr) {
                break;
            }
            
            current = (struct malloc_header*)block_end;
        }
    }
    
    // 檢查下一個區塊
    char* current_end = (char*)header + header->size;
    if (current_end < (char*)pool_base + pool_size) {
        if (current_end + sizeof(struct malloc_header) <= (char*)pool_base + pool_size) {
            struct malloc_header* next_header = (struct malloc_header*)current_end;
            if (next_header->free && 
                next_header->size > 0 && 
                next_header->size <= pool_size &&
                current_end + next_header->size <= (char*)pool_base + pool_size) {
                next_block = next_header;
            }
        }
    }
    
    bool prev_free = (prev_block != NULL);
    bool next_free = (next_block != NULL);
    
    if(prev_free && next_free) {
        merge_block(prev_block, header, next_block);        
    } else if (prev_free) {
        merge_block(prev_block, header, NULL);
    } else if (next_free) {
        merge_block(header, next_block, NULL);
    } else {
        int level = calculate_level(header->size);
        if (level >= 11) level = 10; 
        push_to_free_list(header, level);
    }
}