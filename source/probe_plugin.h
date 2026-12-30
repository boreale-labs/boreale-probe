// probe_plugin — the result file of the kaiHEN plugin (plugin/main.c): the
// plugin writes it as it goes, the probe reads it and sets "from the app" beside
// "from a plugin". No libnx: the host tests feed it made-up files.
//
// The file is "key=value" lines, schema 1:
//   schema=1            first line; a newer one is read as absent and kept
//   probe=<build>  hos=<version>
//   skip=<step>         a step that once did not come back: never tried again
//   trying=<step>       written before a step, so a crash names it
//   svc:<name>=0x<rc>   a session opened and closed (0 = opened)
//   read:<what>=ok | 0x<rc> | nocmd | oldfw
//   write:<key>=<outcome>   a write trial (probe_write.h), asked for by the app
//   info:<key>=<text>
//   pctl:<step>=<answer>   a forced read (probe_pctl.h); pctl:<step>+<offset>=<bytes>
//   end=1               the run finished
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/console_info.h"
#include "probe_apps.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PROBE_PLUGIN_SCHEMA   1
#define PROBE_PLUGIN_DIR      "/config/boreale/probe"
#define PROBE_PLUGIN_RESULT   PROBE_PLUGIN_DIR "/plugin-switch2.txt"
#define PROBE_PLUGIN_PREVIOUS PROBE_PLUGIN_DIR "/plugin-switch2.previous.txt"
// The plugin does nothing unless this file is there, and removes it before it
// tries anything: one run per request, whatever starts the plugin. A line
// "writes=level,timer" asks for those write trials too; without it, it reads.
#define PROBE_PLUGIN_ARM      PROBE_PLUGIN_DIR "/plugin-switch2.go"

#define PROBE_PLUGIN_SERVICES 64
#define PROBE_PLUGIN_SKIPS    16
#define PROBE_PLUGIN_STEP_MAX 32
#define PROBE_PLUGIN_FILE_MAX 32768

// The request file's text for `mask` (bit i = ProbeWriteId i), and back.
size_t   probe_plugin_arm_text(char *out, size_t cap, unsigned mask);
unsigned probe_plugin_arm_writes(const char *text, size_t len);

typedef struct {
    bool         present;    // a schema 1 file
    bool         newer;      // a later schema: not read, and not to be overwritten
    bool         finished;   // end=1
    char         version[32];
    char         hos[16];
    char         crashed[PROBE_PLUGIN_STEP_MAX];   // tried and never answered, "" for none
    char         skipped[PROBE_PLUGIN_SKIPS][PROBE_PLUGIN_STEP_MAX];
    size_t       skip_count;
    ProbeService services[PROBE_PLUGIN_SERVICES];  // PROBE_SERVICE_NAMES, in order
    size_t       service_count;
    ProbeRead    reads[ProbeFact_Count];
    ProbeWritten written[ProbeWrite_Count];
} ProbePlugin;

// Why the probe's plugins, built for kaiHEN 1.0.0, are not started under this
// kaiHEN; NULL when they may be (unknown included: the start says for itself).
const char *probe_hen_why(ConsoleKaihen support);

// The key of a reading in the file: "parental", "timer", "play-log", "apps".
const char *probe_plugin_read_key(ProbeFactId id);

void probe_plugin_parse(const char *text, size_t len, ProbePlugin *out);
// Whether the next run leaves `step` alone: it did not come back once.
bool probe_plugin_skips(const ProbePlugin *previous, const char *step);
// What the apps could do "from a plugin": `out` points into `plugin`.
void probe_plugin_facts(const ProbePlugin *plugin, ProbeFacts *out);
// The report's section, app beside plugin: the services that answered
// differently, then each app function's two verdicts. Returns the length.
size_t probe_plugin_compare(char *out, size_t cap, const ProbeFacts *app, const ProbePlugin *plugin);

#ifdef __cplusplus
}
#endif
