/* printf / perror */
#include <stdio.h>
/* exit */
#include <stdlib.h>
/* strcpy / strncpy / strcspn */
#include <string.h>
/* ftok */
#include <sys/ipc.h>
/* shmget / shmat / shmdt / shmctl */
#include <sys/shm.h>
/* semget / semop / semctl */
#include <sys/sem.h>
/* types */
#include <sys/types.h>
/* unistd */
#include <unistd.h>

/* 共享内存大小 */
#define SHM_SIZE 1024

/* 信号量下标：互斥 */
#define SEM_MUTEX     0
/* 信号量下标：sender 可写许可（初值 1） */
#define SEM_CAN_WRITE 1
/* 信号量下标：receiver 可读许可（初值 0） */
#define SEM_CAN_READ  2
/* 信号量下标：receiver 应答到达（初值 0） */
#define SEM_ACK       3

/* semctl 需要的联合体（部分系统手动定义） */
union semun {
    int val;                    /* SETVAL 用 */
    struct semid_ds *buf;       /* IPC_STAT/IPC_SET 用 */
    unsigned short *array;      /* SETALL/GETALL 用 */
};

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

/* 去掉换行 */
static void trim_newline(char *s) {
    s[strcspn(s, "\n")] = '\0';
}

/* 程序入口 */
int main(void) {
    /* 生成 key：路径 "." + proj_id=88，sender/receiver 必须一致 */
    key_t key = ftok(".", 88);
    if (key == -1) die("ftok");

    /* 创建/获取共享内存段 */
    int shmid = shmget(key, SHM_SIZE, 0666 | IPC_CREAT);
    if (shmid == -1) die("shmget");

    /* 创建/获取 4 个信号量 */
    int semid = semget(key, 4, 0666 | IPC_CREAT);
    if (semid == -1) {
        perror("semget");
        shmctl(shmid, IPC_RMID, NULL);
        return 1;
    }

    /* 初始化信号量（一次通信：由 sender 初始化） */
    union semun su;
    su.val = 1; (void)semctl(semid, SEM_MUTEX,     SETVAL, su); /* mutex=1 */
    su.val = 1; (void)semctl(semid, SEM_CAN_WRITE, SETVAL, su); /* can_write=1 */
    su.val = 0; (void)semctl(semid, SEM_CAN_READ,  SETVAL, su); /* can_read=0 */
    su.val = 0; (void)semctl(semid, SEM_ACK,       SETVAL, su); /* ack=0 */

    /* 挂载共享内存到本进程地址空间 */
    char *shm = (char *)shmat(shmid, NULL, 0);
    if (shm == (void *)-1) {
        perror("shmat");
        shmctl(shmid, IPC_RMID, NULL);
        semctl(semid, 0, IPC_RMID);
        return 1;
    }

    /* 输入缓冲区 */
    char input[SHM_SIZE];

    /* 提示输入 */
    printf("sender input: ");
    fflush(stdout);

    /* 读取一行输入 */
    if (!fgets(input, sizeof(input), stdin)) {
        strcpy(input, "");
    }

    /* 去掉换行 */
    trim_newline(input);

    /* P(CAN_WRITE)：等待允许写 */
    sem_op(semid, SEM_CAN_WRITE, -1);

    /* P(MUTEX)：进入互斥区 */
    sem_op(semid, SEM_MUTEX, -1);

    /* 把输入拷贝到共享内存 */
    strncpy(shm, input, SHM_SIZE - 1);
    shm[SHM_SIZE - 1] = '\0';

    /* V(MUTEX)：退出互斥区 */
    sem_op(semid, SEM_MUTEX, +1);

    /* V(CAN_READ)：通知 receiver 可读 */
    sem_op(semid, SEM_CAN_READ, +1);

    /* P(ACK)：等待 receiver 写回应答 */
    sem_op(semid, SEM_ACK, -1);

    /* P(MUTEX)：互斥读共享内存 */
    sem_op(semid, SEM_MUTEX, -1);

    /* 打印 receiver 的应答（receiver 会写 "over"） */
    printf("sender got reply: %s\n", shm);

    /* V(MUTEX)：退出互斥区 */
    sem_op(semid, SEM_MUTEX, +1);

    /* 解除共享内存映射 */
    shmdt(shm);

    /* 一次通信：sender 负责删除共享内存 */
    shmctl(shmid, IPC_RMID, NULL);

    /* 一次通信：sender 负责删除信号量集合 */
    semctl(semid, 0, IPC_RMID);

    /* 结束 */
    return 0;
}