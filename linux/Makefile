CC ?= gcc
CFLAGS ?= -O3 -Wall -Wextra -std=c99
OUT ?= ../screencrag

SRCS = main.c ../core/damage_renderer.c ../core/png_writer.c ../core/settings.c

PKG_CFLAGS := $(shell pkg-config --cflags gtk+-3.0)
PKG_LIBS   := $(shell pkg-config --libs gtk+-3.0) -lm -lz

# Optional Wayland layer-shell support
ifeq ($(shell pkg-config --exists gtk-layer-shell-0 && echo yes),yes)
  PKG_CFLAGS += -DHAVE_GTK_LAYER_SHELL $(shell pkg-config --cflags gtk-layer-shell-0)
  PKG_LIBS   += $(shell pkg-config --libs gtk-layer-shell-0)
endif

ifeq ($(shell pkg-config --exists wayland-client && echo yes),yes)
  PKG_CFLAGS += -DHAVE_WAYLAND $(shell pkg-config --cflags wayland-client)
  PKG_LIBS   += $(shell pkg-config --libs wayland-client)
endif

# Optional X11 RandR + global hotkeys support
ifeq ($(shell pkg-config --exists x11 xrandr && echo yes),yes)
  PKG_CFLAGS += -DHAVE_X11 $(shell pkg-config --cflags x11 xrandr)
  PKG_LIBS   += $(shell pkg-config --libs x11 xrandr)
endif

# Optional StatusNotifierItem tray icon
ifeq ($(shell pkg-config --exists ayatana-appindicator3-0.1 && echo yes),yes)
  PKG_CFLAGS += -DHAVE_AYATANA_APPINDICATOR $(shell pkg-config --cflags ayatana-appindicator3-0.1)
  PKG_LIBS   += $(shell pkg-config --libs ayatana-appindicator3-0.1)
else ifeq ($(shell pkg-config --exists appindicator3-0.1 && echo yes),yes)
  PKG_CFLAGS += -DHAVE_APPINDICATOR $(shell pkg-config --cflags appindicator3-0.1)
  PKG_LIBS   += $(shell pkg-config --libs appindicator3-0.1)
endif

all: $(OUT)

$(OUT): $(SRCS) ../core/damage_renderer.h ../core/settings.h
	$(CC) $(CFLAGS) $(PKG_CFLAGS) -o $@ $(SRCS) $(PKG_LIBS)

clean:
	rm -f $(OUT)

.PHONY: all clean
