#include<stdio.h>
#include<unistd.h>
#include<stdlib.h>
#include<string.h>
#include<sys/wait.h>
#include<fcntl.h>
#include<signal.h>

// process SIGCHLD signal
void sigchld_handler(int sig) {
    // use while to make sure all terminated processes are collected
    while (waitpid(-1, NULL, WNOHANG) > 0);
    // pid=-1 => wait for any child process
    // NULL => don't care about the status
    // WNOHANG => non-blocking
}

typedef struct CMD_INFO{
    char ***argv;
    int input_redirect;
    int output_redirect;
    int pipe;
    int dont_wait;
    int cmd_cnt;
    int i_o_redirect;
} CMD_INFO;

CMD_INFO parse_cmds(char *line){
    CMD_INFO cmd_info;
    cmd_info.pipe = 0;
    cmd_info.dont_wait = 0;
    cmd_info.cmd_cnt = 0;
    cmd_info.i_o_redirect = 0;
    // 初始化 argv 陣列
    cmd_info.argv = malloc(10 * sizeof(char**));  // 最多10個cmd串
    for(int i = 0; i < 10; i++) {
        cmd_info.argv[i] = malloc(100 * sizeof(char*));
    }
    
    int cmd_cnt = 0;
    int cmd_str_cnt = 0;
    char *str = strtok(line, " \t\r\n");
    while(str != NULL){
        if(strcmp(str, "|") == 0){
            cmd_info.pipe = 1;
            cmd_info.argv[cmd_cnt][cmd_str_cnt++] = NULL;
            cmd_cnt++;
            cmd_str_cnt = 0;
        }
        else if(strcmp(str, "&") == 0){
            cmd_info.dont_wait = 1;
                cmd_info.argv[cmd_cnt][cmd_str_cnt++] = NULL;
            break;
        }
        else if(strcmp(str, "<") == 0){ // read from file
            cmd_info.i_o_redirect = 2;
            cmd_info.argv[cmd_cnt][cmd_str_cnt++] = NULL;
            cmd_info.argv[cmd_cnt+1][0] = strtok(NULL, " \t\r\n");
            cmd_cnt++;
            break;
        }
        else if(strcmp(str, ">") == 0){ // write to file
            cmd_info.i_o_redirect = 1;
            cmd_info.argv[cmd_cnt][cmd_str_cnt++] = NULL;
            cmd_info.argv[cmd_cnt+1][0] = strtok(NULL, " \t\r\n");
            cmd_cnt++;
            break;
        }
        else{
            cmd_info.argv[cmd_cnt][cmd_str_cnt++] = str;
        }
        str = strtok(NULL, " \t\r\n");
    }
    // 設定結束標記
    cmd_info.argv[cmd_cnt][cmd_str_cnt] = NULL;
    cmd_info.argv[cmd_cnt + 1] = NULL;
    cmd_info.cmd_cnt = cmd_cnt +1;
    
    return cmd_info;
}

// processs all commands in pipe
void exec_cmd_seq(char ***argv, int cmd_cnt){
    // the pipe num is cmd_cnt - 1
    int pipe_cnt = cmd_cnt - 1;
    // create pipe
    int pipe_fd[pipe_cnt][2];
    for(int p = 0; p < pipe_cnt; p++){
        if(pipe(pipe_fd[p]) < 0){
            perror("pipe_create_error");
            exit(1);
        }
    }

    // process commands
    for(int c = 0; c < cmd_cnt; c++){
        int pipe_in = 0;
        int pipe_out = 0;
        if(c == 0){
            // first one , take stdin and pipe to next one
            pipe_in = STDIN_FILENO;
            pipe_out = pipe_fd[0][1];
        }
        else if(c == cmd_cnt - 1){
            // last one , take input from prev pipe and pipe to stdout
            pipe_in = pipe_fd[c - 1][0];
            pipe_out = STDOUT_FILENO;
        }
        else{
            // middle ones , take input from prev pipe and pipe to next one
            pipe_in = pipe_fd[c - 1][0];
            pipe_out = pipe_fd[c][1];
        }

        // fork a child process
        pid_t pid = fork();
        if(pid < 0){ // fork error
            perror("fork_error");
            exit(1);
        }
        else if(pid == 0){ // child process
            // redirect stdin and stdout to pipe_in and pipe_out
            if(pipe_in != STDIN_FILENO){
                dup2(pipe_in, STDIN_FILENO);
            }
            if(pipe_out != STDOUT_FILENO){
                dup2(pipe_out, STDOUT_FILENO);
            }

            // 關閉其他所有 pipe
            for(int p = 0; p < pipe_cnt; p++){
                close(pipe_fd[p][0]);
                close(pipe_fd[p][1]);
            }
            // 執行第C個cmd串, 傳入argv[C]
            execvp(argv[c][0], argv[c]);
            perror("execvp_error_in_pipe");
            exit(1);
        }
    }

    // 關閉所有 pipe
    for(int p = 0; p < pipe_cnt; p++){
        close(pipe_fd[p][0]);
        close(pipe_fd[p][1]);
    }
    // wait for all child processes
    for(int c = 0; c < cmd_cnt; c++){
        int status;
        wait(&status);
    }
}

int main(){
    // zombie 處理
    // when process is terminated => kernal send SIGCHLD
    signal(SIGCHLD, sigchld_handler);

    while (1) {
        printf(">");
        fflush(stdout);  // 確保 > 立即顯示
        // fgets 讀取一整行
        char line[1000];

        // 空輸入ㄉ部分
        if (fgets(line, sizeof(line), stdin) == NULL) {
            continue;
        }

        // 在fork前處理輸入，這樣才可以處理 & 符號
        CMD_INFO cmd_info = parse_cmds(line);
        char ***argv = cmd_info.argv;
        int input_redirect = cmd_info.input_redirect;
        int output_redirect = cmd_info.output_redirect;
        int pipe = cmd_info.pipe;
        int dont_wait = cmd_info.dont_wait;
        int cmd_cnt = cmd_info.cmd_cnt;
        int i_o_redirect = cmd_info.i_o_redirect;

        // fork 一個子 process 來執行輸入的指令
        pid_t pid = fork();
        // 在這裡會分裂成兩個 process, 父process pid > 0 => 執行else(), 子process pid == 0 => 執行else if()
        if(pid < 0){
            perror("fork_error");
            exit(1);
        }
        else if(pid == 0){
            // 處理 I/O redirection 和 pipe
            if(pipe){
                exec_cmd_seq(argv, cmd_cnt);
            }
            else{
                // 單個命令：處理 I/O redirection
                if(i_o_redirect == 1){  // > filename
                    int fd = open(argv[1][0], O_WRONLY | O_CREAT | O_TRUNC, 0666);
                    dup2(fd, STDOUT_FILENO);
                    close(fd);
                }
                else if(i_o_redirect == 2){  // < filename
                    int fd = open(argv[1][0], O_RDONLY);
                    dup2(fd, STDIN_FILENO);
                    close(fd);
                }
                execvp(argv[0][0], argv[0]);
                perror("execvp_error");
                exit(1);
            }
        }
        else{
            // input end with &, don't wait for it to finish
            if(dont_wait){
                // 背景執行：不等待，SIGCHLD 處理器會自動回收僵屍進程
                continue;
            }

            // 就正常的啊
            // wait for certain pid
            // but don't care whether it's successful or not (status)
            // just wait for it to finish (NULL)
            waitpid(pid, NULL, 0);
        }
    }
    return 0;
}
