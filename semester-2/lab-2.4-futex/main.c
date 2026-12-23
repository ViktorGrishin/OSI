#define _GNU_SOURCE
#include <errno.h>
#include <linux/futex.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <unistd.h>

#define THREADS 4
#define N 100000

enum { UNLOCKED, LOCKED, CONTENDED };

_Alignas(4) static uint32_t lock = UNLOCKED;
static int counter;

static int try_lock(void) {
    uint32_t expected = UNLOCKED;
    return __atomic_compare_exchange_n(&lock, &expected, LOCKED, 0,
                                       __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
}

#ifdef USE_spin
static void lock_acquire(void) {
    while (!try_lock())
        continue;
}

static void lock_release(void) {
    __atomic_store_n(&lock, UNLOCKED, __ATOMIC_RELEASE);
}
#else
static void lock_acquire(void) {
    if (try_lock())
        return;

    while (__atomic_exchange_n(&lock, CONTENDED, __ATOMIC_ACQUIRE) != UNLOCKED) {
        if (syscall(SYS_futex, &lock, FUTEX_WAIT_PRIVATE, CONTENDED,
                    NULL, NULL, 0) == -1 && errno != EAGAIN && errno != EINTR) {
            perror("futex wait");
            exit(EXIT_FAILURE);
        }
    }
}

static void lock_release(void) {
    if (__atomic_exchange_n(&lock, UNLOCKED, __ATOMIC_RELEASE) == CONTENDED) {
        if (syscall(SYS_futex, &lock, FUTEX_WAKE_PRIVATE, 1, NULL, NULL, 0) == -1) {
            perror("futex wake");
            exit(EXIT_FAILURE);
        }
    }
}
#endif

static void check(int err) {
    if (err) {
        fprintf(stderr, "%s\n", strerror(err));
        exit(EXIT_FAILURE);
    }
}

static void *worker(void *arg) {
    (void)arg;
    for (int i = 0; i < N; i++) {
        lock_acquire();
        counter++;
        lock_release();
    }
    return NULL;
}

int main(void) {
    pthread_t threads[THREADS];
    for (int i = 0; i < THREADS; i++)
        check(pthread_create(&threads[i], NULL, worker, NULL));
    for (int i = 0; i < THREADS; i++)
        check(pthread_join(threads[i], NULL));

    int expected = THREADS * N;
    printf("counter=%d expected=%d\n", counter, expected);
    if (counter != expected) {
        puts("ERROR");
        return EXIT_FAILURE;
    }
    puts("OK");
    return 0;
}
