CC = gcc
CFLAGS = -g -Wall -Wextra -pthread
PROGRAMS = spin mutex cond sem

all: $(PROGRAMS)

$(PROGRAMS): %: queue-threads.c queue.c queue-%.c queue.h queue-list.h
	$(CC) $(CFLAGS) queue-threads.c queue.c queue-$@.c -o $@

clean:
	rm -f $(PROGRAMS)

.PHONY: all clean
