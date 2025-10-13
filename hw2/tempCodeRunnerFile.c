    gettimeofday(&end, NULL);
                int sec = end.tv_sec - start.tv_sec;
                int usec = end.tv_usec - start.tv_usec;
                //Elapsed time: 5.814723sec, Checksum: 561324032
                printf("Elapsed time: %f sec, Checksum: %u\n", sec + usec/1000000.0, checksum);