#include <errno.h>
#include <semaphore.h>
#include <stdio.h>
#include <stdlib.h>

#include "queue.h"
#include "queue-list.h"

static sem_t lock, slots, items;

static void wait_sem(sem_t *sem) {
    while (sem_wait(sem) == -1) {
        if (errno != EINTR) {
            perror("sem_wait");
            exit(EXIT_FAILURE);
        }
    }
}

void queue_init(int max_count) {
    queue.capacity = max_count;
    if (sem_init(&lock, 0, 1) || sem_init(&slots, 0, max_count) || sem_init(&items, 0, 0)) {
        perror("sem_init");
        exit(EXIT_FAILURE);
    }
}

int queue_add(int val) {
    wait_sem(&slots);
    wait_sem(&lock);
    queue.add_attempts++;
    list_add(val);
    sem_post(&lock);
    sem_post(&items);
    return 1;
}

int queue_get(int *val) {
    wait_sem(&items);
    wait_sem(&lock);
    queue.get_attempts++;
    list_get(val);
    sem_post(&lock);
    sem_post(&slots);
    return 1;
}

void queue_print_stats(void) {
    wait_sem(&lock);
    list_print_stats();
    sem_post(&lock);
}

void queue_destroy(void) {
    sem_destroy(&items);
    sem_destroy(&slots);
    sem_destroy(&lock);
}
