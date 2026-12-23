#define _POSIX_C_SOURCE 200809L
#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <netdb.h>
#include <openssl/evp.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <unistd.h>

#define SLOTS 32
#define BLOCK 4096
#define HEADER 16384
#define CACHE_LIMIT (32 * 1024 * 1024)
#define BUCKETS 64
#define DIGEST 16

typedef struct {
    char host[256], port[6], path[2048];
} Target;

enum { EMPTY, LOADING, READY, FAILED, BYPASS, BYPASS_DONE };
typedef struct Entry {
    Target target;
    unsigned char digest[DIGEST];
    struct Entry *next;
    char *data;
    size_t size, capacity;
    uint64_t last_used;
    int state, readers, owner_fd;
    pthread_cond_t changed;
    pthread_rwlock_t data_lock;
} Entry;

static Entry cache[SLOTS];
static Entry *buckets[BUCKETS];
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static size_t cache_capacity;
static uint64_t access_number;

static int send_all(int fd, const char *data, size_t size) {
    while (size > 0) {
        ssize_t n = send(fd, data, size, 0);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            return -1;
        data += n;
        size -= n;
    }
    return 0;
}

static void send_error(int fd, const char *status) {
    char buf[128];
    int n = snprintf(buf, sizeof(buf), "HTTP/1.0 %s\r\nContent-Length: 0\r\nConnection: close\r\n\r\n", status);
    send_all(fd, buf, n);
}

static ssize_t receive(int fd, char *buf, size_t size, int flags) {
    ssize_t n;
    do {
        n = recv(fd, buf, size, flags);
    } while (n < 0 && errno == EINTR);
    return n;
}

// Смотрим в сокет, чтобы забрать заголовки, оставив тело в сокете.
static int read_header(int fd, char *buf) {
    size_t used = 0;
    while (used < HEADER) {
        ssize_t n = receive(fd, buf + used, HEADER - used, MSG_PEEK);
        if (n <= 0)
            break;
        buf[used + n] = '\0';
        char *end = strstr(buf, "\r\n\r\n");
        size_t limit = end ? (size_t)(end - buf) + 4 : used + n;
        while (used < limit) {
            n = receive(fd, buf + used, limit - used, 0);
            if (n <= 0)
                return -1;
            used += n;
        }
        if (end) {
            buf[used] = '\0';
            return (int)used;
        }
    }
    return -1;
}

static int port_number(const char *s) {
    if (!*s || strlen(s) > 5 || s[strspn(s, "0123456789")])
        return -1;
    int n = atoi(s);
    return n > 0 && n <= 65535 ? n : -1;
}

static int parse_url(char *url, Target *t) {
    if (strncmp(url, "http://", 7))
        return -1;
    char *host = url + 7;
    char *path = host + strcspn(host, "/?");
    if (strlen(path) + 2 > sizeof(t->path))
        return -1;
    snprintf(t->path, sizeof(t->path), "%s%s", *path == '/' ? "" : "/", path);
    *path = '\0';
    char *port = strchr(host, ':');
    int number = 80;
    if (port) {
        *port++ = '\0';
        number = port_number(port);
    }
    if (!*host || number < 0 || strlen(host) >= sizeof(t->host))
        return -1;
    size_t i;
    for (i = 0; host[i]; i++)
        t->host[i] = (char)tolower((unsigned char)host[i]);
    t->host[i] = '\0';
    snprintf(t->port, sizeof(t->port), "%hu", (unsigned short)number);
    return 0;
}

static int connect_server(const Target *t) {
    struct addrinfo hints = {.ai_socktype = SOCK_STREAM}, *list;
    if (getaddrinfo(t->host, t->port, &hints, &list))
        return -1;
    int fd = -1;
    for (struct addrinfo *p = list; p; p = p->ai_next) {
        fd = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (fd >= 0 && connect(fd, p->ai_addr, p->ai_addrlen) == 0)
            break;
        if (fd >= 0)
            close(fd);
        fd = -1;
    }
    freeaddrinfo(list);
    return fd;
}

static unsigned int bucket(const unsigned char digest[DIGEST]) {
    return digest[0] % BUCKETS;
}

static int url_digest(const Target *t, unsigned char digest[DIGEST]) {
    char url[sizeof(t->host) + sizeof(t->port) + sizeof(t->path) + 8];
    int n = snprintf(url, sizeof(url), "http://%s:%s%s", t->host, t->port, t->path);
    size_t size;
    return EVP_Q_digest(NULL, "MD5", NULL, url, n, digest, &size) && size == DIGEST;
}

// Таблицу, счётчики и состояние записей защищает общий мьютекс.
static Entry *oldest_entry(void) {
    Entry *oldest = NULL;
    for (int i = 0; i < SLOTS; i++) {
        Entry *e = &cache[i];
        if (e->state == READY && !e->readers &&
            (!oldest || e->last_used < oldest->last_used))
            oldest = e;
    }
    return oldest;
}

static void clear_entry(Entry *e) {
    Entry **link = &buckets[bucket(e->digest)];
    while (*link != e)
        link = &(*link)->next;
    *link = e->next;

    free(e->data);
    cache_capacity -= e->capacity;
    e->data = NULL;
    e->size = e->capacity = 0;
    e->state = EMPTY;
}

static int reserve_buffer(Entry *e, size_t size) {
    pthread_mutex_lock(&lock);
    size_t available = CACHE_LIMIT - cache_capacity;
    for (int i = 0; i < SLOTS && available < size; i++)
        if (cache[i].state == READY && !cache[i].readers)
            available += cache[i].capacity;

    if (size <= available) {
        while (size > CACHE_LIMIT - cache_capacity)
            clear_entry(oldest_entry());
        e->data = malloc(size);
        if (e->data) {
            e->capacity = size;
            cache_capacity += size;
        }
    }
    int reserved = e->data != NULL;
    pthread_mutex_unlock(&lock);
    return reserved;
}

static void publish(Entry *e, const char *buf, size_t n) {
    pthread_mutex_lock(&lock);
    pthread_rwlock_wrlock(&e->data_lock);
    memcpy(e->data + e->size, buf, n);
    e->size += n;
    pthread_rwlock_unlock(&e->data_lock);
    pthread_cond_broadcast(&e->changed);
    pthread_mutex_unlock(&lock);
}

typedef struct {
    char buf[HEADER + 1];
    size_t header;
    uintmax_t length;
    int has_length, cacheable;
} Response;

static int read_response(int fd, Response *r) {
    int header = read_header(fd, r->buf);
    int status;
    char delim;
    if (header < 0 || sscanf(r->buf, "HTTP/1.%*1[01] %3d%c", &status, &delim) != 2 ||
        status < 200 || status > 599 || (delim != ' ' && delim != '\r'))
        return 0;

    r->header = (size_t)header;
    r->cacheable = status == 200;
    char *line = strstr(r->buf, "\r\n") + 2;
    while (*line != '\r') {
        char *end = strstr(line, "\r\n");
        if (!strncasecmp(line, "Content-Length:", 15)) {
            const char *value = line + 15;
            while (*value == ' ' || *value == '\t')
                value++;
            if (r->has_length || *value < '0' || *value > '9')
                return 0;
            char *tail;
            errno = 0;
            r->length = strtoumax(value, &tail, 10);
            if (errno == ERANGE)
                return 0;
            while (*tail == ' ' || *tail == '\t')
                tail++;
            if (tail != end)
                return 0;
            r->has_length = 1;
        }
        if (!strncasecmp(line, "Transfer-Encoding:", 18))
            return 0;
        // Для учебного кэша берём только ответы без специальных правил хранения.
        if (!strncasecmp(line, "Set-Cookie:", 11) ||
            !strncasecmp(line, "Set-Cookie2:", 12) ||
            !strncasecmp(line, "Cache-Control:", 14) ||
            !strncasecmp(line, "Pragma:", 7) ||
            !strncasecmp(line, "Expires:", 8) ||
            !strncasecmp(line, "Vary:", 5))
            r->cacheable = 0;
        line = end + 2;
    }
    if (status == 204 || status == 304) {
        r->has_length = 1;
        r->length = 0;
    }
    return 1;
}

static int open_response(const Target *t, Response *r) {
    int fd = connect_server(t);
    if (fd < 0)
        return -1;

    char request[HEADER];
    int n = snprintf(request, sizeof(request),
        "GET %s HTTP/1.0\r\nHost: %s:%s\r\nConnection: close\r\n\r\n",
        t->path, t->host, t->port);
    if (send_all(fd, request, n) < 0 || !read_response(fd, r)) {
        close(fd);
        return -1;
    }
    return fd;
}

static int forward_part(int client_fd, Entry *e, const char *buf, size_t n) {
    if (e) {
        publish(e, buf, n);
        return 1;
    }
    return send_all(client_fd, buf, n) == 0;
}

static int transfer(int server_fd, int client_fd, Entry *e, Response *r) {
    if (!forward_part(client_fd, e, r->buf, r->header))
        return 0;
    uintmax_t left = r->length;
    while (!r->has_length || left) {
        size_t count = r->has_length && left < BLOCK ? (size_t)left : BLOCK;
        ssize_t n = receive(server_fd, r->buf, count, 0);
        if (n == 0)
            return !r->has_length;
        if (n < 0 || !forward_part(client_fd, e, r->buf, (size_t)n))
            return 0;
        if (r->has_length)
            left -= n;
    }
    return 1;
}

static void forward_direct(int fd, const Target *t) {
    Response response = {0};
    int server_fd = open_response(t, &response);
    if (server_fd < 0) {
        send_error(fd, "502 Bad Gateway");
        return;
    }
    transfer(server_fd, fd, NULL, &response);
    close(server_fd);
}

static void *load(void *arg) {
    Entry *e = arg;
    Response response = {0};
    int fd = open_response(&e->target, &response);
    int state = FAILED;
    if (fd >= 0) {
        if (response.cacheable && response.has_length &&
            response.length <= CACHE_LIMIT - response.header &&
            reserve_buffer(e, response.header + (size_t)response.length)) {
            if (transfer(fd, e->owner_fd, e, &response))
                state = READY;
        } else {
            // Хозяин соединения ждёт, пока загрузчик пишет в его сокет.
            // Остальные клиенты повторяют запрос по своим соединениям.
            pthread_mutex_lock(&lock);
            e->state = BYPASS;
            pthread_cond_broadcast(&e->changed);
            pthread_mutex_unlock(&lock);
            transfer(fd, e->owner_fd, NULL, &response);
            state = BYPASS_DONE;
        }
        close(fd);
    }
    pthread_mutex_lock(&lock);
    e->state = state;
    if (state != READY && !e->readers)
        clear_entry(e);
    pthread_cond_broadcast(&e->changed);
    pthread_mutex_unlock(&lock);
    return NULL;
}

// Поиск, вставка и резервирование слота происходят под одним мьютексом.
static Entry *get_entry(const Target *t, int fd, int *owner) {
    unsigned char digest[DIGEST];
    if (!url_digest(t, digest))
        return NULL;

    pthread_mutex_lock(&lock);
    Entry **chain = &buckets[bucket(digest)];
    for (Entry *e = *chain; e; e = e->next) {
        if (memcmp(digest, e->digest, DIGEST) || strcmp(e->target.host, t->host) ||
            strcmp(e->target.port, t->port) || strcmp(e->target.path, t->path))
            continue;
        if (e->state == READY || e->state == LOADING) {
            e->readers++;
            e->last_used = ++access_number;
            pthread_mutex_unlock(&lock);
            return e;
        }
        pthread_mutex_unlock(&lock);
        return NULL;
    }
    Entry *slot = NULL;
    for (int i = 0; i < SLOTS; i++)
        if (cache[i].state == EMPTY) {
            slot = &cache[i];
            break;
        }
    if (!slot) {
        slot = oldest_entry();
        if (slot)
            clear_entry(slot);
    }
    if (slot) {
        slot->target = *t;
        memcpy(slot->digest, digest, DIGEST);
        slot->next = *chain;
        *chain = slot;
        slot->last_used = ++access_number;
        slot->readers = 1;
        slot->owner_fd = fd;
        slot->state = LOADING;
        pthread_t thread;
        if (pthread_create(&thread, NULL, load, slot) == 0) {
            pthread_detach(thread);
            *owner = 1;
        } else {
            slot->readers = 0;
            clear_entry(slot);
            slot = NULL;
        }
    }
    pthread_mutex_unlock(&lock);
    return slot;
}

static void serve(int fd, Entry *e, const Target *t, int owner) {
    char buf[BLOCK];
    size_t pos = 0;
    int bypass = 0;
    for (;;) {
        pthread_mutex_lock(&lock);
        while ((pos == e->size && e->state == LOADING) || (owner && e->state == BYPASS))
            pthread_cond_wait(&e->changed, &lock);
        size_t n = e->size - pos;
        if (n > BLOCK)
            n = BLOCK;

        int state = e->state;
        if (n)
            pthread_rwlock_rdlock(&e->data_lock);
        pthread_mutex_unlock(&lock);

        if (!n) {
            bypass = !owner && (state == BYPASS || state == BYPASS_DONE);
            if (state == FAILED && pos == 0)
                send_error(fd, "502 Bad Gateway");
            break;
        }
        memcpy(buf, e->data + pos, n);
        pthread_rwlock_unlock(&e->data_lock);
        if (send_all(fd, buf, n) < 0)
            break;
        pos += n;
    }
    pthread_mutex_lock(&lock);
    e->readers--;
    if (!e->readers && (e->state == FAILED || e->state == BYPASS_DONE))
        clear_entry(e);
    pthread_mutex_unlock(&lock);

    if (bypass)
        forward_direct(fd, t);
}

static void *client(void *arg) {
    int fd = (int)(intptr_t)arg;
    char buf[HEADER + 1], method[16], url[2400], version[16], extra;
    Target t;
    if (read_header(fd, buf) > 0)
        *strstr(buf, "\r\n") = '\0';
    else
        buf[0] = '\0';
    if (sscanf(buf, "%15s %2399s %15s %c", method, url, version, &extra) != 3)
        send_error(fd, "400 Bad Request");
    else if (strcmp(method, "GET"))
        send_error(fd, "501 Not Implemented");
    else if ((strcmp(version, "HTTP/1.0") && strcmp(version, "HTTP/1.1")) || parse_url(url, &t))
        send_error(fd, "400 Bad Request");
    else {
        int owner = 0;
        Entry *e = get_entry(&t, fd, &owner);
        if (e)
            serve(fd, e, &t, owner);
        else
            forward_direct(fd, &t);
    }
    close(fd);
    return NULL;
}

int main(int argc, char **argv) {
    int port = argc == 2 ? port_number(argv[1]) : 80;
    if (argc > 2 || port < 0) {
        fprintf(stderr, "Usage: %s [port]\n", argv[0]);
        return 1;
    }
    signal(SIGPIPE, SIG_IGN);
    for (int i = 0; i < SLOTS; i++)
        if (pthread_cond_init(&cache[i].changed, NULL) ||
            pthread_rwlock_init(&cache[i].data_lock, NULL))
            return 1;
    int server = socket(AF_INET, SOCK_STREAM, 0);
    int yes = 1;
    struct sockaddr_in addr = {.sin_family = AF_INET, .sin_port = htons(port),
                               .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    if (server < 0 || setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes)) ||
        bind(server, (struct sockaddr *)&addr, sizeof(addr)) || listen(server, 32)) {
        perror("listen socket");
        return 1;
    }
    for (;;) {
        int fd = accept(server, NULL, NULL);
        if (fd < 0) {
            if (errno == EINTR)
                continue;
            perror("accept");
            return 1;
        }
        pthread_t thread;
        if (pthread_create(&thread, NULL, client, (void *)(intptr_t)fd) == 0)
            pthread_detach(thread);
        else
            close(fd);
    }
}
