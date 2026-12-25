CC ?= clang
CFLAGS ?= -O3 -Wall -Wextra -fobjc-arc
OUT ?= ../screencrag

CORE_SRCS = ../core/damage_renderer.c ../core/png_writer.c ../core/settings.c
FRAMEWORKS = -framework Cocoa -framework CoreGraphics -framework QuartzCore -framework Carbon
LIBS = -lm -lz

all: $(OUT)

$(OUT): main.m $(CORE_SRCS) ../core/damage_renderer.h ../core/settings.h
	$(CC) $(CFLAGS) -o $@ main.m $(CORE_SRCS) $(FRAMEWORKS) $(LIBS)

clean:
	rm -f $(OUT)

.PHONY: all clean
