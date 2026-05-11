/* printf / fgets / fflush */
#include <stdio.h>
/* exit */
#include <stdlib.h>
/* strcmp / strcspn */
#include <string.h>
/* fork / execl */
#include <unistd.h>
/* wait */
#include <sys/wait.h>

/* 定义输入缓冲区大小 */
#define INPUT_SIZE 100

/* 去掉字符串末尾的 '\n'（如果存在） */
static void trim_newline(char *s) {
    /* strcspn 找到第一个 '\n' 的位置并替换为 '\0' */
    s[strcspn(s, "\n")] = '\0';
}

/* 根据用户输入执行对应程序（在子进程里调用） */
static void exec_by_choice(const char *choice) {
    /* 如果输入是 "1"，执行 cmd1 */
    if (strcmp(choice, "1") == 0) {
        /* execl：执行 ./cmd1；argv[0] 设为 "cmd1"；参数列表以 NULL 结束 */
        execl("./cmd1", "cmd1", (char *)NULL);
    }
    /* 如果输入是 "2"，执行 cmd2 */
    else if (strcmp(choice, "2") == 0) {
        execl("./cmd2", "cmd2", (char *)NULL);
    }
    /* 如果输入是 "3"，执行 cmd3 */
    else if (strcmp(choice, "3") == 0) {
        execl("./cmd3", "cmd3", (char *)NULL);
    }
    /* 不是 1/2/3 则认为不存在命令 */
    else {
        /* 输出错误提示 */
        fprintf(stderr, "Command not found\n");
        /* 子进程退出，返回错误码 1 */
        exit(1);
    }

    /* 如果执行到这里，说明 exec 失败（exec 成功不会返回） */
    perror("exec failed");
    /* 子进程退出 */
    exit(1);
}

/* 主程序入口 */
int main(void) {
    /* 输入缓冲区 */
    char input[INPUT_SIZE];

    /* shell 主循环 */
    while (1) {
        /* 打印提示符 */
        printf("myshell> ");
        /* 立即刷新输出（否则可能被缓冲不显示） */
        fflush(stdout);

        /* 读取一行输入；返回 NULL 表示 EOF 或错误 */
        if (fgets(input, sizeof(input), stdin) == NULL) {
            /* 读不到就退出 shell */
            break;
        }

        /* 去掉末尾换行 */
        trim_newline(input);

        /* 如果用户输入 exit，就退出 shell */
        if (strcmp(input, "exit") == 0) {
            printf("Shell exiting...\n");
            break;
        }

        /* 创建子进程 */
        pid_t pid = fork();

        /* fork 失败 */
        if (pid < 0) {
            perror("fork failed");
            /* 回到循环继续读命令 */
            continue;
        }

        /* pid == 0 表示当前在子进程中 */
        if (pid == 0) {
            /* 子进程执行对应命令（会 exec 或 exit） */
            exec_by_choice(input);
        }
        /* pid > 0 表示当前在父进程中 */
        else {
            /* 父进程等待子进程结束，避免产生僵尸进程 */
            (void)wait(NULL);
        }
    }

    /* shell 正常退出 */
    return 0;
}