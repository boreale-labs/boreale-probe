# The probe's kaiHEN plugin (Switch 2 only, plugin/main.c). From the root:
#
#   make plugin PLATFORM=switch2
#
# out/plugin/ is what to copy to the root of the SD card:
# kaihen/plugins/{boreale-probe, boreale-rescue}/, each with its .nso,
# toolbox.json and flags/manual.flag.
# Built for kaiHEN 1.0.0 or later. Neither starts with kaiHEN (flags/manual.flag;
# "auto_start": false, which 1.0.0 ignores, is for a card with an older one): the
# probe starts them once the console is up (T24, T41).
ifeq ($(strip $(DEVKITPRO)),)
$(error "Please set DEVKITPRO in your environment. export DEVKITPRO=<path to>/devkitpro")
endif

include $(DEVKITPRO)/libounce/switch2_cpu.mk
SDK     := $(DEVKITPRO)/libounce
PORTLIB := $(DEVKITPRO)/portlibs/switch2
PREFIX  := $(DEVKITPRO)/devkitA64/bin/aarch64-none-elf-

ROOT  := ..
KIT   ?= $(ROOT)/library/boreale-kit/source
LINK  ?= $(ROOT)/library/boreale-link
PG    := $(LINK)/modules/playguard
BUILD := $(ROOT)/build/plugin
PLUGS := $(ROOT)/out/plugin/kaihen/plugins
DIR   := $(PLUGS)/boreale-probe
RDIR  := $(PLUGS)/boreale-rescue
NSO   := $(DIR)/boreale-probe.nso
RNSO  := $(RDIR)/boreale-rescue.nso
PROBE_BUILD ?= 0.0.0

CFILES := main.c probe_plugin.c probe_apps.c probe_display.c probe_text.c probe_pctl.c probe_pctl_nx.c probe_write.c probe_write_nx.c probe_reads_nx.c \
          pctl_ops.c pure.c fw_compat.c rescue.c time_ops.c write_guard.c sysinfo.c sys_platform.c console_info_pure.c \
          bl_kv.c bl_log.c bl_trace.c probe_nettest.c bl_jread.c bl_link_conf.c
VPATH  := . $(ROOT)/source $(PG)/core $(KIT)/core $(LINK)/source
ARCH   := $(SWITCH2_CPU) -mtp=soft -fPIE
CFLAGS := -g -Wall -Wextra -Werror -O2 -ffunction-sections -fdata-sections $(ARCH) -std=gnu11 -D__SWITCH__ -D__SWITCH2__ \
          -I$(SDK)/include -I$(PORTLIB)/include -I$(ROOT)/source -I$(KIT) -I$(KIT)/core -I$(PG) -I$(PG)/core \
          -I$(LINK)/source -DPROBE_VERSION=\"$(PROBE_BUILD)\"
OFILES := $(addprefix $(BUILD)/,$(CFILES:.c=.o))
# libounce_core, not libnx: no mimalloc, whose fixed costs do not fit a plugin's heap.
LDFLAGS := -specs=$(SDK)/switch.specs -g $(ARCH) -Wl,--gc-sections -L$(PORTLIB)/lib -L$(SDK)/lib
LIBS    := -lkaihen_plugin -lounce_core -lm
# The rescue plugin: the same objects, its own main; --gc-sections drops the rest.
ROFILES := $(filter-out $(BUILD)/main.o,$(OFILES)) $(BUILD)/rescue_main.o $(BUILD)/probe_rescue.o

.PHONY: all
all: $(NSO) $(DIR)/toolbox.json $(DIR)/flags/manual.flag $(RNSO) $(RDIR)/toolbox.json $(RDIR)/flags/manual.flag

$(BUILD)/%.o: %.c | $(BUILD)
	$(PREFIX)gcc -MMD -MP $(CFLAGS) -c $< -o $@

$(BUILD)/boreale-probe.elf: $(OFILES)
	$(PREFIX)gcc $(LDFLAGS) $(OFILES) $(LIBS) -o $@

$(NSO): $(BUILD)/boreale-probe.elf | $(DIR)
	$(DEVKITPRO)/tools/bin/elf2nso $< $@

$(DIR)/flags/manual.flag $(RDIR)/flags/manual.flag:
	mkdir -p $(dir $@) && : > $@

$(DIR)/toolbox.json: toolbox.json | $(DIR)
	cp $< $@

$(RDIR)/toolbox.json: rescue/toolbox.json | $(RDIR)
	cp $< $@

$(BUILD)/rescue_main.o: rescue/main.c | $(BUILD)
	$(PREFIX)gcc -MMD -MP $(CFLAGS) -c $< -o $@

$(BUILD)/boreale-rescue.elf: $(ROFILES)
	$(PREFIX)gcc $(LDFLAGS) $(ROFILES) $(LIBS) -o $@

$(RNSO): $(BUILD)/boreale-rescue.elf | $(RDIR)
	$(DEVKITPRO)/tools/bin/elf2nso $< $@

$(BUILD) $(DIR) $(RDIR):
	mkdir -p $@

-include $(OFILES:.o=.d) $(ROFILES:.o=.d)
