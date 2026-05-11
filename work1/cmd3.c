/* printf */
#include <stdio.h>
/* getpid / getppid */
#include <unistd.h>

/* 程序入口 */
int main(void) {
    /* 打印提示信息 */
    printf("Executing cmd3: process info\n");

    /* 打印当前进程 PID */
    printf("PID: %d\n", getpid());

    /* 打印父进程 PID */
    printf("PPID: %d\n", getppid());

    /* 正常结束 */
    return 0;
}