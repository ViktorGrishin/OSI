#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>
#include <unistd.h>

#define STACK_SIZE (64 * 1024)

typedef struct uthread *uthread_t;

struct uthread {
    ucontext_t context;
    void *(*start_routine)(void *);
    void *arg;
    int finished;
    uthread_t next;
};

static ucontext_t main_context;
static uthread_t first_thread;
static uthread_t last_thread;
static uthread_t current_thread;

static void add_thread(uthread_t thread) {
    thread->next = NULL;
    if (last_thread == NULL) {
        first_thread = thread;
    } else {
        last_thread->next = thread;
    }
    last_thread = thread;
}

static void uthread_start(void) {
    current_thread->start_routine(current_thread->arg);
    current_thread->finished = 1;
}

int uthread_create(uthread_t thread, void *(*start_routine)(void *), void *arg) {
    if (thread == NULL || start_routine == NULL) {
        return EINVAL;
    }

    if (getcontext(&thread->context) == -1) {
        return errno;
    }

    thread->context.uc_stack.ss_sp = malloc(STACK_SIZE);
    if (thread->context.uc_stack.ss_sp == NULL) {
        return errno;
    }
    thread->context.uc_stack.ss_size = STACK_SIZE;
    thread->context.uc_stack.ss_flags = 0;
    // После выхода из uthread_start управление вернётся в uthread_run.
    thread->context.uc_link = &main_context;

    thread->start_routine = start_routine;
    thread->arg = arg;
    thread->finished = 0;
    makecontext(&thread->context, uthread_start, 0);
    add_thread(thread);

    return 0;
}

static void uthread_yield(void) {
    if (swapcontext(&current_thread->context, &main_context) == -1) {
        perror("uthread_yield: swapcontext");
        exit(EXIT_FAILURE);
    }
}

static void uthread_run(void) {
    while (first_thread != NULL) {
        uthread_t thread = first_thread;
        first_thread = thread->next;
        if (first_thread == NULL) {
            last_thread = NULL;
        }

        current_thread = thread;
        if (swapcontext(&main_context, &thread->context) == -1) {
            perror("uthread_run: swapcontext");
            exit(EXIT_FAILURE);
        }

        if (thread->finished) {
            free(thread->context.uc_stack.ss_sp);
        } else {
            add_thread(thread);
        }
    }
    current_thread = NULL;
}

static void *mythread(void *arg) {
    int id = *(int *)arg;

    for (int i = 1; i <= 3; i++) {
        printf("Thread %d [tid=%d]: step %d\n", id, gettid(), i);
        uthread_yield();
    }
    return NULL;
}

int main(void) {
    struct uthread t1, t2;
    int id1 = 1, id2 = 2;

    int err = uthread_create(&t1, mythread, &id1);
    if (err == 0) {
        err = uthread_create(&t2, mythread, &id2);
    }
    if (err) {
        fprintf(stderr, "main: uthread_create failed: %s\n", strerror(err));
        return 1;
    }

    printf("main [tid=%d]: start\n", gettid());
    uthread_run();
    printf("main: all threads finished\n");
    return 0;
}
