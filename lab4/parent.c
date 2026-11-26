#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <semaphore.h>

#define MAX_LEN   4096
#define THRESHOLD 10
#define SHM_NAME  "/lab4_shm"
#define SHM_SIZE  65536
#define E1 "/l4_e1"
#define F1 "/l4_f1"
#define E2 "/l4_e2"
#define F2 "/l4_f2"

typedef struct {
    int len1;
    int len2;
    char buf1[MAX_LEN];
    char buf2[MAX_LEN];
} SharedData;

int main(void) {
    char file1[256], file2[256];

    printf("Файл для child1: ");
    fflush(stdout);
    if (fgets(file1, sizeof(file1), stdin) == NULL) {
        perror("fgets");
        return 1;
    }
    file1[strcspn(file1, "\n")] = '\0';

    printf("Файл для child2: ");
    fflush(stdout);
    if (fgets(file2, sizeof(file2), stdin) == NULL) {
        perror("fgets");
        return 1;
    }
    file2[strcspn(file2, "\n")] = '\0';

    int shm_fd = shm_open(SHM_NAME, O_CREAT | O_RDWR, 0666);
    if (shm_fd < 0) {
        perror("shm_open");
        return 1;
    }
    if (ftruncate(shm_fd, SHM_SIZE) < 0) {
        perror("ftruncate");
        close(shm_fd);
        shm_unlink(SHM_NAME);
        return 1;
    }

    SharedData *shm = mmap(NULL, SHM_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd, 0);
    if (shm == MAP_FAILED) {
        perror("mmap");
        close(shm_fd);
        shm_unlink(SHM_NAME);
        return 1;
    }
    close(shm_fd);
    memset(shm, 0, sizeof(SharedData));

    sem_unlink(E1);
    sem_unlink(F1);
    sem_unlink(E2);
    sem_unlink(F2);

    sem_t *e1 = sem_open(E1, O_CREAT | O_EXCL, 0666, 1);
    sem_t *f1 = sem_open(F1, O_CREAT | O_EXCL, 0666, 0);
    sem_t *e2 = sem_open(E2, O_CREAT | O_EXCL, 0666, 1);
    sem_t *f2 = sem_open(F2, O_CREAT | O_EXCL, 0666, 0);
    if (e1 == SEM_FAILED || f1 == SEM_FAILED || e2 == SEM_FAILED || f2 == SEM_FAILED) {
        perror("sem_open");
        sem_unlink(E1);
        sem_unlink(F1);
        sem_unlink(E2);
        sem_unlink(F2);
        munmap(shm, SHM_SIZE);
        shm_unlink(SHM_NAME);
        return 1;
    }

    pid_t pid1 = fork();
    if (pid1 < 0) {
        perror("fork child1");
        return 1;
    }
    if (pid1 == 0) {
        char *argv[] = {"./child1", file1, NULL};
        char *envp[] = {NULL};
        execve("./child1", argv, envp);
        perror("execve child1");
        _exit(1);
    }

    pid_t pid2 = fork();
    if (pid2 < 0) {
        perror("fork child2");
        return 1;
    }
    if (pid2 == 0) {
        char *argv[] = {"./child2", file2, NULL};
        char *envp[] = {NULL};
        execve("./child2", argv, envp);
        perror("execve child2");
        _exit(1);
    }

    printf("\nВводите строки:\n");
    char buf[MAX_LEN];
    while (fgets(buf, sizeof(buf), stdin) != NULL) {
        size_t len = strlen(buf);
        if (len > 0 && buf[len - 1] == '\n') {
            buf[len - 1] = '\0';
            len--;
        }

        if ((int)len > THRESHOLD) {
            sem_wait(e2);
            strncpy(shm->buf2, buf, MAX_LEN - 1);
            shm->buf2[MAX_LEN - 1] = '\0';
            shm->len2 = (int)len;
            sem_post(f2);
        } else {
            sem_wait(e1);
            strncpy(shm->buf1, buf, MAX_LEN - 1);
            shm->buf1[MAX_LEN - 1] = '\0';
            shm->len1 = (int)len;
            sem_post(f1);
        }
    }

    sem_wait(e1);
    shm->len1 = -1;
    sem_post(f1);

    sem_wait(e2);
    shm->len2 = -1;
    sem_post(f2);

    int status;
    waitpid(pid1, &status, 0);
    waitpid(pid2, &status, 0);

    sem_close(e1);
    sem_close(f1);
    sem_close(e2);
    sem_close(f2);
    sem_unlink(E1);
    sem_unlink(F1);
    sem_unlink(E2);
    sem_unlink(F2);

    munmap(shm, SHM_SIZE);
    shm_unlink(SHM_NAME);

    return 0;
}