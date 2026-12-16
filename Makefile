# IRONWAVE — build and helper targets
CC ?= gcc
CFLAGS ?= -std=c11 -O2 -Wall -Wextra -Wno-unused-function
RAYLIB_CFLAGS := $(shell pkg-config --cflags raylib)
RAYLIB_LIBS := $(shell pkg-config --libs raylib)

TARGET := build/ironwave
SRC := src/main.c src/font.h

.PHONY: all run clean audio sprites verify-audio verify-sprites

all: $(TARGET)

$(TARGET): $(SRC) | build
	$(CC) $(CFLAGS) $(RAYLIB_CFLAGS) $(SRC) -o $(TARGET) $(RAYLIB_LIBS) -lm

build:
	mkdir -p build

run: $(TARGET)
	./run.sh

# Regenerate the procedural audio pack (numpy + stdlib only).
audio:
	python3 tools/gen_audio.py

# Regenerate all pixel-art PNGs (Pillow).
sprites:
	python3 tools/gen_sprites.py

verify-audio:
	python3 tools/gen_audio.py --verify

verify-sprites:
	python3 tools/verify_sprites.py

clean:
	rm -rf build
