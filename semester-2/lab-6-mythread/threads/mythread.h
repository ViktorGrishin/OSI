#ifndef MYTHREAD_H
#define MYTHREAD_H

#include <stdatomic.h>

typedef struct mythread {
    int tid;
    atomic_int running;
    char *stack;
    void *(*start_routine)(void *);
    void *arg;
    void *result;
} *mythread_t;

int mythread_create(mythread_t thread, void *(*start_routine)(void *), void *arg);
int mythread_join(mythread_t thread, void **result);

#endif
