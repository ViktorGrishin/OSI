#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "mythread.h"

static void *mythread(void *arg) {
    int *value = arg;
    *value = 42;
    return value;
}

int main(void) {
    struct mythread thread = {0};
    int value = 0;
    void *result;

    printf("main [pid=%d, tid=%d]\n", getpid(), gettid());

    int err = mythread_create(&thread, mythread, &value);
    if (err) {
        fprintf(stderr, "main: mythread_create failed: %s\n", strerror(err));
        return 1;
    }
    printf("mythread [tid=%d]\n", thread.tid);

    err = mythread_join(&thread, &result);
    if (err) {
        fprintf(stderr, "main: mythread_join failed: %s\n", strerror(err));
        return 1;
    }

    printf("Result: %d\n", *(int *)result);
    return 0;
}
