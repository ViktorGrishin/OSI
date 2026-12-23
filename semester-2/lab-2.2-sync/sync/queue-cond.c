#include <pthread.h>

#include "queue.h"
#include "queue-list.h"

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t not_empty = PTHREAD_COND_INITIALIZER;
static pthread_cond_t not_full = PTHREAD_COND_INITIALIZER;

void queue_init(int max_count) {
    queue.capacity = max_count;
}

int queue_add(int val) {
    pthread_mutex_lock(&lock);
    queue.add_attempts++;
    while (queue.count == queue.capacity)
        pthread_cond_wait(&not_full, &lock);
    list_add(val);
    pthread_cond_signal(&not_empty);
    pthread_mutex_unlock(&lock);
    return 1;
}

int queue_get(int *val) {
    pthread_mutex_lock(&lock);
    queue.get_attempts++;
    while (queue.count == 0)
        pthread_cond_wait(&not_empty, &lock);
    list_get(val);
    pthread_cond_signal(&not_full);
    pthread_mutex_unlock(&lock);
    return 1;
}

void queue_print_stats(void) {
    pthread_mutex_lock(&lock);
    list_print_stats();
    pthread_mutex_unlock(&lock);
}

void queue_destroy(void) {
    pthread_cond_destroy(&not_empty);
    pthread_cond_destroy(&not_full);
    pthread_mutex_destroy(&lock);
}
