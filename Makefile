CC = gcc
CFLAGS = -std=c11 -O2 -Wall -Wextra -Werror -Wpedantic -Wshadow -Wconversion -D_POSIX_C_SOURCE=200809L -D_DEFAULT_SOURCE
LDLIBS = -lSDL2 -lGL -lm -lz

SRCS = src/sim.c src/render.c src/hud.c src/audio.c src/net.c src/main.c
OBJS = $(SRCS:.c=.o)
TARGET = glnac

.PHONY: all clean test

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LDLIBS)

src/%.o: src/%.c src/glnac.h
	$(CC) $(CFLAGS) -c $< -o $@

test: $(TARGET)
	./$(TARGET) --self-test

clean:
	rm -f $(OBJS) $(TARGET)
