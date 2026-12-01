# NYCU Introduction to Operating Systems

Coursework for **Introduction to Operating Systems** at National Yang Ming Chiao Tung University. Each assignment is a C systems-programming exercise touching a different part of the OS: processes, IPC, concurrency, memory, caching, and file systems.

## Assignments

| HW | Topic | What I implemented | What I learned |
| --- | --- | --- | --- |
| [**HW1**](hw1/) | Shell | A command shell with pipes, I/O redirection, and `SIGCHLD` handling | Process creation (`fork`/`execvp`), pipelines, and signals |
| [**HW2**](hw2/) | Parallel matrix | Parallel matrix computation using shared memory via `mmap` | Multi-process IPC and shared-memory coordination |
| [**HW3**](hw3/) | Parallel sort | A multi-threaded sort synchronized with semaphores | POSIX threads and semaphore-based synchronization |
| [**HW4**](hw4/) | Memory allocator | A custom allocator with a best-fit placement strategy | How `malloc`/`free` manage the heap under the hood |
| [**HW5**](hw5/) | Cache replacement | A cache simulator with LRU and clean-first replacement policies | Page/cache replacement and hit-rate trade-offs |
| [**HW6**](hw6/) | File system | A FUSE file system that mounts and reads a tar archive | VFS operations and user-space file systems |
