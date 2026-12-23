#include <stdio.h>
#include <stdlib.h>

#include "queue-list.h"

typedef struct Node {
    int val;
    struct Node *next;
} qnode_t;

static qnode_t *first, *last;
queue_state_t queue;

void list_add(int val) {
    qnode_t *node = malloc(sizeof(*node));
    if (!node) {
        perror("malloc");
        exit(EXIT_FAILURE);
    }
    node->val = val;
    node->next = NULL;
    if (last)
        last->next = node;
    else
        first = node;
    last = node;
    queue.count++;
    queue.add_count++;
}

void list_get(int *val) {
    qnode_t *node = first;
    *val = node->val;
    first = node->next;
    if (!first)
        last = NULL;
    free(node);
    queue.count--;
    queue.get_count++;
}

void list_print_stats(void) {
    printf("size=%d attempts(add/get)=%ld/%ld counts(add/get)=%ld/%ld\n",
           queue.count, queue.add_attempts, queue.get_attempts,
           queue.add_count, queue.get_count);
}
