TARGET = program
CC = gcc
CFLAGS = -g -Wall

all: $(TARGET)

$(TARGET): thread.c
	$(CC) $(CFLAGS) $< -o $@

clean:
	rm -f $(TARGET)

.PHONY: all clean
