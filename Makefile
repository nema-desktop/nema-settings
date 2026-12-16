CC      ?= cc
CFLAGS  ?= -O2 -g
WARN    := -Wall -Wextra -Wno-unused-parameter
CORE_PK := glib-2.0 gio-2.0 pango gdk-pixbuf-2.0
GUI_PK  := gtk+-3.0 $(CORE_PK)
B       := build
INC     := -Isrc/core -Isrc/ui

CORE_SRC := src/core/nema-core.c src/core/nema-keys-appearance.c
CORE_OBJ := $(CORE_SRC:src/%.c=$(B)/%.o)
UI_SRC   := $(wildcard src/ui/*.c)
UI_OBJ   := $(UI_SRC:src/%.c=$(B)/%.o)

all: $(B)/nemactl $(B)/nema-settings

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

$(B)/test-core: tests/test_core.c $(B)/libnemacore.a
	$(CC) $(CFLAGS) $(WARN) $(INC) $(shell pkg-config --cflags $(CORE_PK)) $< $(B)/libnemacore.a -o $@ $(shell pkg-config --libs $(CORE_PK)) -lm

check: $(B)/test-core
	$(B)/test-core

clean:
	rm -rf $(B)

.PHONY: all check clean
