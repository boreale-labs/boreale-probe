# The console probe (docs/guide.md): a homebrew that asks the console
# what PlayGuard needs and writes the answers to the SD card. Two builds of the
# same source:
#
#   make                   out/boreale-probe.nro          for the Switch (libnx, devkitPro)
#   make PLATFORM=switch2  out/boreale-probe-switch2.nro  for the Switch 2 (libounce, ounce-devkit)
#
#   make plugin PLATFORM=switch2   out/plugin/, the kaiHEN plugin (plugin/)
#   make test              the host tests (tests/Makefile), without devkitPro
#
# It links boreale-link's modules and the kit's console helpers (boreale-kit's
# source/core), both submodules of this repository under library/ (KIT and LINK
# point elsewhere when needed).
#
# PROBE_VERSION: the version alone (the NACP's, which holds 15 characters).
# PROBE_BUILD: the full build ("0.4.0-main+a1b2c3d"), on the screen, in the log
# and in the report; the version when it is not given.
ifneq ($(filter-out test clean,$(or $(MAKECMDGOALS),all)),)
ifeq ($(strip $(DEVKITPRO)),)
$(error "Please set DEVKITPRO in your environment. export DEVKITPRO=<path to>/devkitpro")
endif
endif

PLATFORM      ?= switch
PROBE_VERSION ?= 0.0.0
PROBE_BUILD   ?= $(PROBE_VERSION)
KIT           ?= library/boreale-kit/source
LINK          ?= library/boreale-link
PG            := $(LINK)/modules/playguard

TARGET   := boreale-probe
CFILES   := probe_main.c probe_ldn.c probe_link.c probe_text.c probe_menu.c probe_view.c probe_gfx.c probe_font.c \
            probe_scene.c probe_journal.c probe_apps.c probe_plugin.c probe_pctl.c probe_pctl_nx.c probe_write.c probe_rescue.c probe_write_nx.c probe_reads_nx.c probe_compare.c probe_display.c probe_gpu.c probe_update.c probe_net.c probe_nettest.c probe_netcheck.c probe_sd.c probe_share.c qrcodegen.c bl_kv.c \
            bl_jread.c bl_link_conf.c bl_net.c bl_tls.c mqtt_client.c mqtt_packet.c \
            pctl_ops.c pctl_dump.c pure.c fw_compat.c rescue.c time_ops.c \
            write_guard.c sysinfo.c sys_platform.c console_info_pure.c nacp.c nacp_read.c \
            bl_log.c bl_trace.c
VPATH    := source source/third_party $(PG)/core $(KIT)/core $(LINK)/source
INCLUDES := -Isource -I$(KIT) -I$(KIT)/core -I$(PG) -I$(PG)/core -I$(LINK)/source

PREFIX := $(DEVKITPRO)/devkitA64/bin/aarch64-none-elf-
PORTLIB := $(DEVKITPRO)/portlibs/switch

ifeq ($(PLATFORM),switch2)
include $(DEVKITPRO)/libounce/switch2_cpu.mk
SDK      := $(DEVKITPRO)/libounce
ARCH     := $(SWITCH2_CPU) -mtp=soft -fPIE
DEFS     := -D__SWITCH__ -D__SWITCH2__ -I$(DEVKITPRO)/portlibs/switch2/include
LIBPATHS := -L$(DEVKITPRO)/portlibs/switch2/lib -L$(SDK)/lib -L$(PORTLIB)/lib
NRO      := out/$(TARGET)-switch2.nro
# drako3d is deko3d's API on the Switch 2's GPU; uam2 compiles its shaders.
DKLIB    := drako3d
UAM      := $(DEVKITPRO)/tools/bin/uam2
else ifeq ($(PLATFORM),switch)
SDK      := $(DEVKITPRO)/libnx
ARCH     := -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE
DEFS     := -D__SWITCH__
LIBPATHS := -L$(SDK)/lib -L$(PORTLIB)/lib
NRO      := out/$(TARGET).nro
DKLIB    := deko3d
UAM      := $(DEVKITPRO)/tools/bin/uam
else
$(error "PLATFORM is switch or switch2")
endif

BUILD   := build/$(PLATFORM)
OFILES  := $(addprefix $(BUILD)/,$(CFILES:.c=.o)) $(BUILD)/probe_assets.o $(BUILD)/probe_shaders.o
CFLAGS  := -g -Wall -Wextra -Werror -O2 -ffunction-sections -fdata-sections $(ARCH) -std=gnu11 $(DEFS) \
           -I$(SDK)/include -I$(PORTLIB)/include $(INCLUDES) -DPROBE_VERSION=\"$(PROBE_BUILD)\"
LDFLAGS := -specs=$(SDK)/switch.specs -g $(ARCH) -Wl,--gc-sections
LIBS    := -lcurl -lzstd -lz -l$(DKLIB) -lnx -lm

.PHONY: all test clean plugin hbgate hbicon
all: $(NRO)

# The kaiHEN plugin (plugin/Makefile), shipped apart from the .nro.
plugin:
ifneq ($(PLATFORM),switch2)
	$(error "the plugin is for PLATFORM=switch2 only")
endif
	$(MAKE) -C plugin PROBE_BUILD="$(PROBE_BUILD)"

test:
	$(MAKE) -C tests

# A PIN in front of kaiHEN's homebrew menu, a console trial (hbgate/), apart
# from the probe: out/hbgate/boreale-hbgate.nro, in no release.
HBGATE := out/hbgate/boreale-hbgate.nro
hbgate:
ifneq ($(PLATFORM),switch2)
	$(error "the homebrew menu gate is for PLATFORM=switch2 only")
endif
	$(MAKE) $(HBGATE)

$(BUILD)/hbgate.elf: hbgate/main.c hbgate/hbgate.c hbgate/hbgate.h | $(BUILD)
	$(PREFIX)gcc $(CFLAGS) $(LDFLAGS) hbgate/main.c hbgate/hbgate.c $(LIBPATHS) -lnx -lm -o $@
$(BUILD)/hbgate.nacp: Makefile | $(BUILD)
	$(DEVKITPRO)/tools/bin/nacptool --create "Boreale homebrew PIN (trial)" "JigSawFr" "$(PROBE_VERSION)" $@
$(HBGATE): $(BUILD)/hbgate.elf $(BUILD)/hbgate.nacp icon.jpg
	mkdir -p out/hbgate
	$(DEVKITPRO)/tools/bin/elf2nro $< $@ --nacp=$(BUILD)/hbgate.nacp --icon=icon.jpg

# One HOME icon for the homebrew menu, a console trial (hbicon/):
# out/hbicon/boreale-hbicon.nro, in no release.
HBICON := out/hbicon/boreale-hbicon.nro
hbicon:
ifneq ($(PLATFORM),switch2)
	$(error "the HOME icon trial is for PLATFORM=switch2 only")
endif
	$(MAKE) $(HBICON)

$(BUILD)/hbicon.elf: hbicon/main.c hbicon/pack.c hbicon/pack.h hbicon/icon.S icon.jpg | $(BUILD)
	$(PREFIX)gcc $(CFLAGS) $(LDFLAGS) -Wa,-I,. hbicon/main.c hbicon/pack.c hbicon/icon.S $(LIBPATHS) -lnx -lm -o $@
$(BUILD)/hbicon.nacp: Makefile | $(BUILD)
	$(DEVKITPRO)/tools/bin/nacptool --create "Boreale HOME icon (trial)" "JigSawFr" "$(PROBE_VERSION)" $@
$(HBICON): $(BUILD)/hbicon.elf $(BUILD)/hbicon.nacp icon.jpg
	mkdir -p out/hbicon
	$(DEVKITPRO)/tools/bin/elf2nro $< $@ --nacp=$(BUILD)/hbicon.nacp --icon=icon.jpg

$(BUILD)/%.o: %.c | $(BUILD)
	$(PREFIX)gcc -MMD -MP $(CFLAGS) -c $< -o $@

# The screen's pictures and display face, linked in from assets/.
$(BUILD)/probe_assets.o: probe_assets.S assets/sky.jpg assets/trees.png assets/sora_semibold.ttf | $(BUILD)
	$(PREFIX)gcc $(ARCH) -Wa,-I,assets -c $< -o $@

# The display trial's shaders (shaders/), compiled for this console's GPU.
$(BUILD)/probe_vsh.dksh: shaders/probe_vsh.glsl | $(BUILD)
	$(UAM) -s vert -o $@ $<
$(BUILD)/probe_fsh.dksh: shaders/probe_fsh.glsl | $(BUILD)
	$(UAM) -s frag -o $@ $<
$(BUILD)/probe_shaders.o: probe_shaders.S $(BUILD)/probe_vsh.dksh $(BUILD)/probe_fsh.dksh
	$(PREFIX)gcc $(ARCH) -Wa,-I,$(BUILD) -c $< -o $@

$(BUILD)/$(TARGET).elf: $(OFILES)
	$(PREFIX)gcc $(LDFLAGS) $(OFILES) $(LIBPATHS) $(LIBS) -o $@

# Both builds carry a NACP (name, author, version) and the icon, so the launcher
# shows a homebrew's usual facts. The Switch 2 loader reads the same NRO asset
# section (Olmectron's nx2-flow builds its menu this way).
TITLE := Boreale probe
ifeq ($(PLATFORM),switch2)
TITLE := Boreale probe (Switch 2)
endif

$(BUILD)/$(TARGET).nacp: Makefile | $(BUILD)
	$(DEVKITPRO)/tools/bin/nacptool --create "$(TITLE)" "JigSawFr" "$(PROBE_VERSION)" $@
$(NRO): $(BUILD)/$(TARGET).elf $(BUILD)/$(TARGET).nacp icon.jpg | out
	$(DEVKITPRO)/tools/bin/elf2nro $< $@ --nacp=$(BUILD)/$(TARGET).nacp --icon=icon.jpg

$(BUILD) out:
	mkdir -p $@

clean:
	rm -rf build out

-include $(OFILES:.o=.d)
