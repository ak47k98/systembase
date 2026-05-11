/* printf */
#include <stdio.h>
/* time_t / time / ctime */
#include <time.h>

/* 程序入口 */
int main(void) {
    /* 声明一个 time_t 用来存当前时间戳 */
    time_t now;

    /* time(&now)：获取当前时间（秒级时间戳）并写入 now */
    time(&now);

    /* 打印提示信息 */
    printf("Executing cmd2: current time\n");

    /* ctime：把 time_t 转成人类可读字符串（自带换行） */
    printf("Current time: %s", ctime(&now));

    /* 正常结束 */
    return 0;
}