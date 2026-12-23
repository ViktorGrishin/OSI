#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "queue.h"
#include "queue-list.h"

static pthread_spinlock_t lock;

void queue_init(int max_count) {
    queue.capacity = max_count;
    int err = pthread_spin_init(&lock, PTHREAD_PROCESS_PRIVATE);
    if (err) {
        fprintf(stderr, "pthread_spin_init: %s\n", strerror(err));
        exit(EXIT_FAILURE);
    }
}

int queue_add(int val) {
    pthread_spin_lock(&lock);
    queue.add_attempts++;
    if (queue.count == queue.capacity) {
        pthread_spin_unlock(&lock);
        return 0;
    }
    list_add(val);
    pthread_spin_unlock(&lock);
    return 1;
}

int queue_get(int *val) {
    pthread_spin_lock(&lock);
    queue.get_attempts++;
    if (queue.count == 0) {
        pthread_spin_unlock(&lock);
        return 0;
    }
    list_get(val);
    pthread_spin_unlock(&lock);
    return 1;
}

void queue_print_stats(void) {
    pthread_spin_lock(&lock);
    list_print_stats();
    pthread_spin_unlock(&lock);
}

void queue_destroy(void) {
    pthread_spin_destroy(&lock);
}
