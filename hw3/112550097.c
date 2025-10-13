#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <semaphore.h>
#include <time.h>


// semaphore
sem_t job_available;      // sem for job available
sem_t job_completed;      // sem for job done
sem_t job_queue_mutex;    // sem for job queue
sem_t completed_queue_mutex; // sem for completed job queue


typedef struct {
    int count;
    int *numbers;
} FILE_CONTENT;


FILE_CONTENT read_file(const char *filename){
    FILE *file = fopen(filename, "r");
    if (file == NULL) {
        printf("Error: Cannot open input.txt\n");
        return (FILE_CONTENT){0, NULL};
    }
    
    int count;
    if (fscanf(file, "%d", &count) != 1) {
        printf("Error: Cannot read count\n");
        fclose(file);
        return (FILE_CONTENT){0, NULL};
    }
    
    // 分配記憶體給陣列
    int *numbers = (int*)malloc(count * sizeof(int));
    if (numbers == NULL) {
        printf("Error: Memory allocation failed\n");
        fclose(file);
        return (FILE_CONTENT){0, NULL};
    }
    
    // 讀取所有數字到陣列中
    for (int i = 0; i < count; i++) {
        if (fscanf(file, "%d", &numbers[i]) != 1) {
            printf("Error: Cannot read number at index %d\n", i);
            free(numbers);
            fclose(file);
            return (FILE_CONTENT){0, NULL};
        }
    }

    fclose(file);
    
    // 回傳結構體
    FILE_CONTENT result = {count, numbers};
    return result;
}

// 輸出結果到檔案
void write_output(const char *filename, int *numbers, int count) {
    FILE *f = fopen(filename, "w");
    if (!f) {
        printf("Error: Cannot open %s for writing\n", filename);
        return;
    }
    fprintf(f, "%d\n", count);
    for (int i = 0; i < count; i++) {
        fprintf(f, "%d%s", numbers[i], (i + 1 == count) ? "\n" : " ");
    }
    fclose(f);
}

// bubble sort
void bubble_sort(int *numbers, int start_idx, int len) {
    for (int i = 0; i < len - 1; i++) {
        for (int j = 0; j < len - i - 1; j++) {
            if (numbers[start_idx + j] > numbers[start_idx + j + 1]) {
                int temp = numbers[start_idx + j];
                numbers[start_idx + j] = numbers[start_idx + j + 1];
                numbers[start_idx + j + 1] = temp;
            }
        }
    }
}

// merge two sorted arrays
void merge(int *numbers, int start_idx, int lenA, int lenB) {
    int *temp = (int *)malloc((lenA + lenB) * sizeof(int));
    int i = 0, j = 0, k = 0;
    while (i < lenA && j < lenB) {
        if (numbers[start_idx + i] < numbers[start_idx + lenA + j]) {
            temp[k] = numbers[start_idx + i];
            i++;
        } else {
            temp[k] = numbers[start_idx + lenA + j];
            j++;
        }
        k++;
    }
    while (i < lenA) {
        temp[k] = numbers[start_idx + i];
        i++;
        k++;
    }
    while (j < lenB) {
        temp[k] = numbers[start_idx + lenA + j];
        j++;
        k++;
    }
    // copy the temp array to the certain interval of numbers array
    memcpy(numbers + start_idx, temp, (lenA + lenB) * sizeof(int));
    free(temp);
}

typedef enum {
    Job_Bubble,
    Job_Merge,
    Job_Poison
} JOB_TYPE;

typedef struct {
    JOB_TYPE type;
    int start_idx;
    int lenA;
    int lenB;
    int node_idx;
} Job;

typedef struct { 
    int start, len; 
} NodeInfo;


// ============================ Node Management ============================
static NodeInfo node[15];

// 產生 8 個 leaf 的 (start,len)，處理餘數
static void make_leaf_chunks(int N, int start[8], int len[8]) {
    int base = N / 8, r = N % 8, pos = 0;
    for (int i = 0; i < 8; ++i) {
        int L = base + (i < r ? 1 : 0);
        start[i] = pos;
        len[i]   = L;
        pos     += L;
    }
}

// ============================ Job Queue ============================
// create a dynamic queue to store the jobs
typedef struct {
    Job *jobs;
    int capacity;    // 當前容量
    int size;        // 當前大小
    int front;
    int rear;
} JobQueue;

JobQueue job_queue;

// 動態擴展 queue 容量
void expand_queue() {
    int new_capacity = job_queue.capacity * 2;
    Job *new_jobs = (Job *)malloc(new_capacity * sizeof(Job));
    
    // 複製現有任務
    for (int i = 0; i < job_queue.size; i++) {
        int idx = (job_queue.front + i) % job_queue.capacity;
        new_jobs[i] = job_queue.jobs[idx];
    }
    
    free(job_queue.jobs);
    job_queue.jobs = new_jobs;
    job_queue.capacity = new_capacity;
    job_queue.front = 0;
    job_queue.rear = job_queue.size;
}

// 添加任務到 queue
void enqueue_job(Job job) {
    // printf("enqueue_job: %d\n", job.node_idx);
    // 初始 1 -> 0, 不會阻塞
    // 但若worker2來wait, 0 -> -1, block
    sem_wait(&job_queue_mutex);
    // 可以進入critical section
    if (job_queue.size >= job_queue.capacity) {
        expand_queue();
    }
    
    job_queue.jobs[job_queue.rear] = job;
    job_queue.rear = (job_queue.rear + 1) % job_queue.capacity;
    job_queue.size++;
    // 用完把0 -> 1,讓其他worker可以執行
    sem_post(&job_queue_mutex);
    sem_post(&job_available);
}

// 從 queue 取出任務
Job dequeue_job() {
    // printf("dequeue_job\n");
    sem_wait(&job_queue_mutex);
    Job job = job_queue.jobs[job_queue.front];
    job_queue.front = (job_queue.front + 1) % job_queue.capacity;
    job_queue.size--;
    sem_post(&job_queue_mutex);
    return job;
}

// 初始化 queue
void init_queue() {
    job_queue.capacity = 16; 
    job_queue.jobs = (Job *)malloc(job_queue.capacity * sizeof(Job));
    job_queue.size = 0;
    job_queue.front = 0;
    job_queue.rear = 0;
}

// ============================ Completed Queue ============================
typedef struct {
    Job *jobs;
    int capacity;
    int size;
    int front;
    int rear;
} CompletedQueue;

CompletedQueue completed_queue;

void init_completed_queue() {
    completed_queue.capacity = 16;
    completed_queue.jobs = (Job *)malloc(completed_queue.capacity * sizeof(Job));
    completed_queue.size = 0;
    completed_queue.front = 0;
    completed_queue.rear = 0;
}

void expand_completed_queue() {
    int new_capacity = completed_queue.capacity * 2;
    Job *new_jobs = (Job *)malloc(new_capacity * sizeof(Job));
    for (int i = 0; i < completed_queue.size; i++) {
        int idx = (completed_queue.front + i) % completed_queue.capacity;
        new_jobs[i] = completed_queue.jobs[idx];
    }
    free(completed_queue.jobs);
    completed_queue.jobs = new_jobs;
    completed_queue.capacity = new_capacity;
    completed_queue.front = 0;
    completed_queue.rear = completed_queue.size;
}


void enqueue_completed_job(Job job) {
    sem_wait(&completed_queue_mutex);
    if (completed_queue.size >= completed_queue.capacity) {
        expand_completed_queue();
    }
    completed_queue.jobs[completed_queue.rear] = job;
    completed_queue.rear = (completed_queue.rear + 1) % completed_queue.capacity;
    completed_queue.size++;
    sem_post(&completed_queue_mutex);
}

Job dequeue_completed_job() {
    sem_wait(&completed_queue_mutex);
    Job job = completed_queue.jobs[completed_queue.front];
    completed_queue.front = (completed_queue.front + 1) % completed_queue.capacity;
    completed_queue.size--;
    sem_post(&completed_queue_mutex);
    return job;
}



// ============================ Dispatcher ============================
void* dispatcher_job(int count, int *numbers, int worker_count) {
    // init leaf nodes
    int leafStart[8], leafLen[8];
    make_leaf_chunks(count, leafStart, leafLen);
    
    for (int i = 0; i < 8; ++i) {
        node[i].start = leafStart[i];
        node[i].len   = leafLen[i];
        // 派 8 個 bubble
        Job jb = { Job_Bubble, node[i].start, node[i].len, 0, i };
        enqueue_job(jb);
        // printf("創建任務 %d (大小: %d)\n", i, node[i].len);
    }
    
    // 紀錄是否完成
    int done[15] = {0};
    
    while (!done[14]) {
        sem_wait(&job_completed);
        Job fin = dequeue_completed_job();
        done[fin.node_idx] = 1;
        // printf("job_done[%d] = 1\n", fin.node_idx);
        
        // root done
        if (fin.node_idx == 14) break;
        
        // 嘗試觸發 parent merge（用索引規則：0..7→8..11→12..13→14）
        int i = fin.node_idx, parent = -1, L = -1, R = -1;
        if (i < 8)        { parent = 8  + i/2;  L = 2*(i/2)+0; R = 2*(i/2)+1; }
        else if (i < 12)  { parent = 12 + (i-8)/2;  L = 8 + 2*((i-8)/2)+0; R = 8 + 2*((i-8)/2)+1; }
        else              { parent = 14; L = 12; R = 13; }
        
        // 兩個 child 都完成才派
        if (done[L] && done[R] && !done[parent]) {
            node[parent].start = node[L].start;
            node[parent].len   = node[L].len + node[R].len;
            
            Job jm;
            jm.type      = Job_Merge;
            jm.start_idx = node[parent].start;
            jm.lenA      = node[L].len;
            jm.lenB      = node[R].len;
            jm.node_idx  = parent;
            enqueue_job(jm);
            // printf("創建 merge 任務 %d (大小: %d, %d)\n", parent, node[L].len, node[R].len);
        }
    }
    
    // 投遞 poison pill 結束所有 worker
    for (int i = 0; i < worker_count; i++) {
        Job p; memset(&p, 0, sizeof(p)); p.type = Job_Poison; enqueue_job(p);
    }
    return NULL;
}

// ============================ Worker ============================
void* worker_job(void *arg) {
    int *numbers = (int *)arg;
    while (1) {
        sem_wait(&job_available);
        Job job = dequeue_job();
        if (job.type == Job_Poison) {
            break;
        }
        if (job.type == Job_Bubble) {
            // printf("Worker %lu: 開始排序任務 %d (大小: %d)\n", (unsigned long)pthread_self(), job.node_idx, job.lenA);
            bubble_sort(numbers, job.start_idx, job.lenA);
        }else if (job.type == Job_Merge) {
            // printf("Worker %lu: 開始合併任務 %d (大小: %d, %d)\n", (unsigned long)pthread_self(), job.node_idx, job.lenA, job.lenB);
            merge(numbers, job.start_idx, job.lenA, job.lenB);
        }
        // printf("Worker %lu: 完成任務 %d\n", (unsigned long)pthread_self(), job.node_idx);
        enqueue_completed_job(job);
        sem_post(&job_completed);
    }
    // printf("Worker end (tid=%lu)\n", (unsigned long)pthread_self());
    pthread_exit(NULL);
}


int main() {
    FILE_CONTENT content = read_file("input.txt");
    int count = content.count;
    int *original = content.numbers;
    int *numbers_buf = (int*)malloc(count * sizeof(int));

    for (int w = 1; w <= 8; w++) {
        // copy the original array for each round
        memcpy(numbers_buf, original, count * sizeof(int));

        // 重新初始化
        sem_init(&job_available, 0, 0);
        sem_init(&job_completed, 0, 0);
        sem_init(&job_queue_mutex, 0, 1);
        sem_init(&completed_queue_mutex, 0, 1);
        init_queue();
        init_completed_queue();
        pthread_t workers[8];
        for (int i = 0; i < w; i++) {
            pthread_create(&workers[i], NULL, worker_job, (void*)numbers_buf);
        }

        struct timespec ts0, ts1; clock_gettime(CLOCK_MONOTONIC, &ts0);
        dispatcher_job(count, numbers_buf, w);
        for (int i = 0; i < w; i++) pthread_join(workers[i], NULL);
        clock_gettime(CLOCK_MONOTONIC, &ts1);

        // 銷毀 semaphore
        sem_destroy(&job_available);
        sem_destroy(&job_completed);
        sem_destroy(&job_queue_mutex);
        sem_destroy(&completed_queue_mutex);
        double elapsed_ms = (ts1.tv_sec - ts0.tv_sec) * 1000.0 + (ts1.tv_nsec - ts0.tv_nsec) / 1e6;
        char outname[64]; snprintf(outname, sizeof(outname), "output_%d.txt", w);
        write_output(outname, numbers_buf, count);
        printf("worker thread #%d, elapsed %.6f ms\n", w, elapsed_ms);
    }

    free(numbers_buf);
    free(original);
    return 0;
}