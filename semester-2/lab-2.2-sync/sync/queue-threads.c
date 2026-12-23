#define _GNU_SOURCE
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "queue.h"

#define N 1000000

static int reader_cpu, writer_cpu, delay;

static void check(int err) {
    if (err) {
        fprintf(stderr, "%s\n", strerror(err));
        exit(EXIT_FAILURE);
    }
}

static void set_cpu(int cpu) {
    if (cpu == -1)
        return;
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(cpu, &set);
    check(pthread_setaffinity_np(pthread_self(), sizeof(set), &set));
}

static void *reader(void *arg) {
    (void)arg;
    set_cpu(reader_cpu);
    for (int expected = 0; expected < N; expected++) {
        int val;
        while (!queue_get(&val))
            continue;
        if (val != expected) {
            fprintf(stderr, "ERROR: got %d, expected %d\n", val, expected);
            exit(EXIT_FAILURE);
        }
    }
    return NULL;
}

static void *writer(void *arg) {
    (void)arg;
    set_cpu(writer_cpu);
    for (int i = 0; i < N; i++) {
        while (!queue_add(i))
            continue;
        if (delay && (i + 1) % 100 == 0)
            usleep(1);
        if (i + 1 == N / 2)
            queue_print_stats();
    }
    return NULL;
}

int main(int argc, char **argv) {
    if (argc != 6) {
        fprintf(stderr, "Usage: %s capacity reader_cpu writer_cpu yield delay\n", argv[0]);
        return EXIT_FAILURE;
    }
    int capacity = atoi(argv[1]);
    reader_cpu = atoi(argv[2]);
    writer_cpu = atoi(argv[3]);
    int yield = atoi(argv[4]);
    delay = atoi(argv[5]);
    if (capacity < 1 || reader_cpu < -1 || reader_cpu >= CPU_SETSIZE ||
        writer_cpu < -1 || writer_cpu >= CPU_SETSIZE) {
        fprintf(stderr, "Invalid capacity or CPU\n");
        return EXIT_FAILURE;
    }

    pthread_t r, w;
    queue_init(capacity);
    check(pthread_create(&r, NULL, reader, NULL));
    if (yield)
        sched_yield();
    check(pthread_create(&w, NULL, writer, NULL));
    check(pthread_join(r, NULL));
    check(pthread_join(w, NULL));
    queue_print_stats();
    queue_destroy();
    puts("FIFO OK");
    return 0;
}
