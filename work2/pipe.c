/* errno（可用于扩展错误判断；这里主要靠 perror） */
#include <errno.h>
/* printf / perror */
#include <stdio.h>
/* exit */
#include <stdlib.h>
/* memset */
#include <string.h>
/* pipe / fork / close / write / read / sleep */
#include <unistd.h>
/* mmap / munmap */
#include <sys/mman.h>
/* wait */
#include <sys/wait.h>
/* sem_t / sem_init / sem_wait / sem_post / sem_destroy */
#include <semaphore.h>

/* 每个子进程写入的消息大小 */
#define MSG_SIZE  1024
/* 子进程数量 */
#define CHILD_NUM 3

/* 出错就打印并退出的辅助函数 */
static void die(const char *msg) {
    perror(msg);   /* 输出系统错误信息 */
    exit(1);       /* 退出程序 */
}

/* 程序入口 */
int main(void) {
    /* fd[0] 读端，fd[1] 写端 */
    int fd[2];

    /* 创建匿名管道 */
    if (pipe(fd) == -1) {
        die("pipe");
    }

    /*
     * 使用 mmap 创建一块共享匿名内存，存放信号量 sem_t
     * MAP_SHARED：父子进程共享
     * MAP_ANONYMOUS：不关联文件
     */
    sem_t *sem = mmap(NULL, sizeof(sem_t),
                      PROT_READ | PROT_WRITE,
                      MAP_SHARED | MAP_ANONYMOUS,
                      -1, 0);

    /* mmap 失败 */
    if (sem == MAP_FAILED) {
        die("mmap");
    }

    /*
     * 初始化信号量：
     * pshared=1 表示可在进程间共享
     * 初值=1 表示互斥锁（一次只允许一个写者）
     */
    if (sem_init(sem, 1, 1) == -1) {
        die("sem_init");
    }

    /* 创建 CHILD_NUM 个子进程 */
    for (int i = 0; i < CHILD_NUM; i++) {
        /* fork */
        pid_t pid = fork();

        /* fork 失败 */
        if (pid < 0) {
            die("fork");
        }

        /* 子进程逻辑 */
        if (pid == 0) {
            /* 子进程不需要读端，关闭读端 */
            close(fd[0]);

            /* 准备写入数据缓冲区 */
            char msg[MSG_SIZE];

            /* 用 'A'+i 填满整个缓冲区，便于区分来自哪个子进程 */
            memset(msg, 'A' + i, sizeof(msg));

            /* 打印等待写入提示 */
            printf("Child %d (PID=%d) waiting to write...\n", i + 1, getpid());

            /* P 操作：进入临界区，确保只有一个子进程写管道 */
            sem_wait(sem);

            /* 打印开始写入提示 */
            printf("Child %d writing...\n", i + 1);

            /* 向管道写入 MSG_SIZE 字节 */
            int bytes = (int)write(fd[1], msg, sizeof(msg));

            /* 打印写入结果 */
            printf("Child %d wrote %d bytes\n", i + 1, bytes);

            /* 睡眠 2 秒，增强并发可观察性（互斥效果更明显） */
            sleep(2);

            /* V 操作：退出临界区，允许下一个子进程写 */
            sem_post(sem);

            /* 关闭写端 */
            close(fd[1]);

            /* 子进程退出（用 _exit 避免刷新父进程缓冲区） */
            _exit(0);
        }
    }

    /* 父进程不需要写端，关闭写端 */
    close(fd[1]);

    /* 等待所有子进程结束 */
    for (int i = 0; i < CHILD_NUM; i++) {
        (void)wait(NULL);
    }

    /* 开始读取提示 */
    printf("\nParent starts reading...\n");

    /* 读缓冲区 */
    char buffer[MSG_SIZE];
    /* 统计总读字节数 */
    int total = 0;
    /* 每次 read 的返回值 */
    int n = 0;

    /* 循环读取：read 返回 >0 表示读取到数据 */
    while ((n = (int)read(fd[0], buffer, sizeof(buffer))) > 0) {
        /* 打印每次读到的字节数 */
        printf("Parent read %d bytes\n", n);
        /* 累加 */
        total += n;
    }

    /* n < 0 表示 read 出错 */
    if (n < 0) {
        die("read");
    }

    /* 输出总字节数 */
    printf("Total bytes read: %d\n", total);

    /* 关闭读端 */
    close(fd[0]);

    /* 销毁信号量 */
    sem_destroy(sem);
    /* 解除映射 */
    munmap(sem, sizeof(sem_t));

    /* 程序结束 */
    return 0;