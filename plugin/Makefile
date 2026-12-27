# The probe's kaiHEN plugin (Switch 2 only, plugin/main.c). From the root:
#
#   make plugin PLATFORM=switch2
#
# out/plugin/ is what to copy to the root of the SD card:
# kaihen/plugins/{boreale-probe.nso, boreale-rescue.nso} and
# kaihen/plugins/boreale-probe/{toolbox.json, flags/manual.flag}.
# The .nso sit at the top of kaihen/plugins/: kaiHEN up to 20261201.1 (and the
# SeanHeuc fork up to 20261208.1) loads nothing else. A newer one moves each into
# the folder of its name, where the probe's is kept from starting at boot by
# "auto_start": false (SeanHeuc 20261219.1) or by manual.flag (upstream's main).
# An older one starts it too, and it leaves alone a card without its request.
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
NSO   := $(PLUGS)/boreale-probe.nso
FLAG  := $(PLUGS)/boreale-probe/flags/manual.flag
RNSO  := $(PLUGS)/boreale-rescue.nso
PROBE_BUILD ?= 0.0.0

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
all: $(NSO) $(FLAG) $(PLUGS)/boreale-probe/toolbox.json $(RNSO)

$(BUILD)/%.o: %.c | $(BUILD)
	$(PREFIX)gcc -MMD -MP $(CFLAGS) -c $< -o $@

$(BUILD)/boreale-probe.elf: $(OFILES)
	$(PREFIX)gcc $(LDFLAGS) $(OFILES) $(LIBS) -o $@

$(NSO): $(BUILD)/boreale-probe.elf | $(PLUGS)
	$(DEVKITPRO)/tools/bin/elf2nso $< $@

$(FLAG): | $(PLUGS)
	mkdir -p $(dir $@) && : > $@

$(PLUGS)/boreale-probe/toolbox.json: toolbox.json | $(FLAG)
	cp $< $@

$(BUILD)/rescue_main.o: rescue/main.c | $(BUILD)
	$(PREFIX)gcc -MMD -MP $(CFLAGS) -c $< -o $@

$(BUILD)/boreale-rescue.elf: $(ROFILES)
	$(PREFIX)gcc $(LDFLAGS) $(ROFILES) $(LIBS) -o $@

$(RNSO): $(BUILD)/boreale-rescue.elf | $(PLUGS)
	$(DEVKITPRO)/tools/bin/elf2nso $< $@

$(BUILD) $(PLUGS):
	mkdir -p $@

-include $(OFILES:.o=.d) $(ROFILES:.o=.d)
