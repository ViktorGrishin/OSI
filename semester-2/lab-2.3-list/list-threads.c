#define _GNU_SOURCE
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#if defined(USE_spin)
typedef pthread_spinlock_t lock_t;
#define LOCK_INIT(lock) pthread_spin_init(lock, PTHREAD_PROCESS_PRIVATE)
#define LOCK_DESTROY pthread_spin_destroy
#define READ_LOCK pthread_spin_lock
#define WRITE_LOCK pthread_spin_lock
#define UNLOCK pthread_spin_unlock
#elif defined(USE_rwlock)
typedef pthread_rwlock_t lock_t;
#define LOCK_INIT(lock) pthread_rwlock_init(lock, NULL)
#define LOCK_DESTROY pthread_rwlock_destroy
#define READ_LOCK pthread_rwlock_rdlock
#define WRITE_LOCK pthread_rwlock_wrlock
#define UNLOCK pthread_rwlock_unlock
#else
typedef pthread_mutex_t lock_t;
#define LOCK_INIT(lock) pthread_mutex_init(lock, NULL)
#define LOCK_DESTROY pthread_mutex_destroy
#define READ_LOCK pthread_mutex_lock
#define WRITE_LOCK pthread_mutex_lock
#define UNLOCK pthread_mutex_unlock
#endif

typedef struct Node {
    char value[100];
    struct Node *next;
    lock_t lock;
} Node;

enum { ASC, DESC, EQUAL, WORKERS };

static Node head;  // фиктивный узел перед первой строкой
static atomic_ulong passes[WORKERS], swaps[WORKERS];
static int last_matches[WORKERS];
static atomic_bool stop;

static void check(int err) {
    if (err) {
        fprintf(stderr, "%s\n", strerror(err));
        exit(EXIT_FAILURE);
    }
}

static void list_init(int size) {
    unsigned int seed = 1;
    Node *last = &head;
    check(LOCK_INIT(&head.lock));
    for (int i = 0; i < size; i++) {
        Node *node = malloc(sizeof(*node));
        if (!node) {
            perror("malloc");
            exit(EXIT_FAILURE);
        }
        int len = rand_r(&seed) % 99 + 1;
        memset(node->value, 'a', len);
        node->value[len] = '\0';
        node->next = NULL;
        check(LOCK_INIT(&node->lock));
        last->next = node;
        last = node;
    }
}

static void list_destroy(void) {
    Node *node = head.next;
    while (node) {
        Node *next = node->next;
        check(LOCK_DESTROY(&node->lock));
        free(node);
        node = next;
    }
    check(LOCK_DESTROY(&head.lock));
}

static int list_size_ok(int size) {
    Node *node = head.next;
    for (int i = 0; i < size; i++) {
        if (!node)
            return 0;
        node = node->next;
    }
    return node == NULL;
}

static int count_pairs(int rule) {
    int count = 0;
    Node *left = &head;
    check(READ_LOCK(&left->lock));
    Node *right = left->next;
    check(READ_LOCK(&right->lock));
    check(UNLOCK(&left->lock));
    left = right;

    while ((right = left->next) != NULL) {
        check(READ_LOCK(&right->lock));
        size_t a = strlen(left->value);
        size_t b = strlen(right->value);
        if ((rule == ASC && a < b) || (rule == DESC && a > b) ||
            (rule == EQUAL && a == b))
            count++;
        check(UNLOCK(&left->lock));
        left = right;
    }
    check(UNLOCK(&left->lock));
    return count;
}

static void swap_pairs(int id, unsigned int *seed) {
    Node *prev = &head;
    check(WRITE_LOCK(&prev->lock));
    Node *left = prev->next;
    check(WRITE_LOCK(&left->lock));

    Node *right;
    while ((right = left->next) != NULL) {
        check(WRITE_LOCK(&right->lock));
        if (rand_r(seed) % 10 == 0) {
            left->next = right->next;
            right->next = left;
            prev->next = right;
            atomic_fetch_add(&swaps[id], 1);
            // Сохраняем left и right в текущем порядке списка.
            Node *tmp = left;
            left = right;
            right = tmp;
        }
        check(UNLOCK(&prev->lock));
        prev = left;
        left = right;
    }
    check(UNLOCK(&left->lock));
    check(UNLOCK(&prev->lock));
}

static void *reader(void *arg) {
    int id = *(int *)arg;
    while (!atomic_load(&stop)) {
        last_matches[id] = count_pairs(id);
        atomic_fetch_add(&passes[id], 1);
    }
    return NULL;
}

static void *writer(void *arg) {
    int id = *(int *)arg;
    unsigned int seed = id + 1;
    while (!atomic_load(&stop))
        swap_pairs(id, &seed);
    return NULL;
}

static void print_stats(void) {
    printf("passes(asc/desc/equal)=%lu/%lu/%lu swaps=%lu/%lu/%lu\n",
           atomic_load(&passes[ASC]), atomic_load(&passes[DESC]),
           atomic_load(&passes[EQUAL]), atomic_load(&swaps[0]),
           atomic_load(&swaps[1]), atomic_load(&swaps[2]));
    fflush(stdout);
}

static int read_number(const char *arg, int min) {
    char *end;
    errno = 0;
    long number = strtol(arg, &end, 10);
    if (errno == ERANGE || end == arg || *end != '\0' || number < min || number > INT_MAX) {
        fprintf(stderr, "Invalid number: %s\n", arg);
        exit(EXIT_FAILURE);
    }
    return number;
}

int main(int argc, char **argv) {
    if (argc != 2 && argc != 3) {
        fprintf(stderr, "Usage: %s size [seconds]\n", argv[0]);
        return EXIT_FAILURE;
    }
    int size = read_number(argv[1], 1);
    int seconds = argc == 3 ? read_number(argv[2], 0) : 0;
    list_init(size);

    pthread_t readers[WORKERS], writers[WORKERS];
    int ids[WORKERS] = {ASC, DESC, EQUAL};
    for (int i = 0; i < WORKERS; i++) {
        check(pthread_create(&readers[i], NULL, reader, &ids[i]));
        check(pthread_create(&writers[i], NULL, writer, &ids[i]));
    }

    for (;;) {
        sleep(1);
        if (seconds > 0 && --seconds == 0)
            break;
        print_stats();
    }

    atomic_store(&stop, 1);
    for (int i = 0; i < WORKERS; i++) {
        check(pthread_join(readers[i], NULL));
        check(pthread_join(writers[i], NULL));
    }
    print_stats();
    printf("last matches(asc/desc/equal)=%d/%d/%d\n",
           last_matches[ASC], last_matches[DESC], last_matches[EQUAL]);
    if (!list_size_ok(size)) {
        fprintf(stderr, "Invalid list size or cycle\n");
        return EXIT_FAILURE;
    }
    list_destroy();
    puts("LIST OK");
    return 0;
}
