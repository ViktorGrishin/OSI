#define _GNU_SOURCE
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <string.h>
#include <unistd.h>
#include <sched.h>

#include "queue.h"

#define RED "\033[41m"
#define NOCOLOR "\033[0m"

typedef struct {
	queue_t *q;
	int cpu;
} thread_args_t;

void set_cpu(int n) {
	int err;
	cpu_set_t cpuset;
	pthread_t tid = pthread_self();

	CPU_ZERO(&cpuset);
	CPU_SET(n, &cpuset);

	err = pthread_setaffinity_np(tid, sizeof(cpu_set_t), &cpuset);
	if (err) {
		fprintf(stderr, "set_cpu: cpu %d: %s\n", n, strerror(err));
		exit(EXIT_FAILURE);
	}

	printf("set_cpu: set cpu %d\n", n);
}

void *reader(void *arg) {
	int expected = 0;
	thread_args_t *args = arg;
	queue_t *q = args->q;
	printf("reader [%d %d %d]\n", getpid(), getppid(), gettid());

	set_cpu(args->cpu);

	while (1) {
		int val = -1;
		int ok = queue_get(q, &val);
		if (!ok)
			continue;

		if (expected != val)
			printf(RED"ERROR: get value is %d but expected - %d" NOCOLOR "\n", val, expected);

		expected = val + 1;
	}

	return NULL;
}

void *writer(void *arg) {
	int i = 0;
	thread_args_t *args = arg;
	queue_t *q = args->q;
	printf("writer [%d %d %d]\n", getpid(), getppid(), gettid());

	set_cpu(args->cpu);

	while (1) {
		int ok = queue_add(q, i);
		if (!ok)
			continue;
		i++;
	}

	return NULL;
}

static int read_arg(const char *arg, int min, int max) {
	char *end;
	errno = 0;
	long value = strtol(arg, &end, 10);
	if (errno || end == arg || *end != '\0' || value < min || value > max)
		return -1;
	return (int)value;
}

int main(int argc, char *argv[]) {
	pthread_t reader_tid, writer_tid;
	queue_t *q;
	int err;
	int max_count = 1000000;
	int reader_cpu = 1;
	int writer_cpu = 1;
	int use_yield = 1;

	if (argc == 5) {
		max_count = read_arg(argv[1], 1, INT_MAX);
		reader_cpu = read_arg(argv[2], 0, CPU_SETSIZE - 1);
		writer_cpu = read_arg(argv[3], 0, CPU_SETSIZE - 1);
		use_yield = read_arg(argv[4], 0, 1);
	}
	if ((argc != 1 && argc != 5) || max_count < 0 ||
	    reader_cpu < 0 || writer_cpu < 0 || use_yield < 0) {
		fprintf(stderr, "Usage: %s [queue_size reader_cpu writer_cpu yield]\n", argv[0]);
		return EXIT_FAILURE;
	}

	setvbuf(stdout, NULL, _IOLBF, 0);
	printf("main [%d %d %d]\n", getpid(), getppid(), gettid());

	q = queue_init(max_count);
	thread_args_t reader_args = {q, reader_cpu};
	thread_args_t writer_args = {q, writer_cpu};

	err = pthread_create(&reader_tid, NULL, reader, &reader_args);
	if (err) {
		printf("main: pthread_create() failed: %s\n", strerror(err));
		queue_destroy(q);
		return -1;
	}

	if (use_yield)
		sched_yield();

	err = pthread_create(&writer_tid, NULL, writer, &writer_args);
	if (err) {
		printf("main: pthread_create() failed: %s\n", strerror(err));
		return -1;
	}

	pthread_join(reader_tid, NULL);
	pthread_join(writer_tid, NULL);
	queue_destroy(q);
	return 0;
}
