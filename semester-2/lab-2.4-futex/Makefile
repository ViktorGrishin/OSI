CC = gcc
CFLAGS = -g -Wall -Wextra -pthread
PROGRAMS = spin mutex

all: $(PROGRAMS)

$(PROGRAMS): %: main.c
	$(CC) $(CFLAGS) -DUSE_$@ main.c -o $@

clean:
	rm -f $(PROGRAMS)

.PHONY: all clean
