/* 引入标准输入输出头文件：printf / perror */
#include <stdio.h>
/* 引入 POSIX 头文件：execlp */
#include <unistd.h>

/* 程序入口 */
int main(void) {
    /* 提示用户当前要执行的动作 */
    printf("Executing cmd1: ls\n");

    /* 
     * execlp：用 PATH 搜索可执行文件并执行
     * 参数1：程序名（在 PATH 中查找）
     * 参数2：argv[0]（通常也是程序名）
     * 最后必须以 NULL 结束参数列表
     * 成功：不会返回（当前进程映像被替换）
     */
    execlp("ls", "ls", (char *)NULL);

    /* 只有 execlp 失败才会执行到这里：输出失败原因 */
    perror("execlp failed");

    /* 返回非 0 表示出错 */
    return 1;
}