/* printf / perror */
#include <stdio.h>
/* exit */
#include <stdlib.h>
/* strcpy */
#include <string.h>
/* ftok */
#include <sys/ipc.h>
/* shmget / shmat / shmdt */
#include <sys/shm.h>
/* semget / semop */
#include <sys/sem.h>
/* types */
#include <sys/types.h>
/* unistd */
#include <unistd.h>

/* 共享内存大小 */
#define SHM_SIZE 1024

/* 信号量下标：互斥 */
#define SEM_MUTEX     0
/* sender 可写许可 */
#define SEM_CAN_WRITE 1
/* receiver 可读许可 */
#define SEM_CAN_READ  2
/* sender 等待应答 */
#define SEM_ACK       3

/* 出错退出 */
static void die(const char *msg) {
    perror(msg);
    exit(1);
}

/* P/V 操作封装 */
static void sem_op(int semid, unsigned short num, short op) {
    struct sembuf sb;           /* 操作描述 */
    sb.sem_num = num;           /* 信号量编号 */
    sb.sem_op  = op;            /* -1 P / +1 V */
    sb.sem_flg = 0;             /* 默认阻塞 */
    if (semop(semid, &sb, 1) == -1) {
        die("semop");
    }
}

/* 程序入口 */
int main(void) {
    /* 生成 key：必须与 sender 使用同样的 ftok 参数 */
    key_t key = ftok(".", 88);
    if (key == -1) die("ftok");

    /* 获取共享内存（若不存在则创建） */
    int shmid = shmget(key, SHM_SIZE, 0666 | IPC_CREAT);
    if (shmid == -1) die("shmget");

    /* 获取信号量集合（若不存在则创建） */
    int semid = semget(key, 4, 0666 | IPC_CREAT);
    if (semid == -1) die("semget");

    /* 挂载共享内存 */
    char *shm = (char *)shmat(shmid, NULL, 0);
    if (shm == (void *)-1) die("shmat");

    /* P(CAN_READ)：等待 sender 写完并通知可读 */
    sem_op(semid, SEM_CAN_READ, -1);

    /* P(MUTEX)：进入互斥区访问 shm */
    sem_op(semid, SEM_MUTEX, -1);

    /* 打印收到的消息 */
    printf("receiver got: %s\n", shm);

    /* 写入应答 */
    strcpy(shm, "over");

    /* V(MUTEX)：退出互斥区 */
    sem_op(semid, SEM_MUTEX, +1);

    /* V(ACK)：通知 sender 应答已写入 */
    sem_op(semid, SEM_ACK, +1);

    /* V(CAN_WRITE)：释放写许可（一次通信可有可无，但保留） */
    sem_op(semid, SEM_CAN_WRITE, +1);

    /* 解除映射 */
    shmdt(shm);

    /* receiver 结束（不删除 IPC 资源，由 sender 删除） */
    return 0;
}