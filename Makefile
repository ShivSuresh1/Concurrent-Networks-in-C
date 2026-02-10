# Set the C compiler to `clang`
CC=clang

# Settings to use for the compilation
# You may want to add the flag `-fsanitize=thread` when working on your multithreaded code
CFLAGS=-Wall -Wconversion -g -ggdb3 -pthread

PROGS = controller
OBJS = $(addsuffix .o, $(PROGS))

all: $(PROGS)

ifdef LOG
CFLAGS += -DENABLE_LOG
endif

ifdef RELEASE
CFLAGS += -O3
endif

controller: src/controller.o src/network_utils.o src/station.o 
	"$(CC)" $(CFLAGS) -o $@ $^

src/%.o : src/%.c
	"$(CC)" $(CFLAGS) -c -o $@ $^

.PHONY: clean
clean:
	rm src/*.o $(PROGS) >/dev/null 2>/dev/null || true
