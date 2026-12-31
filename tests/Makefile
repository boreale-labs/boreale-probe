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
                  ../source/probe_apps.c ../source/probe_write.c $(LINK)/modules/playguard/core/pure.c $(LINK)/modules/playguard/core/console_info_pure.c ../source/probe_pctl.c ../source/probe_plugin.c ../source/probe_compare.c ../source/probe_display.c ../source/probe_nettest.c ../source/probe_sd.c ../source/probe_share.c ../source/third_party/qrcodegen.c \
                  $(LINK)/source/bl_jread.c $(LINK)/source/bl_link_conf.c \
                  ../source/probe_assets.S $(LINK)/source/bl_kv.c $(LINK)/source/bl_log.c probe/test.c
probe_link_SRC := ../source/probe_link.c probe_link/test.c
probe_update_SRC := ../source/probe_update.c probe_update/test.c
PG       := $(LINK)/modules/playguard
KIT      ?= ../library/boreale-kit/source
probe_write_SRC := ../source/probe_write.c ../source/probe_rescue.c $(PG)/core/pure.c probe_write/test.c
probe_write_INC := -I$(PG) -I$(PG)/core -I$(KIT) -I$(KIT)/core -ffunction-sections -Wl,--gc-sections
probe_INC := $(probe_write_INC)
hbgate_SRC := ../hbgate/hbgate.c hbgate/test.c
hbgate_INC := -I../hbgate
hbicon_SRC := ../hbicon/pack.c hbicon/test.c
hbicon_INC := -I../hbicon
TESTS          := probe probe_link probe_update probe_write hbgate hbicon

.PHONY: test
test: $(addprefix $(OUT)/,$(TESTS))
	@set -e; for t in $^; do $$t; done

# quirc reads the drawn QR codes back: third-party, so built without our warnings.
QUIRC      := $(addprefix third_party/quirc/,quirc.c decode.c identify.c version_db.c)
probe_OBJ  := $(OUT)/quirc.o

$(OUT)/quirc.o: $(QUIRC) Makefile
	@mkdir -p $(OUT)
	$(CC) -std=gnu11 -w -fsanitize=address -DQUIRC_MAX_REGIONS=65534 -fno-omit-frame-pointer -r -nostdlib $(QUIRC) -o $@

.SECONDEXPANSION:
$(addprefix $(OUT)/,$(TESTS)): $(OUT)/%: $$($$*_OBJ) FORCE
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(INC) $($*_INC) -DQUIRC_MAX_REGIONS=65534 -Wa,-I,../assets $($*_SRC) $($*_OBJ) -o $@ -lm

FORCE:
