# Makefile for the user-level thread library

# Compiler and flags
CC = gcc
# -g for debugging, -Wall for all warnings, -Werror to treat warnings as errors
# -fno-stack-protector is added because our manual stack manipulation can
# conflict with the compiler's stack canary security feature.
CFLAGS = -g -Wall -Werror -fno-stack-protector

# Source file for the library
SOURCES = threads.c

# Object file for the library
OBJECTS = $(SOURCES:.c=.o)

# Default target: build the library object file
all: $(OBJECTS)

# Rule to compile the thread library
threads.o: threads.c
	$(CC) $(CFLAGS) -c -o $@ $<

# Rule to clean up build files
clean:
	rm -f *.o test_app

.PHONY: all clean