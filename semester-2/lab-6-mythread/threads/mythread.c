#define _GNU_SOURCE
#include <errno.h>
#include <linux/futex.h>
#include <sched.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "mythread.h"

#define STACK_SIZE (1024 * 1024)

static int thread_start(void *arg) {
    mythread_t thread = arg;
    thread->result = thread->start_routine(thread->arg);
    return 0;
}

int mythread_create(mythread_t thread, void *(*start_routine)(void *), void *arg) {
    if (thread == NULL || thread->stack != NULL || start_routine == NULL) {
        return EINVAL;
    }

    char *stack = mmap(NULL, STACK_SIZE, PROT_READ | PROT_WRITE,
                       MAP_PRIVATE | MAP_ANONYMOUS | MAP_STACK, -1, 0);
    if (stack == MAP_FAILED) {
        return errno;
    }

    thread->start_routine = start_routine;
    thread->arg = arg;
    thread->running = 1;

    int flags = CLONE_VM | CLONE_FS | CLONE_FILES | CLONE_SIGHAND |
                CLONE_THREAD | CLONE_CHILD_CLEARTID;
    int tid = clone(thread_start, stack + STACK_SIZE, flags, thread,
                    NULL, NULL, &thread->running);
    if (tid == -1) {
        int err = errno;
        munmap(stack, STACK_SIZE);
        return err;
    }

    thread->tid = tid;
    thread->stack = stack;
    return 0;
}

int mythread_join(mythread_t thread, void **result) {
    if (thread == NULL || thread->stack == NULL) {
        return EINVAL;
    }

    while (atomic_load_explicit(&thread->running, memory_order_acquire) != 0) {
        if (syscall(SYS_futex, &thread->running, FUTEX_WAIT, 1, NULL) == -1 &&
            errno != EAGAIN && errno != EINTR) {
            return errno;
        }
    }

    if (munmap(thread->stack, STACK_SIZE) == -1) {
        return errno;
    }
    thread->stack = NULL;

    if (result != NULL) {
        *result = thread->result;
    }
    return 0;
}
