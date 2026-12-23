#pragma once

typedef struct {
    int count;
    int capacity;
    long add_attempts;
    long get_attempts;
    long add_count;
    long get_count;
} queue_state_t;

// Access the state and call these helpers with the queue lock held.
extern queue_state_t queue;
void list_add(int val);
void list_get(int *val);
void list_print_stats(void);
