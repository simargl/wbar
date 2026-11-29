# Simple Makefile for wbar. Needs g++, make, pkg-config, libx11 and imlib2 (dev packages).

CXX      ?= g++
CXXFLAGS ?= -O2 -Wall
PKG_CONFIG ?= pkg-config

PREFIX    ?= /usr
BINDIR    ?= $(PREFIX)/bin
VERSION   ?= dev
# wbar.cfg is copied from here to ~/.wbar on first run
CONFIGDIR ?= /etc/wbar
# wbar looks for $(PIXMAPDIR)/wbar/questionmark.png
PIXMAPDIR ?= /usr/share/pixmaps

PKGS = x11 imlib2 xcomposite xdamage

DEFS = -DPACKAGE_NAME='"wbar"' \
       -DVERSION='"$(VERSION)"' \
       -DDEFAULT_CONFIGDIR='"$(CONFIGDIR)"' \
       -DPIXMAPDIR='"$(PIXMAPDIR)"'

# listed by name, so that files left over from an older version are ignored
SRCS = $(addprefix src/, Main.cc Panel.cc Draw.cc Tasks.cc Menu.cc Tray.cc Canvas.cc \
       Icons.cc Windows.cc Config.cc Apps.cc ClientPid.cc XUtil.cc)
OBJS = $(SRCS:.cc=.o)
DEPS = $(OBJS:.o=.d)

ALL_CXXFLAGS = $(CXXFLAGS) $(DEFS) -Isrc $(shell $(PKG_CONFIG) --cflags $(PKGS)) -MMD -MP
LIBS = $(shell $(PKG_CONFIG) --libs $(PKGS))

all: wbar

wbar: $(OBJS)
	$(CXX) $(LDFLAGS) -o $@ $^ $(LIBS)

%.o: %.cc
	$(CXX) $(CPPFLAGS) $(ALL_CXXFLAGS) -c -o $@ $<

clean:
	$(RM) wbar $(OBJS) $(DEPS)

# default config goes to CONFIGDIR; ~/.wbar is never touched
install: wbar
	install -Dm755 wbar $(DESTDIR)$(BINDIR)/wbar
	install -Dm644 data/wbar.cfg $(DESTDIR)$(CONFIGDIR)/wbar.cfg
	install -Dm644 data/questionmark.png $(DESTDIR)$(PIXMAPDIR)/wbar/questionmark.png

uninstall:
	$(RM) $(DESTDIR)$(BINDIR)/wbar $(DESTDIR)$(CONFIGDIR)/wbar.cfg $(DESTDIR)$(PIXMAPDIR)/wbar/questionmark.png

.PHONY: all clean install uninstall

-include $(DEPS)
