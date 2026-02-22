#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <sys/time.h>

#define MAX_CACHE_SIZE 65536
#define HASH_SIZE 131072

// ===== structures =====
typedef struct Trace {
    bool isWrite;
    uint64_t pageNum;
} Trace;

typedef struct Node {
    uint64_t pageNum;
    bool isDirty;
    struct Node *prev;      // main LRU list
    struct Node *next;      // main LRU list
    struct Node *cleanPrev; // to modify clean list in CFR
    struct Node *cleanNext; // clean list (only for clean CFR nodes)
    bool inCleanList;
    bool inCFR;
} Node;

typedef struct HashEntry {
    uint64_t pageNum;
    Node *node;
    struct HashEntry *next;
} HashEntry;

typedef struct {
    HashEntry **buckets;
    int size;
} HashTable;

typedef struct {
    Node *head;  // MRU
    Node *tail;  // LRU
    HashTable *table;
    int curSize;
    int frameSize;
} LRUCache;

typedef struct {
    Node *head;          // global MRU
    Node *tail;          // global LRU
    Node *cleanHead;     // clean CFR MRU
    Node *cleanTail;     // clean CFR LRU
    Node *boundary;      // working region <=> CFR boundary
    HashTable *table;
    int curSize;
    int frameSize;
    int workingSize;     // = 3/4 frameSize
    int curWorkingSize;  // current WR size
} CFLRUCache;

// ===== hash table implementation =====
static inline uint32_t hash_function(uint64_t key) {
    key = (~key) + (key << 21);
    key = key ^ (key >> 24);
    key = key + (key << 3) + (key << 8);
    key = key ^ (key >> 14);
    key = key + (key << 2) + (key << 4);
    key = key ^ (key >> 28);
    key = key + (key << 31);
    return (uint32_t)(key % HASH_SIZE);
}

HashTable* createHashTable() {
    HashTable *table = (HashTable*)malloc(sizeof(HashTable));
    table->size = HASH_SIZE;
    table->buckets = (HashEntry**)calloc(HASH_SIZE, sizeof(HashEntry*));
    return table;
}

void hashInsert(HashTable *table, uint64_t pageNum, Node *node) {
    uint32_t index = hash_function(pageNum);
    HashEntry *entry = (HashEntry*)malloc(sizeof(HashEntry));
    entry->pageNum = pageNum;
    entry->node = node;
    entry->next = table->buckets[index];
    table->buckets[index] = entry;
}

Node* hashSearch(HashTable *table, uint64_t pageNum) {
    uint32_t index = hash_function(pageNum);
    HashEntry *entry = table->buckets[index];
    
    while (entry != NULL) {
        if (entry->pageNum == pageNum) {
            return entry->node;
        }
        entry = entry->next;
    }
    return NULL;
}

void hashDelete(HashTable *table, uint64_t pageNum) {
    uint32_t index = hash_function(pageNum);
    HashEntry *entry = table->buckets[index];
    HashEntry *prev = NULL;
    
    while (entry != NULL) {
        if (entry->pageNum == pageNum) {
            if (prev == NULL) {
                table->buckets[index] = entry->next;
            } else {
                prev->next = entry->next;
            }
            free(entry);
            return;
        }
        prev = entry;
        entry = entry->next;
    }
}

void freeHashTable(HashTable *table) {
    for (int i = 0; i < table->size; i++) {
        HashEntry *entry = table->buckets[i];
        while (entry != NULL) {
            HashEntry *temp = entry;
            entry = entry->next;
            free(temp);
        }
    }
    free(table->buckets);
    free(table);
}

// ===== LRU cache =====
LRUCache* createLRUCache(int frameSize) {
    LRUCache *cache = (LRUCache*)malloc(sizeof(LRUCache));
    cache->head = NULL;
    cache->tail = NULL;
    cache->table = createHashTable();
    cache->frameSize = frameSize;
    cache->curSize = 0;
    return cache;
}

void moveToHead(LRUCache *cache, Node *node) {
    if (cache->head == node) return;
    
    // Remove from current position
    if (node->prev) node->prev->next = node->next;
    if (node->next) node->next->prev = node->prev;
    if (cache->tail == node) cache->tail = node->prev;
    
    // Insert at head
    node->prev = NULL;
    node->next = cache->head;
    if (cache->head) cache->head->prev = node;
    cache->head = node;
    if (cache->tail == NULL) cache->tail = node;
}

void addToHead(LRUCache *cache, Node *node) {
    node->prev = NULL;
    node->next = cache->head;
    if (cache->head) cache->head->prev = node;  // check if head exists!!
    cache->head = node;
    if (cache->tail == NULL) cache->tail = node;
}

Node* removeTail(LRUCache *cache) {  // Return the victim
    if (cache->tail == NULL) return NULL;
    
    Node *victim = cache->tail;
    if (cache->head == cache->tail) {
        cache->head = cache->tail = NULL;
    } else {
        cache->tail = cache->tail->prev;
        cache->tail->next = NULL;
    }
    return victim;
}

// return true if hit, false if miss
bool reference(LRUCache *cache, uint64_t pageNum, bool isWrite, int *writeBackCount) {
    Node *node = hashSearch(cache->table, pageNum);
    
    if (node != NULL) {
        // Hit
        moveToHead(cache, node);
        if (isWrite) node->isDirty = true;
        return true;
    }
    
    // Miss - evict BEFORE adding if full
    if (cache->curSize >= cache->frameSize) {
        Node *victim = removeTail(cache);
        if (victim->isDirty) (*writeBackCount)++;
        hashDelete(cache->table, victim->pageNum);
        free(victim);
        cache->curSize--;
    }
    
    // Add new page
    Node *newNode = (Node*)malloc(sizeof(Node));
    newNode->pageNum = pageNum;
    newNode->isDirty = isWrite;
    newNode->cleanPrev = NULL;
    newNode->cleanNext = NULL;
    newNode->inCleanList = false;
    newNode->inCFR = false;
    addToHead(cache, newNode);
    hashInsert(cache->table, pageNum, newNode);
    cache->curSize++;
    
    return false;
}

// ===== CFLRU cache =====
CFLRUCache* createCFLRUCache(int frameSize) {
    CFLRUCache *cache = (CFLRUCache*)malloc(sizeof(CFLRUCache));
    cache->head = NULL;
    cache->tail = NULL;
    cache->cleanHead = NULL;
    cache->cleanTail = NULL;
    cache->boundary = NULL;
    cache->table = createHashTable();
    cache->frameSize = frameSize;
    cache->workingSize = frameSize * 3 / 4;  // 3/4 of frameSize
    cache->curSize = 0;
    cache->curWorkingSize = 0;
    return cache;
}

/*
1. CFR size = 1/4 frameSize, Working size = 3/4 frameSize
2. boundary: pointer to the LRU page in Working Region (WR LRU)
3. CFLRU structure:
    - head: global MRU (main LRU list)
    - tail: global LRU (main LRU list)
    - cleanHead: MRU clean page in CFR (index only)
    - cleanTail: LRU clean page in CFR (victim if exists)
    - boundary: WR <=> CFR boundary pointer
    - table: hash table (pageNum -> Node*)
    - curSize: current total cache size
    - frameSize: cache capacity
    - workingSize: = 3/4 frameSize
    - curWorkingSize: current WR size

4. reference(page, is_write):

    1) if page in cache (hit):
        if node->inCFR:
            curWorkingSize++          // CFR hit -> back to WR
        moveToHead(node)
        node->inCFR = false
        if node->inCleanList: remove from cleanList
        if is_write:
            node->isDirty = true

    2) else (miss):
        if curSize == frameSize:      // full -> evict from CFR
            victim = (cleanTail!=NULL) ? cleanTail : tail
            if (victim == boundary) boundary = boundary->prev
            remove victim from main LRU
            if victim->inCleanList: remove from cleanList
            hashDelete(victim)
            if victim->isDirty: write_back++
            node = victim             // reuse
        else:
            node = alloc new node
            curSize++

        node->pageNum = page
        node->isDirty = is_write
        node->inCFR = false
        node->inCleanList = false
        addToHead(node)
        hashInsert(node)

        curWorkingSize++              // miss insert -> enter WR

5. migrate_if_needed() (control CFR size):
    while (curWorkingSize > workingSize):
        b = boundary                  // old boundary (WR LRU) to CFR
        boundary = b->prev
        curWorkingSize--
        b->inCFR = true
        if (!b->isDirty):
            addToCleanList(b)
            b->inCleanList = true
*/

// CFLRU helper functions
void cflru_moveToHead(CFLRUCache *cache, Node *node) {
    if (cache->head == node) return;
    if (cache->boundary == node) {
        cache->boundary = node->prev;
    }
    
    // Remove from current position in main list
    if (node->prev) node->prev->next = node->next;
    if (node->next) node->next->prev = node->prev;
    if (cache->tail == node) cache->tail = node->prev;
    
    // Insert at head
    node->prev = NULL;
    node->next = cache->head;
    if (cache->head) cache->head->prev = node;
    cache->head = node;
    if (cache->tail == NULL) cache->tail = node;
}

void cflru_addToHead(CFLRUCache *cache, Node *node) {
    node->prev = NULL;
    node->next = cache->head;
    if (cache->head) cache->head->prev = node;
    cache->head = node;
    if (cache->tail == NULL) cache->tail = node;
}

void cflru_removeFromMainList(CFLRUCache *cache, Node *node) {
    if (node->prev) node->prev->next = node->next;
    if (node->next) node->next->prev = node->prev;
    if (cache->head == node) cache->head = node->next;
    if (cache->tail == node) cache->tail = node->prev;
    if (cache->boundary == node) cache->boundary = node->prev;
}

void cflru_removeFromCleanList(CFLRUCache *cache, Node *node) {
    if (!node->inCleanList) return;
    
    if (node->cleanPrev) {
        node->cleanPrev->cleanNext = node->cleanNext;
    } else {
        cache->cleanHead = node->cleanNext;
    }
    
    if (node->cleanNext) {
        node->cleanNext->cleanPrev = node->cleanPrev;
    } else {
        cache->cleanTail = node->cleanPrev;
    }
    
    node->cleanPrev = NULL;
    node->cleanNext = NULL;
    node->inCleanList = false;
}

void cflru_addToCleanList(CFLRUCache *cache, Node *node) {
    if (node->inCleanList || !node->inCFR) return;
    
    // Add to head of clean list (MRU position)
    node->cleanPrev = NULL;
    node->cleanNext = cache->cleanHead;
    
    if (cache->cleanHead) {
        cache->cleanHead->cleanPrev = node;
    } else {
        cache->cleanTail = node;
    }
    
    cache->cleanHead = node;
    node->inCleanList = true;
}

void cflru_migrateIfNeeded(CFLRUCache *cache) {
    while (cache->curWorkingSize > cache->workingSize) {
        Node *b = cache->boundary;
        
        cache->boundary = b->prev;
        // Move b from WR to CFR
        cache->curWorkingSize--;
        b->inCFR = true;
        
        // Check if curWorkingSize == workingSize after decrement
        if (cache->curWorkingSize == cache->workingSize && cache->boundary == NULL) {
            if (cache->tail != NULL && !cache->tail->inCFR) {
                cache->boundary = cache->tail;
            }
        }
        
        if (!b->isDirty) {
            cflru_addToCleanList(cache, b);
        }
    }
}

// Main CFLRU reference function
bool cflru_reference(CFLRUCache *cache, uint64_t pageNum, bool isWrite, int *writeBackCount) {
    Node *node = hashSearch(cache->table, pageNum);
    
    if (node != NULL) {
        // Hit
        if (node->inCFR) {
            cache->curWorkingSize++;  // CFR hit -> back to WR
            if (cache->curWorkingSize == cache->workingSize && cache->boundary == NULL) {
                if (cache->tail != NULL && !cache->tail->inCFR) {
                    cache->boundary = cache->tail;
                }
            }
        }
        
        cflru_moveToHead(cache, node);
        node->inCFR = false;
        
        if (node->inCleanList) {
            cflru_removeFromCleanList(cache, node);
        }
        
        if (isWrite) {
            node->isDirty = true;
        }
        
        if (cache->curWorkingSize == cache->workingSize && cache->boundary == NULL) {
            if (cache->tail != NULL && !cache->tail->inCFR) {
                cache->boundary = cache->tail;
            }
        }
        
        cflru_migrateIfNeeded(cache);
        return true;
    }
    
    // Miss
    if (cache->curSize >= cache->frameSize) {
        // Full -> evict from CFR (victim is in CFR)
        Node *victim = NULL;
        if (cache->cleanTail != NULL) {
            victim = cache->cleanTail;  // evict clean page
        } else {
            victim = cache->tail;
        }
        
        if (victim == NULL) {
            return false;
        }
        
        cflru_removeFromMainList(cache, victim);
        if (victim->inCleanList) {
            cflru_removeFromCleanList(cache, victim);
        }
        
        hashDelete(cache->table, victim->pageNum);
        
        if (victim->isDirty) {
            (*writeBackCount)++;
        }
        
        // Reuse victim node
        node = victim;
        node->pageNum = pageNum;
        node->isDirty = isWrite;
        node->inCFR = false;
        node->inCleanList = false;
        node->cleanPrev = NULL;
        node->cleanNext = NULL;
    } else {
        // Allocate new node
        node = (Node*)malloc(sizeof(Node));
        node->pageNum = pageNum;
        node->isDirty = isWrite;
        node->inCFR = false;
        node->inCleanList = false;
        node->cleanPrev = NULL;
        node->cleanNext = NULL;
        cache->curSize++;
    }
    
    cflru_addToHead(cache, node);
    hashInsert(cache->table, pageNum, node);
    cache->curWorkingSize++;  // miss insert -> enter WR
    
    // Check if curWorkingSize == workingSize after increment
    // Only set boundary if tail is in WR (if cache is full, tail might be in CFR)
    if (cache->curWorkingSize == cache->workingSize && cache->boundary == NULL) {
        if (cache->tail != NULL && !cache->tail->inCFR) {
            cache->boundary = cache->tail;
        }
    }
    
    cflru_migrateIfNeeded(cache);
    return false;
}

void freeCFLRUCache(CFLRUCache *cache) {
    Node *current = cache->head;
    while (current != NULL) {
        Node *temp = current;
        current = current->next;
        free(temp);
    }
    freeHashTable(cache->table);
    free(cache);
}

int main(int argc, char *argv[]) {
    
    // read trace file
    FILE *file = fopen(argv[1], "r");
    char line[256];
    Trace *traces = NULL;
    size_t input_size = 100000000;
    size_t total_trace = 0;
    
    traces = (Trace *)malloc(input_size * sizeof(Trace));
    
    while (fgets(line, sizeof(line), file) != NULL) {
        char op;
        char hexaddr[64];
        
        if (sscanf(line, "%c %s", &op, hexaddr) == 2) {
            uint64_t page = strtoull(hexaddr, NULL, 16) >> 12;
            traces[total_trace].isWrite = (op == 'W');
            traces[total_trace].pageNum = page;
            total_trace++;
        }
    }
    fclose(file);
    
    // different frame sizes
    int frameSizes[] = {4096, 8192, 16384, 32768, 65536};
    
    struct timeval start, end;
    gettimeofday(&start, NULL);
    
    printf("LRU policy:\n");
    printf("Frame\tHit\t\tMiss\t\tPage fault ratio\tWrite back count\n");
    
    for (int i = 0; i < 5; i++) {
        int frameSize = frameSizes[i];
        LRUCache *cache = createLRUCache(frameSize);
        
        int hitCount = 0;
        int missCount = 0;
        int writeBackCount = 0;
        
        for (size_t j = 0; j < total_trace; j++) {
            if (reference(cache, traces[j].pageNum, traces[j].isWrite, &writeBackCount)) {
                hitCount++;
            } else {
                missCount++;
            }
        }
        
        double faultRatio = (double)missCount / total_trace;
        printf("%d\t%d\t%d\t\t%.10f\t\t%d\n", 
               frameSize, hitCount, missCount, faultRatio, writeBackCount);
        
        Node *cache_node = cache->head;
        while (cache_node != NULL) {
            Node *temp = cache_node;
            cache_node = cache_node->next;
            free(temp);
        }
        freeHashTable(cache->table);   
        free(cache);
    }
    
    gettimeofday(&end, NULL);
    double elapsed = (end.tv_sec - start.tv_sec) + 
                     (end.tv_usec - start.tv_usec) / 1000000.0;
    printf("Total elapsed time %.6f sec\n\n", elapsed);
    
    // CFLRU policy test
    gettimeofday(&start, NULL);
    
    printf("CFLRU policy:\n");
    printf("Frame\tHit\t\tMiss\t\tPage fault ratio\tWrite back count\n");
    
    for (int i = 0; i < 5; i++) {
        int frameSize = frameSizes[i];
        CFLRUCache *cache = createCFLRUCache(frameSize);
        
        int hitCount = 0;
        int missCount = 0;
        int writeBackCount = 0;
        
        for (size_t j = 0; j < total_trace; j++) {
            if (cflru_reference(cache, traces[j].pageNum, traces[j].isWrite, &writeBackCount)) {
                hitCount++;
            } else {
                missCount++;
            }
        }
        
        double faultRatio = (double)missCount / total_trace;
        printf("%d\t%d\t%d\t\t%.10f\t\t%d\n", 
               frameSize, hitCount, missCount, faultRatio, writeBackCount);
        
        freeCFLRUCache(cache);
    }
    
    gettimeofday(&end, NULL);
    elapsed = (end.tv_sec - start.tv_sec) + 
              (end.tv_usec - start.tv_usec) / 1000000.0;
    printf("Total elapsed time %.6f sec\n\n", elapsed);
    
    free(traces);
    return 0;
}


