CC = gcc
CFLAGS = -g -O2 -Wall -Wextra -pthread
PROGRAMS = spin mutex rwlock

all: $(PROGRAMS)

$(PROGRAMS): %: list-threads.c
	$(CC) $(CFLAGS) -DUSE_$@ list-threads.c -o $@

clean:
	rm -f $(PROGRAMS)

.PHONY: all clean
