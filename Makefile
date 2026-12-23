CC      ?= cc
CFLAGS  ?= -O2 -g
WARN    := -Wall -Wextra -Wno-unused-parameter
CORE_PK := glib-2.0 gio-2.0 pango gdk-pixbuf-2.0
GUI_PK  := gtk+-3.0 $(CORE_PK)
B       := build
FORBIDDEN := cinnamon\|org\.gnome\|gsettings\|dconf
INC     := -Isrc/core -Isrc/ui

CORE_SRC := $(wildcard src/core/*.c)
CORE_OBJ := $(CORE_SRC:src/%.c=$(B)/%.o)
UI_SRC   := $(wildcard src/ui/*.c)
UI_OBJ   := $(UI_SRC:src/%.c=$(B)/%.o)

all: $(B)/nemactl $(B)/nema-settings $(B)/nema-xsettingsd $(B)/ar.mo

$(B)/ar.mo: po/ar.po
	@mkdir -p $(B)
	msgfmt --check -o $@ $<

$(B)/core/%.o: src/core/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(WARN) $(INC) $(shell pkg-config --cflags $(CORE_PK)) -c $< -o $@
$(B)/cli/%.o: src/cli/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(WARN) $(INC) $(shell pkg-config --cflags $(CORE_PK)) -c $< -o $@
$(B)/ui/%.o: src/ui/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(WARN) $(INC) -DGETTEXT_PACKAGE=\"nema-settings\" $(shell pkg-config --cflags $(GUI_PK)) -c $< -o $@

$(B)/libnemacore.a: $(CORE_OBJ)
	ar rcs $@ $^

$(B)/nemactl: $(B)/cli/nemactl.o $(B)/libnemacore.a
	$(CC) $^ -o $@ $(shell pkg-config --libs $(CORE_PK)) -lm

$(B)/nema-settings: $(UI_OBJ) $(B)/libnemacore.a
	$(CC) $^ -o $@ $(shell pkg-config --libs $(GUI_PK)) -lm

$(B)/nema-xsettingsd: src/xsettings/nema-xsettingsd.c
	$(CC) $(CFLAGS) $(WARN) $< -o $@ $(shell pkg-config --cflags --libs x11 glib-2.0 gio-2.0)

$(B)/test-core: tests/test_core.c $(B)/libnemacore.a
	$(CC) $(CFLAGS) $(WARN) $(INC) $(shell pkg-config --cflags $(CORE_PK)) $< $(B)/libnemacore.a -o $@ $(shell pkg-config --libs $(CORE_PK)) -lm

check: all $(B)/test-core
	$(B)/test-core
	@if grep -rIil '$(FORBIDDEN)' src data PKGBUILD 2>/dev/null; then echo "FAIL: a desktop-environment settings reference crept in"; exit 1; fi
	@echo "independence check: no Cinnamon/GNOME settings references"


clean:
	rm -rf $(B)

.PHONY: all check clean

PREFIX ?= /usr
DESTDIR ?=
install: all
	install -Dm644 $(B)/ar.mo $(DESTDIR)$(PREFIX)/share/locale/ar/LC_MESSAGES/nema-settings.mo
	install -Dm755 $(B)/nema-settings $(DESTDIR)$(PREFIX)/bin/nema-settings
	install -Dm755 $(B)/nemactl $(DESTDIR)$(PREFIX)/bin/nemactl
	install -Dm755 $(B)/nema-xsettingsd $(DESTDIR)$(PREFIX)/bin/nema-xsettingsd
	install -Dm644 data/nema-settings.desktop $(DESTDIR)$(PREFIX)/share/applications/nema-settings.desktop
	install -Dm644 data/autostart/nema-xsettingsd.desktop $(DESTDIR)/etc/xdg/autostart/nema-xsettingsd.desktop
	install -Dm644 data/autostart/nema-settings-apply.desktop $(DESTDIR)/etc/xdg/autostart/nema-settings-apply.desktop
	install -Dm644 docs/CONTRACT.md $(DESTDIR)$(PREFIX)/share/doc/nema-settings/CONTRACT.md

.PHONY: install
