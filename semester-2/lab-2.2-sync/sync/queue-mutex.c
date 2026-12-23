#include <pthread.h>

#include "queue.h"
#include "queue-list.h"

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

void queue_init(int max_count) {
    queue.capacity = max_count;
}

int queue_add(int val) {
    pthread_mutex_lock(&lock);
    queue.add_attempts++;
    if (queue.count == queue.capacity) {
        pthread_mutex_unlock(&lock);
        return 0;
    }
    list_add(val);
    pthread_mutex_unlock(&lock);
    return 1;
}

int queue_get(int *val) {
    pthread_mutex_lock(&lock);
    queue.get_attempts++;
    if (queue.count == 0) {
        pthread_mutex_unlock(&lock);
        return 0;
    }
    list_get(val);
    pthread_mutex_unlock(&lock);
    return 1;
}

void queue_print_stats(void) {
    pthread_mutex_lock(&lock);
    list_print_stats();
    pthread_mutex_unlock(&lock);
}

void queue_destroy(void) {
    pthread_mutex_destroy(&lock);
}
