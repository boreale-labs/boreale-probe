// probe_write_nx — the console behind probe_write.h: the documented commands,
// each in its own session, nothing else. For the two .nro and the plugin.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#pragma once

#include <switch.h>

#include "probe_write.h"

#define PROBE_BACKUP_PATH "/config/boreale/probe/writes-backup.txt"

// Fills `read`, `write` and `blocked`; `save`, `may_run`, `step` and `log` are
// the caller's.
void probe_write_console(ProbeWriteOps *ops);
// present() and act() of the two that cannot be undone.
void probe_final_console(ProbeFinalOps *ops);
// get() and set() of the PIN, without the system's screen.
void probe_pin_console(ProbePinOps *ops);
// Whether a PIN is set (1206); its value is never read.
uint32_t probe_write_pin_set(bool *set);
// Today, 0 Sunday; 0 when the clock cannot tell.
unsigned probe_write_weekday(void);
// Reads every value that can be into the backup before the first write of a run
// (a value still pending keeps its own), and saves it.
bool probe_write_snapshot(const ProbeWriteOps *ops, ProbeBackup *backup);
