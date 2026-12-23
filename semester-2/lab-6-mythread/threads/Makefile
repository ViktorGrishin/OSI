TARGET = program
LIBRARY = libmythread.a

CC = gcc
CFLAGS = -g -Wall

.PHONY: all clean

all: $(TARGET)

$(TARGET): thread.o $(LIBRARY)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ thread.o $(LIBRARY) $(LDLIBS)

$(LIBRARY): mythread.o
	$(AR) rcs $@ $^

thread.o mythread.o: mythread.h

clean:
	$(RM) *.o $(TARGET) $(LIBRARY)
