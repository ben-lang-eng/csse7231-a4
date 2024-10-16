# Define the compiler.
CC = gcc

# Define the cflags for compilation.
CFLAGS = -Wall -Wextra -pedantic -std=gnu99 -pthread

# Define additional flags for debugging purposes.
DEBUG = -g

# Set the default target to compile.
.DEFAULT_GOAL := all 

# Specify which targets do not generate output files.
.PHONY: debug clean

# The debug target will update compile flags then compile uqchessclient. 
debug: CFLAGS += $(DEBUG)
debug: uqchessclient uqchessserver 

# The all target will contain both uqchessclient and uqchessserver.
all: uqchessclient uqchessserver

# Define uqchessclient as the target and list the dependencies.
uqchessclient: uqchessclient.c readline.o

# The recipe for uqchessclient.
	$(CC) $(CFLAGS) $^ -o $@

# Define uqchessserver as the target and list the dependencies.
uqchessserver: uqchessserver.c readline.o

# The recipe for uqchessclient.
	$(CC) $(CFLAGS) $^ -o $@

# Define readline.o as the target and list the dependencies.
readline.o: readline.c readline.h

# The recipe for readline.o
	$(CC) $(CFLAGS) -c readline.c 

# Define clean.
clean:
	rm -f uqchessclient *.o 
	rm -f uqchessserver *.o
