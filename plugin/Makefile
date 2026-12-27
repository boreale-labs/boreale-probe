# The probe's kaiHEN plugin (Switch 2 only, plugin/main.c). From the root:
#
#   make plugin PLATFORM=switch2
#
# out/plugin/ is what to copy to the root of the SD card:
# kaihen/plugins/boreale-probe/{boreale-probe.nso, toolbox.json,
# flags/manual.flag}. manual.flag keeps kaiHEN from starting it at boot.
# kaihen/plugins/boreale-rescue/{boreale-rescue.nso, toolbox.json} has no flag:
# it starts at boot, stays, and does nothing without the RESCUE file
# (rescue/main.c).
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
DIR   := $(ROOT)/out/plugin/kaihen/plugins/boreale-probe
NSO   := $(DIR)/boreale-probe.nso
PROBE_BUILD ?= 0.0.0
RDIR  := $(ROOT)/out/plugin/kaihen/plugins/boreale-rescue
RNSO  := $(RDIR)/boreale-rescue.nso

CFILES := main.c probe_plugin.c probe_apps.c probe_display.c probe_text.c probe_pctl.c probe_pctl_nx.c probe_write.c probe_write_nx.c probe_reads_nx.c \
          pctl_ops.c pure.c fw_compat.c rescue.c time_ops.c write_guard.c sysinfo.c sys_platform.c \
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
all: $(NSO) $(DIR)/toolbox.json $(DIR)/flags/manual.flag $(RNSO) $(RDIR)/toolbox.json

$(BUILD)/%.o: %.c | $(BUILD)
	$(PREFIX)gcc -MMD -MP $(CFLAGS) -c $< -o $@

$(BUILD)/boreale-probe.elf: $(OFILES)
	$(PREFIX)gcc $(LDFLAGS) $(OFILES) $(LIBS) -o $@

$(NSO): $(BUILD)/boreale-probe.elf | $(DIR)
	$(DEVKITPRO)/tools/bin/elf2nso $< $@

$(DIR)/toolbox.json: toolbox.json | $(DIR)
	cp $< $@

$(DIR)/flags/manual.flag: | $(DIR)
	mkdir -p $(DIR)/flags && : > $@

$(BUILD)/rescue_main.o: rescue/main.c | $(BUILD)
	$(PREFIX)gcc -MMD -MP $(CFLAGS) -c $< -o $@

$(BUILD)/boreale-rescue.elf: $(ROFILES)
	$(PREFIX)gcc $(LDFLAGS) $(ROFILES) $(LIBS) -o $@

$(RNSO): $(BUILD)/boreale-rescue.elf | $(RDIR)
	$(DEVKITPRO)/tools/bin/elf2nso $< $@

$(RDIR)/toolbox.json: rescue/toolbox.json | $(RDIR)
	cp $< $@

$(BUILD) $(DIR) $(RDIR):
	mkdir -p $@

-include $(OFILES:.o=.d) $(ROFILES:.o=.d)
