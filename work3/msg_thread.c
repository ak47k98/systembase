/* 标准 I/O：printf / perror / vprintf / fflush */
#include <stdio.h>
/* 标准库：exit / malloc（这里主要用 exit） */
#include <stdlib.h>
/* 字符串：strcmp / strncpy / strcpy / strcspn / sscanf / memset */
#include <string.h>
/* POSIX 线程：pthread_create / pthread_join / pthread_exit */
#include <pthread.h>
/* System V IPC：key_t / ftok */
#include <sys/ipc.h>
/* System V 消息队列：msgget / msgsnd / msgrcv / msgctl */
#include <sys/msg.h>
/* System V 信号量：semget / semop / semctl */
#include <sys/sem.h>
/* 基本类型 */
#include <sys/types.h>
/* POSIX：unistd（部分系统调用、类型） */
#include <unistd.h>
/* errno 错误码 */
#include <errno.h>
/* 可变参数：va_list / va_start / va_end */
#include <stdarg.h>

/* 每条消息文本最大长度 */
#define MSG_SIZE 256

/* main -> sender1 的消息类型 */
#define MT_MAIN_TO_S1   101
/* main -> sender2 的消息类型 */
#define MT_MAIN_TO_S2   102
/* sender1 -> receiver 的消息类型 */
#define MT_S1_TO_RECV   201
/* sender2 -> receiver 的消息类型 */
#define MT_S2_TO_RECV   202
/* receiver -> sender1 的应答类型 */
#define MT_RECV_TO_S1   301
/* receiver -> sender2 的应答类型 */
#define MT_RECV_TO_S2   302

/* 信号量数组下标：用于打印互斥 */
#define SEM_PRINT   0
/* 信号量数组下标：sender1 结束标记（0 未结束，>0 结束） */
#define SEM_S1_STOP 1
/* 信号量数组下标：sender2 结束标记（0 未结束，>0 结束） */
#define SEM_S2_STOP 2

/* System V 消息结构：mtype 必须是 long，mtext 为正文 */
struct msgbuf {
    long mtype;                 /* 消息类型 */
    char mtext[MSG_SIZE];       /* 消息内容 */
};

/* 共享资源：消息队列 ID + 信号量 ID */
typedef struct {
    int msgid;                  /* msgget 得到的消息队列标识 */
    int semid;                  /* semget 得到的信号量集合标识 */
} shared_t;

/* sender 线程参数：用同一个线程函数支持 sender1/sender2 */
typedef struct {
    shared_t *sh;               /* 指向共享资源 */
    int idx;                    /* sender 编号（1 或 2，主要用于理解/调试） */
    long in_type;               /* main 投递到该 sender 的消息类型：101 或 102 */
    long to_recv_type;          /* 该 sender 转发给 receiver 的类型：201 或 202 */
    long reply_type;            /* receiver 回给该 sender 的应答类型：301 或 302 */
    int stop_sem_index;         /* stop 信号量下标：SEM_S1_STOP 或 SEM_S2_STOP */
    const char *name;           /* "sender1" 或 "sender2" */
    const char *end_token;      /* sender1 -> "end1"，sender2 -> "end2" */
} sender_arg_t;

/* 某些系统需要显式定义 semun 用于 semctl */
union semun {
    int val;                    /* SETVAL 用 */
    struct semid_ds *buf;       /* IPC_STAT/IPC_SET 用 */
    unsigned short *array;      /* SETALL/GETALL 用 */
};

/* 对 System V 信号量执行 P/V 操作 */
static void sem_op(int semid, unsigned short sem_num, short sem_op_val) {
    /* sembuf 描述一次操作 */
    struct sembuf op;
    op.sem_num = sem_num;       /* 信号量编号 */
    op.sem_op  = sem_op_val;    /* -1 表示 P，+1 表示 V */
    op.sem_flg = 0;             /* 0 表示默认阻塞行为 */

    /* 执行 semop */
    if (semop(semid, &op, 1) == -1) {
        perror("semop");        /* 输出错误原因 */
        exit(1);                /* 直接退出（示例程序做法） */
    }
}

/* 加锁打印：用 SEM_PRINT 保护终端输出 */
static void print_locked(shared_t *sh, const char *fmt, ...) {
    va_list ap;                         /* 可变参数列表 */

    sem_op(sh->semid, SEM_PRINT, -1);   /* P：进入打印临界区 */

    va_start(ap, fmt);                  /* 初始化可变参数 */
    vprintf(fmt, ap);                   /* 按格式打印 */
    va_end(ap);                         /* 结束可变参数 */
    fflush(stdout);                     /* 立即刷新输出 */

    sem_op(sh->semid, SEM_PRINT, +1);   /* V：退出打印临界区 */
}

/* 安全读取信号量当前值（GETVAL） */
static int sem_getval_safe(int semid, int idx) {
    int v = semctl(semid, idx, GETVAL); /* 读取 semval */
    if (v == -1) {                      /* 失败 */
        perror("semctl(GETVAL)");
        return 0;                       /* 返回 0 作为保守值 */
    }
    return v;                           /* 返回实际值 */
}

/* sender 线程：从 main 收消息，转发给 receiver；exit 触发结束握手 */
void *sender_thread(void *arg) {
    sender_arg_t *cfg = (sender_arg_t *)arg;  /* 转换参数指针 */
    struct msgbuf msg;                         /* 接收 main 消息用 */

    while (1) { /* 循环处理来自 main 的消息 */
        /* 阻塞接收指定类型消息（101 或 102） */
        if (msgrcv(cfg->sh->msgid, &msg, sizeof(msg.mtext), cfg->in_type, 0) == -1) {
            /* 如果队列已被删除，线程退出 */
            if (errno == EIDRM) pthread_exit(NULL);
            perror("msgrcv sender in");
            pthread_exit(NULL);
        }

        /* "__QUIT__" 是主线程下发的强制结束指令 */
        if (strcmp(msg.mtext, "__QUIT__") == 0) {
            /* 标记本 sender 已结束 */
            sem_op(cfg->sh->semid, cfg->stop_sem_index, +1);
            /* 退出线程 */
            pthread_exit(NULL);
        }

        /* out 是要转发给 receiver 的消息 */
        struct msgbuf out;
        out.mtype = cfg->to_recv_type; /* 201 或 202 */

        /* 如果输入是 exit：进入“结束握手”流程 */
        if (strcmp(msg.mtext, "exit") == 0) {
            /* 按要求：sender1 发送 end1，sender2 发送 end2 */
            strncpy(out.mtext, cfg->end_token, MSG_SIZE - 1);
            out.mtext[MSG_SIZE - 1] = '\0';

            /* 发送 end 消息给 receiver */
            if (msgsnd(cfg->sh->msgid, &out, sizeof(out.mtext), 0) == -1) {
                perror("msgsnd sender end");
                pthread_exit(NULL);
            }

            /* 等 receiver 的应答（301 或 302） */
            struct msgbuf reply;
            if (msgrcv(cfg->sh->msgid, &reply, sizeof(reply.mtext), cfg->reply_type, 0) == -1) {
                if (errno != EIDRM) perror("msgrcv sender reply");
                pthread_exit(NULL);
            }

            /* 打印收到的 ack */
            print_locked(cfg->sh, "[%s] received ack: %s\n", cfg->name, reply.mtext);

            /* 标记 sender 结束 */
            sem_op(cfg->sh->semid, cfg->stop_sem_index, +1);

            /* 退出线程 */
            pthread_exit(NULL);
        } else {
            /* 普通消息：直接转发原文本 */
            strncpy(out.mtext, msg.mtext, MSG_SIZE - 1);
            out.mtext[MSG_SIZE - 1] = '\0';

            /* 发送给 receiver */
            if (msgsnd(cfg->sh->msgid, &out, sizeof(out.mtext), 0) == -1) {
                perror("msgsnd sender msg");
                pthread_exit(NULL);
            }
        }
    }
}

/* receiver 线程：打印消息；收到 end1/end2 后回 over1/over2；两个都收到后删除队列退出 */
void *receiver_thread(void *arg) {
    shared_t *sh = (shared_t *)arg; /* 共享资源指针 */
    int got_end1 = 0;               /* 是否收到 end1 */
    int got_end2 = 0;               /* 是否收到 end2 */
    struct msgbuf msg;              /* 接收 sender 消息用 */

    while (1) {
        /*
         * 为避免只盯一种类型：
         * 先非阻塞尝试读 201；如果没有（ENOMSG），再阻塞读 202。
         */
        if (msgrcv(sh->msgid, &msg, sizeof(msg.mtext), MT_S1_TO_RECV, IPC_NOWAIT) == -1) {
            if (errno == ENOMSG) {
                /* 没有 201 则阻塞等待 202 */
                if (msgrcv(sh->msgid, &msg, sizeof(msg.mtext), MT_S2_TO_RECV, 0) == -1) {
                    if (errno == EIDRM) pthread_exit(NULL);
                    perror("msgrcv receiver");
                    pthread_exit(NULL);
                }
            } else if (errno == EIDRM) {
                /* 队列被删除：退出线程 */
                pthread_exit(NULL);
            } else {
                perror("msgrcv receiver");
                pthread_exit(NULL);
            }
        }

        /* 打印收到的消息 */
        print_locked(sh, "[receiver] got: %s\n", msg.mtext);

        /* 如果收到 end1：给 sender1 回 over1 */
        if (strcmp(msg.mtext, "end1") == 0 && !got_end1) {
            struct msgbuf ack = { .mtype = MT_RECV_TO_S1 }; /* 应答类型 301 */
            strncpy(ack.mtext, "over1", MSG_SIZE - 1);      /* 应答内容 */
            ack.mtext[MSG_SIZE - 1] = '\0';                 /* 保证结尾 */
            (void)msgsnd(sh->msgid, &ack, sizeof(ack.mtext), 0); /* 发送应答 */
            got_end1 = 1;                                   /* 标记已收到 */
        }
        /* 如果收到 end2：给 sender2 回 over2 */
        else if (strcmp(msg.mtext, "end2") == 0 && !got_end2) {
            struct msgbuf ack = { .mtype = MT_RECV_TO_S2 }; /* 应答类型 302 */
            strncpy(ack.mtext, "over2", MSG_SIZE - 1);      /* 应答内容 */
            ack.mtext[MSG_SIZE - 1] = '\0';                 /* 保证结尾 */
            (void)msgsnd(sh->msgid, &ack, sizeof(ack.mtext), 0); /* 发送应答 */
            got_end2 = 1;                                   /* 标记已收到 */
        }

        /* 两个结束标记都收到：退出循环 */
        if (got_end1 && got_end2) {
            break;
        }
    }

    /* 删除消息队列（让其他阻塞线程收到 EIDRM 等） */
    if (msgctl(sh->msgid, IPC_RMID, NULL) == -1) {
        perror("msgctl IPC_RMID");
    } else {
        print_locked(sh, "[receiver] queue removed, receiver exit.\n");
    }

    /* 线程退出 */
    pthread_exit(NULL);
}

/* 主线程入口 */
int main(void) {
    /* 生成 IPC key：路径 "." + proj_id 66 */
    key_t key = ftok(".", 66);
    if (key == -1) {
        perror("ftok");
        return 1;
    }

    /* 创建/获取消息队列 */
    int msgid = msgget(key, 0666 | IPC_CREAT);
    if (msgid == -1) {
        perror("msgget");
        return 1;
    }

    /* 创建/获取 3 个信号量（print/stop1/stop2） */
    int semid = semget(key, 3, 0666 | IPC_CREAT);
    if (semid == -1) {
        perror("semget");
        msgctl(msgid, IPC_RMID, NULL);
        return 1;
    }

    /* 初始化信号量值 */
    union semun su;
    su.val = 1; (void)semctl(semid, SEM_PRINT,   SETVAL, su); /* 打印互斥=1 */
    su.val = 0; (void)semctl(semid, SEM_S1_STOP, SETVAL, su); /* sender1 stop=0 */
    su.val = 0; (void)semctl(semid, SEM_S2_STOP, SETVAL, su); /* sender2 stop=0 */

    /* 组装共享对象 */
    shared_t sh = { .msgid = msgid, .semid = semid };

    /* sender1 配置 */
    sender_arg_t s1 = {
        .sh = &sh, .idx = 1,
        .in_type = MT_MAIN_TO_S1, .to_recv_type = MT_S1_TO_RECV,
        .reply_type = MT_RECV_TO_S1, .stop_sem_index = SEM_S1_STOP,
        .name = "sender1", .end_token = "end1"
    };

    /* sender2 配置 */
    sender_arg_t s2 = {
        .sh = &sh, .idx = 2,
        .in_type = MT_MAIN_TO_S2, .to_recv_type = MT_S2_TO_RECV,
        .reply_type = MT_RECV_TO_S2, .stop_sem_index = SEM_S2_STOP,
        .name = "sender2", .end_token = "end2"
    };

    /* 线程句柄 */
    pthread_t th_s1, th_s2, th_r;

    /* 创建 sender1、sender2、receiver 三个线程 */
    if (pthread_create(&th_s1, NULL, sender_thread, &s1) != 0 ||
        pthread_create(&th_s2, NULL, sender_thread, &s2) != 0 ||
        pthread_create(&th_r,  NULL, receiver_thread, &sh) != 0) {
        perror("pthread_create");
        msgctl(msgid, IPC_RMID, NULL);
        semctl(semid, 0, IPC_RMID);
        return 1;
    }

    /* 输出使用说明 */
    print_locked(&sh,
        "Input format: <sender_id> <message>\n"
        "Example: 1 hello\n"
        "         2 world\n"
        "         1 exit\n"
        "         2 exit\n"
        "Type 'quit' to force quit immediately.\n\n");

    /* 输入行缓冲区 */
    char line[MSG_SIZE + 32];

    /* 主输入循环 */
    while (1) {
        /* 输出提示符 */
        print_locked(&sh, "cmd> ");

        /* 读取一行；若 EOF，则当作 quit */
        if (!fgets(line, sizeof(line), stdin)) {
            strcpy(line, "quit\n");
        }

        /* 去掉换行 */
        line[strcspn(line, "\n")] = '\0';

        /* quit：强制退出 */
        if (strcmp(line, "quit") == 0) {
            /* 分别投递给 sender1/sender2 */
            struct msgbuf q1 = { .mtype = MT_MAIN_TO_S1 };
            struct msgbuf q2 = { .mtype = MT_MAIN_TO_S2 };

            /* 写入强制退出标记 */
            strcpy(q1.mtext, "__QUIT__");
            strcpy(q2.mtext, "__QUIT__");

            /* 投递消息 */
            (void)msgsnd(msgid, &q1, sizeof(q1.mtext), 0);
            (void)msgsnd(msgid, &q2, sizeof(q2.mtext), 0);

            /* 打印提示 */
            print_locked(&sh, "[main] force quit.\n");
            break;
        }

        /* 解析 sender_id 与消息文本 */
        int sid = 0;
        char text[MSG_SIZE] = {0};

        /* sscanf：读取整数 + 剩余字符串 */
        if (sscanf(line, "%d %[^\n]", &sid, text) < 2) {
            print_locked(&sh, "[main] invalid. use: 1 hello\n");
            continue;
        }

        /* sender_id 必须是 1 或 2 */
        if (sid != 1 && sid != 2) {
            print_locked(&sh, "[main] sender_id must be 1 or 2.\n");
            continue;
        }

        /* 组装要发给 sender 的消息 */
        struct msgbuf in;
        in.mtype = (sid == 1) ? MT_MAIN_TO_S1 : MT_MAIN_TO_S2;
        strncpy(in.mtext, text, MSG_SIZE - 1);
        in.mtext[MSG_SIZE - 1] = '\0';

        /* 发送消息 */
        if (msgsnd(msgid, &in, sizeof(in.mtext), 0) == -1) {
            perror("msgsnd main");
            break;
        }

        /* 如果两个 sender 都标记结束，则 main 退出输入循环 */
        if (sem_getval_safe(semid, SEM_S1_STOP) > 0 &&
            sem_getval_safe(semid, SEM_S2_STOP) > 0) {
            print_locked(&sh, "[main] sender1 and sender2 done.\n");
            break;
        }
    }

    /* 等待线程结束 */
    pthread_join(th_s1, NULL);
    pthread_join(th_s2, NULL);
    pthread_join(th_r,  NULL);

    /* 删除信号量集合 */
    semctl(semid, 0, IPC_RMID);

    /* 程序结束 */
    return 0;
}