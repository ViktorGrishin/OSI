CC = gcc
CFLAGS = -g -O2 -Wall -Wextra -pthread
LDLIBS = -lcrypto

proxy: proxy.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) proxy.c -o proxy $(LDLIBS)

clean:
	rm -f proxy

.PHONY: clean
