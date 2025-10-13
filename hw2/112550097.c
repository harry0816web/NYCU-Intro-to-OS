#include <stdio.h>
#include <stdlib.h>
#include <unistd.h> // for ftruncate()/ POSIX functions(sleep(), fork(), pipe(), etc.)
#include <sys/wait.h> // for wait() function
#include <sys/stat.h> // for file operations(open(), close(), etc.)
#include <fcntl.h> // for file control operations(open(), O_*flags, etc.)
#include <sys/stat.h> // for file control operations(mode constants, 0***, etc.)
#include <sys/mman.h> // for memory mapping(mmap(), shm_unlink(), etc.)
#include <stdint.h> // for uint32_t

// record execution time
#include <sys/time.h> // for gettimeofday() function
#include <string.h> // for memset


int main(){
    printf("Input the matrix dimension: ");
    unsigned int dimension;
    scanf("%u", &dimension);
    printf("\n");
    // Define the size of the shared memory object
    size_t size = dimension * dimension * sizeof(uint32_t);

    // Create a shared memory object
    const char *SHM_NAME = "shared_memory";
    // create a shared memory object with name SHM_NAME
    // if not exists, create it with mode 0666
    int shm_fd = shm_open(SHM_NAME, O_CREAT | O_RDWR, 0666);
    // truncate the shared memory object to the size
    ftruncate(shm_fd, size);

    // prepared A matrix
    uint32_t **A = (uint32_t **)malloc(dimension * sizeof(uint32_t *));
    for (int i = 0; i < dimension; i++){
        A[i] = (uint32_t *)malloc(dimension * sizeof(uint32_t));
    }
    uint32_t cnt = 0;
    for (int i = 0; i < dimension; i++){
        for (int j = 0; j < dimension; j++){
            A[i][j] = cnt++;
        }
    }

    // calculate under parallel process from 1 -> 16
    for (int i = 1; i <= 16; i++){
        if(i == 1){
            printf("Multiplying matrices using %d process\n", i);
        } else {
            printf("Multiplying matrices using %d processes\n", i);
        }
        uint32_t checksum = 0;
        // record execution time
        struct timeval start, end;
        gettimeofday(&start, NULL);
        //do something

        if(i == 1){
            int *C = (int *)mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd, 0);
            if (C == MAP_FAILED){
                perror("mmap failed");
                exit(1);
            }
            // reset output matrix
            memset(C, 0, size);
            for(int j = 0;j < (int)dimension;j ++){
                for(int k = 0;k < (int)dimension;k ++){
                    for (int l = 0;l < (int)dimension;l ++){
                        C[j * (int)dimension + k] += A[j][l] * A[l][k];
                    }
                }
            }
            // compute checksum in parent after work
            for(int j = 0;j < (int)dimension;j ++){
                for(int k = 0;k < (int)dimension;k ++){
                    checksum += C[j * (int)dimension + k];
                }
            }
            gettimeofday(&end, NULL);
            int sec = end.tv_sec - start.tv_sec;
            int usec = end.tv_usec - start.tv_usec;
            printf("Elapsed time: %f sec, Checksum: %u\n", sec + usec/1000000.0, checksum);
            munmap(C, size);
        }
        else{
            // map shared memory to attach them to the process
            int *C = (int *)mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd, 0);
            if (C == MAP_FAILED){
                perror("mmap failed");
                exit(1);
            }
            // reset output matrix once per iteration (in shared memory)
            memset(C, 0, size);

            // create i-1 child processes
            int process_index = 0;
            int is_parent = 1;
            for(int j = 0; j < i - 1; j++){
                pid_t pid = fork();
                if(pid < 0){
                    perror("fork failed");
                    exit(1);
                }
                if(pid == 0){
                    // child process: assign unique process index j+1 
                    process_index = j + 1;
                    is_parent = 0;
                    // break to avoid further forking
                    break;
                }
                // parent continues loop to create remaining children
            }

            // parent + i-1 children compute only parts of the matrix
            int row_start = (process_index * dimension) / i;
            int row_end = ((process_index + 1) * dimension) / i; // exclusive
            for(int r = row_start; r < row_end; r++){
                for(int c = 0; c < dimension; c++){
                    for (int l = 0;l < dimension;l ++){
                        C[r * dimension + c] += A[r][l] * A[l][c];
                    }
                }
            }

            if(is_parent){
                // wait for all children
                for(int j = 0; j < i - 1; j++){
                    int status = 0;
                    wait(&status);
                }
                // compute checksum only in parent to avoid races/double counting
                for(int r = 0; r < dimension; r++){
                    for(int c = 0; c < dimension; c++){
                        checksum += C[r * dimension + c];
                    }
                }

            } else {
                // child done; unmap and exit
                munmap(C, size);
                exit(0);
            }
            
            // record execution time
            gettimeofday(&end, NULL);
            int sec = end.tv_sec - start.tv_sec;
            int usec = end.tv_usec - start.tv_usec;
            //Elapsed time: 5.814723sec, Checksum: 561324032
            printf("Elapsed time: %f sec, Checksum: %u\n", sec + usec/1000000.0, checksum);

            // parent can unmap after printing; children already unmapped
            if(is_parent){
                munmap(C, size);
            }
        }
    }
    // Cleanup
    shm_unlink("shared_memory");
    // free A
    for (int i = 0; i < dimension; i++){
        free(A[i]);
    }
    free(A);
}
