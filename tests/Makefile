# The probe's host tests: `make test` at the root (or `make` here) builds and
# runs them with the sanitizers, the way CI does.
CC      ?= cc
CFLAGS  ?= -std=gnu11 -Wall -Wextra -Wshadow -Werror -fsanitize=address,undefined -fno-omit-frame-pointer \
           -fno-sanitize-recover=undefined
OUT     := ../build/tests
LINK    ?= ../library/boreale-link
INC     := -I. -I../source -I$(LINK)/source

probe_SRC      := ../source/probe_text.c ../source/probe_menu.c ../source/probe_view.c ../source/probe_gfx.c \
                  ../source/probe_font.c ../source/probe_scene.c ../source/probe_journal.c \
                  ../source/probe_apps.c ../source/probe_pctl.c ../source/probe_plugin.c ../source/probe_compare.c ../source/probe_display.c ../source/probe_nettest.c ../source/probe_sd.c \
                  $(LINK)/source/bl_jread.c $(LINK)/source/bl_link_conf.c \
                  ../source/probe_assets.S $(LINK)/source/bl_kv.c $(LINK)/source/bl_log.c probe/test.c
probe_link_SRC := ../source/probe_link.c probe_link/test.c
probe_update_SRC := ../source/probe_update.c probe_update/test.c
TESTS          := probe probe_link probe_update

.PHONY: test
test: $(addprefix $(OUT)/,$(TESTS))
	@set -e; for t in $^; do $$t; done

$(OUT)/%: FORCE
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(INC) -Wa,-I,../assets $($*_SRC) -o $@ -lm

FORCE:
