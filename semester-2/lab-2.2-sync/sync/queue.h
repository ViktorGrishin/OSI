#pragma once

void queue_init(int max_count);
void queue_destroy(void);
int queue_add(int val);
int queue_get(int *val);
void queue_print_stats(void);
