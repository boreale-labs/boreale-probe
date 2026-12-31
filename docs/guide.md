# Using the probe

A small homebrew that asks a console which of the system services the Boréale
homebrews use it lets a program reach, and writes the answers to a log and a
short report on the SD card. It opens on a list of the trials, each with a box
to tick, shows the results as they come in and ends on a summary. It is a
development tool: no app installs it on its own.

It **reads only**, unless you tick a trial marked `writes` ([below](#the-write-trials-t31-to-t41)).
Seven other trials, marked `acts`, do something and undo it. T24 starts the probe's own kaiHEN plugin ([below](#the-kaihen-plugin-switch-2)). T20 and T21 light
the HOME button of the paired controllers and block HOME for a few seconds. T22
and T23 take the console off its Wi-Fi for a few minutes, to measure a direct
wireless link with a second console. T26 takes the screen and draws on it with
the graphics processor. T29 writes a large test file on the SD card and erases it. Each one undoes what it did, is never
ticked by default, and the screen asks before it ticks one. Otherwise it opens and closes service sessions and calls read commands.
It logs no serial number, account name or PIN.

## The screen

Take it from the [latest release](https://github.com/boreale-labs/boreale-probe/releases/latest)
(the first release is not out yet: take the files of a run of CI
meanwhile). Copy `boreale-probe.nro` (Switch) or `boreale-probe-switch2.nro` (Switch 2) to
`/switch/` and start it from the album (or, on a Switch 2, from a game that
loads NROs).

The screen is the apps' Horizon at night: their landscape (aurora, mountains,
lake, pines) under dark glass panels. Six tabs, gone round with **L** and **R**
as in the apps: **Trials**, **Apps** (below), **Journal**, **Report** (the last one, and where the
last run stood), **Compare** (two reports, below) and **About**. During a run it shows the timed log as it comes,
the trial in progress and a progress bar.

| Key | Trials | While it runs | Finished |
|---|---|---|---|
| Up / Down | move | | |
| A | tick or untick (a trial that acts asks first) | | back to the list |
| X | the defaults | | what the apps could do |
| Y | every read (T13 included), or back to the defaults | | |
| ZR | every trial one console can run (not T22, T23); each that acts asks: A ticks, B leaves it out, + stops asking | | |
| L / R | previous / next tab | | R: the run's journal |
| + | run | | quit |
| B or - | quit | skip the trial that is waiting for you (T13, T20 to T23) | quit |

### What the apps could do

The **Apps** tab (**X** at the end of a run) says, for PlayGuard and Pulka,
function by function, what the last run shows this console would let them do.
The report ends with the same list, one line per function under a stable key
(`playguard.timer-read`), and the log has it too. It asks the console nothing:
it reads what the trials found.

| Verdict | When |
|---|---|
| `possible` | a trial read it: the parental controls (T2), the play timer (T4), the play log (T3), the installed applications (T14), the games' content and the key service (T25), the display (T26), HTTPS, a Lantern server and the MQTT broker (T28), a large file on the SD card (T29), the album, the saves and the clocks (T30). A write: its trial (T31 to T37) changed the setting and put it back. Unlinking and deleting (T38, T39): the call was made and read back gone |
| `impossible` | every service that leads to it was refused (T1), the trial that reads it failed, or less memory is left with a screen up than the function is known to need |
| `not measured` | the trial did not run or was skipped, T1 does not try the service, the write trial is off or could not try, or no trial makes that write |

A list longer than the screen scrolls with **Up** and **Down**.

The list starts with where the run was: **Switch 1 under Atmosphère**, or
**Switch 2 under kaiHEN** with the plugins T19 found running and not started
(`platform=kaihen: ...` in the report). The reasons follow it:

- The part that runs without the app (Home Assistant in the background) is an
  Atmosphère module on Switch 1 and would be a kaiHEN plugin on Switch 2. No
  such plugin exists, and what this program may open does not say what a plugin
  may: on Switch 2 the line stays `not measured`.
- kaiHEN does not survive a restart: start it again before a run.

Each console is only offered what it has. Under Atmosphère the list has no
T18 nor T19 (both are about kaiHEN), T1 does not try `ldr:ro` (kaiHEN's
session hides behind it), and nothing is read under `/kaihen`. Under kaiHEN
nothing looks for Atmosphère.

**Memory.** T12 reads the heap left and how the probe was started: from the
album (applet mode) or over a game (application), which decides how much a
program gets. T26 reads it again with the apps' framebuffers and graphics pools
up. The report has both (`memory=...`). The only figures known for the apps are
Pulka's own: 64 MiB beside its screen, 192 MiB while it installs a compressed
game. PlayGuard has none: what it uses while it runs has never been measured, and
the probe itself is smaller than either app, so read the figure as an upper bound.
Run the probe both ways to compare.

A service that opens is never enough for `possible`. It is what the console
lets a program do, not what each app supports: PlayGuard does not support the
Switch 2 yet. The tab shows the runs made since the probe started; before that,
the report keeps the last one.

### Comparing two reports

The **Compare** tab lists the reports of `/config/boreale/probe/` (every file
ending in `.report.txt`), the newest first. **A** chooses one, then a second: the
screen shows only what differs, the older report as **A** and the newer as **B**.
It reads the two files and nothing else: no trial runs and no service is asked.

| Shown | What |
|---|---|
| For PlayGuard and Pulka | a function that is `possible` on one and `impossible` on the other |
| Console and firmware | Switch 1 or 2, the firmware, handheld or docked, the system software (Atmosphère, or kaiHEN and its plugins), kaiHEN's description and HEN's protocol number |
| Services | a service open on one, refused on the other, or refused with another code |
| Trials | another state (`ok`, `WARN`, `FAIL`) or another verdict |
| Measured on one side only | a trial, service or function that one report did not measure: not a difference |

Times, durations and line counts are not compared. To compare two consoles, copy
the report of one into the folder of the other's card. Give the copy its own name
(`other.report.txt`): the console overwrites its own `probe-<flavor>.report.txt`
and only keeps its five newest dated ones. A report from an older probe is
compared on what it has; a file that is not a report, is cut short or comes from
a newer probe is listed with that reason and cannot be chosen.

| Key | List | Comparison |
|---|---|---|
| Up / Down | move | scroll |
| A | choose (again: unchoose) | |
| X | read the card again | |
| B | choose again, or back to the trials | back to the list |
| L / R | previous / next tab | previous / next tab |

## The kaiHEN plugin (Switch 2)

Part of what the apps want (Home Assistant in the background) would run as a
kaiHEN plugin, not as an app. The probe has one of its own, to ask the same
questions from there. It is a separate download
(`boreale-probe-plugin-switch2.zip` of a release, or the `-plugin` files of a run
of CI), and nothing installs it for you.

It opens and closes each service and makes the reads (parental controls, play
timer, play log, installed applications, content database, album, saves, clocks,
network state), writes `config/boreale/probe/plugin-switch2.txt` and stops:
nothing stays running. It opens no connection and writes no serial number,
account, PIN or game name. It changes a setting only when T31 to T36 are ticked
in the same run as T24: the plugin then makes the same writes, the same way, and
the app makes them again after it. Leave them unticked for a plugin that reads.
T38 and T39 are never asked of the plugin.

**Try the probe alone first.** Then:

1. Unzip onto the root of the SD card. You get two folders,
   `kaihen/plugins/boreale-probe/` and `boreale-rescue/`
   ([below](#the-rescue-plugin-switch-2)). **Neither starts with kaiHEN**
   (`flags/manual.flag`): the probe starts them once the console is up. **It takes
   kaiHEN 1.0.0 or later** ([ouncebrew/kaihen](https://github.com/ouncebrew/kaihen/releases));
   under an older one the probe does not start them and says so. They also
   accept a newer kaiHEN that hands a plugin a third handle (plugin runtime 3).
   kaiHEN 1.0.0
   starts every plugin that has no `manual.flag`, and moves a loose `.nso` of
   `kaihen/plugins/` into its folder: delete any `boreale-*.nso` left there.
2. In the probe, tick **T24** (it asks first) and run it with T1 to T4 and T14.
3. The **Apps** tab shows each function from the app and, on a chip, from the
   plugin. The report ends with the same, side by side.

The plugin runs only when `config/boreale/probe/plugin-switch2.go` is there and
removes that file before anything else, so one request is one run. A step that
once did not come back is written down and never tried again; delete
`plugin-switch2.txt` to try it again.

**Risk.** Untried on a console. A plugin that faults can freeze the console or
raise an error screen: hold the power button to restart it. kaiHEN does not
come back by itself after a restart.

**To remove it**, delete the folder `kaihen/plugins/boreale-probe/` and
`config/boreale/probe/plugin-switch2.go`, if it is there.

### The rescue plugin (Switch 2)

The same download also holds `kaihen/plugins/boreale-rescue/`. **It does not
start with kaiHEN**: **T41** or the first write trial starts it, and it stays
until the console restarts.
It looks for one file every two seconds, and until that file is there it opens
no service and touches nothing.

| `config/boreale/probe/RESCUE` (or `RESCUE.txt`) | What the plugin does |
|---|---|
| empty, or anything else | Unlocks with the console's own PIN, until the console sleeps |
| the word `delete`, alone | Deletes the parental controls, PIN included (1043). Cannot be undone |
| the word `check`, alone | Changes nothing: reads the controls and answers `check: ready` |

It removes the file before acting, so one file is one rescue, and writes what it
did to `config/boreale/probe/rescue.txt`. The PIN is never written or logged.

**Put the file there without taking the card out**: removing it restarts the
console. Use a plugin that serves the card over FTP or USB (MTP), set up
beforehand, such as [sys-haze](https://github.com/ppkantorski/sys-haze) (USB).

**What it cannot do.** It runs only from the start the probe asked for until
the console restarts or kaiHEN stops. Run the probe again after every restart; if the
parental controls stop you from getting there, the plugin cannot help.

**Try it before you need it**: copy the plugin, then run **T41**. It starts the
plugin, writes the file, waits for the console to unlock (`proven`), and locks
it again. `no answer` means the plugin is not running. `delete` is tried by T40
when the console had no PIN. Nothing was run on a console yet. After replacing
the plugin files, restart the console: an older one still running would take a
`check` for an unlock, and no write would follow. The probe then shows
`held: restart the console`.

With a PIN, nothing can be proven while the console is already unlocked: the
probe then writes nothing and shows `held: let the console sleep`.

**To remove it**, delete the folder `kaihen/plugins/boreale-rescue/` and restart
the console.

### The journal

The same journal as the apps': one line per record with its time, level
(`E` `W` `I` `D` `V`), module (the trial's id, or `probe`) and text, the newest
at the bottom (the last 1500 lines are read).

| Key | Journal |
|---|---|
| Up / Down | move (held: repeats) |
| Left / Right | between the lines and the column |
| A | the whole line, or what the row of the column does |
| ZL | the level shown (Error up to Verbose) |
| ZR | the module shown |
| X | read the file again |
| B | back to the trials |

The column picks the last run or the one before, the level and the module, and
jumps to the next error or to the last line. Report and About: Up / Down scroll,
B back.

A grey box always runs (T0 writes the log's first lines), an orange `acts` tag
is a trial that acts on the console and `needs you` one that waits for you to
press something. The reads of the defaults take about ten
seconds. Each trial ends as `ok`, `WARN` (a line at warning level: a
service refused, which is an answer, not a fault) or `FAIL` (an error line),
with the verdict it states (`GO`, `AGREE`, `BLOCKED`, ...) in the log and the
report. A skipped trial reads `skip`.

The selection is kept in `sdmc:/config/boreale/probe/probe.conf`: `schema=1`,
`tests=T1,T2,...` (the reads only; a trial that acts is never saved nor read
back), `ui=auto|on|off`, and any key it does not know is written back. A newer
`schema` is read for nothing and never written over. **Without a screen**
(`ui=off`, or a Switch 2 start that froze, below) it runs the saved reads and,
only when the file says `acts=T20,T21`, the trials that act: writing that line
is the consent. T22 and T23 are not read from that line: they are confirmed on the
screen, for one run at a time, or they do not run.

**The screen has not been run by this probe on a console yet**, on neither build:
it is a linear RGBA framebuffer in the way Civ-Autoloader's Switch 2 updater sets
one up (which does run on libounce), with the console's shared font. The program writes
`ui.state` (`begin` before it touches the screen, `ok` after the first frame,
`done` on a clean exit): when a start leaves `begin`, the next one runs without
the screen on its own, and `ui=on` in `probe.conf` forces it back. A screen that
freezes can be killed from the Home menu; the log and report do not depend on it.

**A trial that does not come back is cut out.** Before each trial (and, in T1,
before each service) the program writes where it is to `probe.run` (`schema=1`:
`active`, `selected`, `done`, `current`, `step`, `crashed`, `crashed_steps`). If the
next start finds a run still marked active, the program died or froze in that
trial: the screen says so, the trial is shown with a red "fell last run" mark and
unticked, the trials the run had not reached are ticked, and nothing it did is
asked twice. In T1 only the service that fell is skipped (a warning line says so),
the others run. Ticking a fallen trial again tries it again; deleting `probe.run`
forgets everything. A trial whose call fails returns an error code that is logged:
the trial ends and the next one starts.

## What it checks

| Id | What | How |
|---|---|---|
| T0 | The context: firmware, product model, tick frequency, which folders the SD card has, how the program was started, kaiHEN's own session on a Switch 2 | `setsys`, `env`, the SD, `libkaihen` |
| T1 | Which services a session opens on (`pctl:*`, `pdm:qry`, `ns:am2`, `set:sys`, `psm`, `time:*`, `nifm:*`, `bsd:*`, `ssl`, …) and the verdict `GO`, `PARTIAL` or `NO-GO` | `smGetService`, then close |
| T2 | The parental controls' read commands, raw (result code and bytes) | `pctl_dump` |
| T3 | The newest entries of the play log | `pdm:qry` |
| T4 | The play timer: limit, remaining time, state (set a limit first, in the Parental Controls app or on the console) | `pctl_play_timer_query`, `pctl_play_timer_sample` |
| T30 | What a save backup, the album and the clock screens read: how many files the album holds, how many accounts and saves (64 at most), whether the clocks answer. No name, file or time is logged | `caps:a`, `acc`, `fsp-srv`, `time` |
| T31 to T37 (`writes`) | Can a homebrew change each setting PlayGuard changes ([below](#the-write-trials-t31-to-t41)); never ticked by default | `serviceDispatch` |
| T41 (`writes`) | Unlocking through the [rescue plugin](#the-rescue-plugin-switch-2), then locking again; never ticked by default | the SD, `serviceDispatch` |
| T42 (`acts`) | Installing a homebrew: a test folder created in `/switch`, a file written, read back, both removed; left alone if the folder is there | the SD |
| T38, T39 (`writes`) | Unlinking the phone app and deleting the parental controls, which cannot be undone; never ticked by default | `serviceDispatch` |
| T27 | Every documented read of the parental controls, sent as it is, whatever firmware it is documented for ([below](#t27-the-forced-reads)); not ticked by default | `serviceDispatch` |
| T11 | Which build ran (`switch1` or `switch2`) and how it was started | the log's first lines |
| T12 | Cores, priorities, memory, the largest block it can allocate, the heap left and how it was started | `svcGetInfo`, `svcGetThread*`, `malloc` |
| T13 | The applet type; focus and operation mode while it is open, for 45 s (press HOME, sleep and wake, dock or undock) | `applet*` |
| T17 | Which game is running, by every source an NRO can ask: `pm:dmnt`, `pm:info`, `ro:dmnt` (the plugin route to the game, Switch 2), the play log; verdict `AGREE`, `DIFFER`, `ONLY-ONE` or `NONE`. kaiHEN's `pluginRunningApplication()` is a plugin-runtime call and is not linked here: the plugin lot measures it | `pmdmnt`, `pminfo`, `kaihenGetApplicationProcess`, `pdm:qry` |
| T18 | Eight harmless read-only supervisor calls, each tried once (`GetProcessList` is named but not called: the kernel ends the process that makes a call outside its list, seen on the Switch 2), beside the list kaiHEN gives `nx-ovlloader`'s process (an NRO's view, not a plugin's) | `svc*` |
| T19 | `/kaihen/plugin-status.txt` line by line (running, not listed, not started), the plugins HEN publishes, what `/kaihen/plugins` holds | the SD, `henGetPlugin*` |
| T20 | The HOME-button LED of each paired controller: a finite pulse (must stop alone), an endless pulse with a 4 s timeout (the timeout must stop it), then an "off" pattern whatever happened | `hidsysSetNotificationLedPattern`, `…WithTimeout` |
| T21 | Does `appletBeginBlockingHomeButton` make HOME ignored? Three 10 s windows: the block, the short-and-long form, and a control without a block; verdict `BLOCKED`, `NOT-BLOCKED`, `UNKNOWN` or `REFUSED` | `appletBeginBlockingHomeButton*`, focus changes |
| T22, T23 | Can two consoles link directly, and how fast: open or join a local wireless network, 256 MiB each way over TCP, on the default channel then on 5 GHz; the return of the Wi-Fi | `ldn*`, `nifmGetInternetConnectionStatus`, `pctl` 1035 and 1018 |
| T14 | The first installed applications: id, NACP name and flags | `ns:am2`, `nsGetApplicationControlData` |
| T25 | What installing and checking games needs: the content storage and database of the built-in memory and the SD card (free room, number of records, 16 bytes of one content), and a key derived from zeros through `spl:mig`. Nothing is written; no id, byte or key is logged | `ncm*`, `splCryptoGenerateAesKek` |
| T26 (`acts`) | Can Aurore, so PlayGuard and Pulka, show its screen: device, two framebuffers at the screen's size, swapchain, two shaders, 240 moving squares for 8 s, then everything given back. Frames a second, late frames and the memory left | deko3d (Switch), drako3d (Switch 2) |
| T28 (network) | Can the console do what the apps need on the network: HTTPS with the certificate and name checked, a Lantern server found on the local network, a connection to the MQTT broker of `link.conf`, and a short download rate | libcurl, UDP 47115, `ssl`, `nifm` |
| T29 (`acts`) | Can the SD card take what a download needs: a file of up to 512 MiB written, read back and checked, the rate both ways, then erased; whether the card takes a file of 4 GiB (exFAT) or not (FAT32) | `fsp-srv` |

### Running T28 (network)

T28 is never ticked by default: tick it (A asks first) and run. About 30 seconds;
**B** stops it, and every step has its own time limit. On each console it does:

1. **HTTPS**: fetches `https://boreale.dev/`, our site, checking the certificate
   and the name as the apps do, then downloads one of its pictures again and again
   for about five seconds (8 MiB at most) for a rate. No redirect is followed, and
   no console id, account or parameter is sent. It is the only Internet address the
   trial contacts, and no Nintendo server is one.
2. **Lantern**: sends the discovery question on your local network and counts the
   servers that answer.
3. **Broker**: if `/config/boreale/link.conf` has a broker the apps would use,
   connects with its settings and disconnects at once. It publishes nothing,
   subscribes to nothing, sets no last will, and takes a random client id, so the
   agent keeps its place. If your broker is on the Internet, this contacts it too.

The report says, for example, `network=HTTPS ok; Lantern: 1 server; broker: ok
(MQTT 5.0, TLS)` and `speed=12.4 Mbit/s`. It holds no address, network name, MAC
address, server name or credential, and neither does the log.

A network that is away says nothing of the console: the function reads
`not measured` with the reason. Only a refused certificate reads `impossible`
(check the console's clock first). Where a DNS blocker answers for our site, the
trial says so and stops the HTTPS step there. Where Nintendo's servers are
blocked, the console may say it has no Internet while our site answers: the
report notes it, and it is not a failure. Not run on a console yet.

### T27: the forced reads

T2 asks what the apps ask, each command behind its firmware gate. T27 sends
every read of a closed list (`source/probe_pctl.c`) straight to the service,
on its own session, and logs the number, the name, the documented versions, the
exact result code and the bytes. It says `outside its versions` when the answer
comes from a firmware the command is not documented for: that is not the same
as `possible`, and T27 never changes a verdict of the Apps tab. The probe asks
for a fixed number of bytes: where no layout is documented (1012, 1023, 1955,
1426, 9404), bytes the service did not write may follow its own.

On a recent firmware little is new: 1010, 1012, 1018, 1023, 1065, 1426, 1456,
1603, 1955 and 9404 are the commands no other trial sends. A command that takes
the program down is written before it is sent, and is not sent again. T24's
plugin asks the same list, last of all, and T24 copies its answers in the log.

Kept out, on purpose:

| Commands | Why |
|---|---|
| Every setter, delete, start, stop, revert, enter, leave, disable and enable | they change something: T31 to T36 send the ones that can be put back |
| 1001 to 1005, 1013 to 1016, 1019 to 1022, 1061, 1471 | permission checks of an application: they take an input, may show a screen or record the check |
| 1201 to 1205, 1208, 1209 | take or return a PIN or a master key (T2 alone asks 1208, and wipes the answer) |
| 1207, 1432, 1457, 1473, 1475, 3001 | return an event handle, which no app uses |
| 1411, 1412, 1421, 1424, 2009 to 2015, 9406 | an account, its nickname or picture, or the console's identifier |
| 2001 to 2027 | pairing requests; 2023 reads, but its input is not documented |
| 9401, 9402 | events whose reading may consume them |

Other services: the apps' reads of the play log, the installed applications and
the content database are trials already (T3, T14, T25), and their command numbers
move with the firmware, so none is forced.

### Running T22 and T23 (direct link between two consoles)

Two consoles, each with the probe of its own build. One **opens** a wireless network of
its own (T22), the other **joins** it (T23), through the service games use for local
play (`ldn`), with no router in between. Firmware 20.0.0 or later on both, or below 20.0.0 on both.

1. Put the consoles side by side, out of airplane mode, and start the probe on both;
   on a Switch 1, **from the album**, not over a game.
2. Tick T22 on one and T23 on the other. The screen says what the trial does; A
   ticks it for this run only.
3. Press + on both, within two minutes of each other, and leave HOME and the power
   button alone. B stops the trial and closes the link.
4. Two rounds follow: the channel the system picks, then 5 GHz (channel 36). Each
   one moves 256 MiB to the joining console, then 256 MiB back; a transfer is cut
   after two minutes and its rate still counts. Count three to ten minutes in all.

The verdict reads `ch 6 5.1/4.8, ch 36 22.0/21.5 MB/s` (made-up figures): for each channel,
to the joining console / to the opening one, in megabytes (10^6 bytes) per
second as the receiving side timed them. `-` is a transfer that did not finish,
`NO-LINK` two consoles that never met, `NO-LDN` a console that refused the
service. The log has the result code of every call.

- **The Wi-Fi.** The console leaves its own network while the link is up: no
  internet, no FTP, no Home Assistant. Whatever happened (an error, B, the program
  closed from the Home menu), the trial closes the link, waits for the network
  to come back, asks the system for it after 30 seconds, and logs how long it took.
  If the program is killed, the system should close the link with it (not
  checked yet): should the Wi-Fi stay away, restart the console.
- **Parental controls.** The trial does not start when they restrict
  communication with others, nor when they cannot be read. It asks for no PIN and
  has no way around.
- **What is sent** is a test pattern, checked on arrival and never written. The
  passphrase `ldn` asks for is in the source, so it protects nothing: do not take
  this link for a private one.
- **The log** holds no network name, address, passphrase, user name or title id.

Neither trial has been run on a console yet.

### Running T17 and T19

None of these trials has been run on a Switch 2 yet. For **T17**, start the probe
from the album (or from a game that loads NROs) with a game suspended behind it,
then again from the Home menu: the two runs say whether the sources agree and
what each says when no game is open. For **T19**, to see a failure line, put an empty (so truncated) `probe-bad.nso` in `/kaihen/plugins/`, restart the console, start kaiHEN again, run the probe, then delete it (and the folder `probe-bad/`, if one was made).

### Running T26 (display)

Tick T26 (A asks first) and run. The probe closes its own screen, shows squares
drifting on dark blue for about eight seconds (B stops them), then comes back.
The verdict reads `60 fps, 330 MiB free`, `slow: 31 fps (12 late)`,
`stopped at shaders` or `GPU stopped answering`. It draws no text and no picture:
it shows that the graphics library starts, compiles nothing on the console and
keeps the rate, not that every screen of an app is right.

If the console freezes, hold POWER to turn it off; if the program closes, start
it again. The next start says it stopped in T26 and at which step. If the GPU
stops answering but the program lives, nothing can be drawn any more: the run
goes on to the report, any button then leaves, and the console should be
restarted. Run it from the album and from over a game. Not run on a console yet.

### The write trials (T31 to T41)

Each one is ticked alone, after its own confirmation, for one run: it is never
saved in `probe.conf`, never ticked by **X** or **Y**, and never run without the
screen. **ZR** asks for each of them in turn, so one run can do them all. T40
runs first, then T41; after them the settings, from the most harmless to the most
sensitive, then the plugin (T24) and what cannot be undone.

| Id | What is changed, then put back | Command |
|---|---|---|
| T31 | The rating body; the VR restriction | 1038, 1063 |
| T32 | The restriction level; the custom age (the level held at Custom meanwhile) | 1033, 1036 |
| T33 | The time-is-up alarm; the play timer started and stopped | 1953, 1451, 1452 |
| T34 | The limit of the day after tomorrow, in the block that also holds bedtime and mode | 195101 |
| T35 | The network clock, 90 s ahead | `time:s` |
| T36 | A temporary unlock with the stored PIN, then the lock | 1201, 1007 |
| T37 | The system's own PIN screen. **A PIN typed there replaces yours**; B leaves it | `pctlauth` |
| T40 | The PIN set to 0000 without that screen, read back, then yours put back. With no PIN, 0000 is set and stays | 1203, 1208 |

**The rescue comes first** (Switch 2). Before each write, T24's and T38
included, ticked alone or with **ZR**, the probe starts the rescue plugin if
needed and asks it for a check: it has to say that it runs, sees the card and
reads the parental controls. With a PIN, it also has to unlock once in the run
(then the app locks again). With no PIN, none of that unlock or removal can be
tried before T40 sets 0000: T40 then has the plugin remove it, reads back, and
sets it again before anything restricts. If the plugin stops answering, nothing
more is written, and a 0000 added in that run is removed by the app. T39 alone
never waits for the plugin: it is a way out.

**Never locked out.** The only PIN the probe sets is **0000**. **T39** removes
the parental controls and that PIN from the probe itself, with no network and no
phone app (untried on a console; a `RESCUE` file saying `delete` asks the same).
Nintendo documents removing them in the console's settings too, which is not
checked on an offline Switch 2. A console may have no PIN and no parental
controls: then **T40 sets 0000 and leaves it** (untried on a console); without
it, nothing that restricts is written (VR, level, custom settings, play timer,
unlock): the line says `blocked`. On T37's screen, type 0000.

T40 keeps the PIN read before in memory only, to put it back: it is never
written to the card, logged or shown. 1203's input is not documented (PlayGuard
saw it refused on a Switch 1): the PIN is sent as 1201 takes it, and first
yours, unchanged. If yours cannot be put back, or the run stops half way, try
0000; if it is refused, T39 removes parental controls without any PIN.

For T31 to T36, in this order:

1. Every value that can be read is saved in
   `config/boreale/probe/writes-backup.txt`. No backup, no write.
2. The value in place is written back as it is. A console that refuses, or does
   not keep it, stops there.
3. The other value is written and read back, then the first one is put back and
   read back.

The result is `proven`, `refused` (with the code), `ignored` (accepted, nothing
changed), `blocked` (with the reason), or `NOT-PUT-BACK`. Each call is in the
log before it is made. A run that stopped inside a write leaves the value marked
in the backup file: the next start says so, and nothing is put back on its own.
Tick the trial again: it puts the saved value back first, and does not repeat the
call that stopped the console.

A value that does not read back as written goes to the log, both ways, in hex.
The first byte of the limits' block is left out of the comparison: the console
sets it itself.

With no limit and no bedtime set, T33 puts a limit on the day after tomorrow
while it tries the alarm, and takes it away.

While the play timer counts, T33 (the alarm) and T34 unlock with the stored PIN
for their write and lock again. The counter itself is left alone while the timer
counts. T33 and T34 need a PIN: without one, the line says `blocked`.

Every write is read back, and each read back is in the log. T37 reads back only
whether a PIN is set, never which one.

**T38 and T39 cannot be undone.** Each has its own confirmation, runs in the
app only (never the plugin), and comes last, the deletion after the unlinking.
The values that can be read are saved first, as a record: the probe does not put
them back. The call is made once, only when there is something to remove, then
read back (`proven` when it is gone). Nintendo says unlinking the phone app also
removes the console's restrictions.

| Id | What is removed | Command | Read back |
|---|---|---|---|
| T38 | The link with the phone app | 1941 | 1403 |
| T39 | Every parental control and the PIN | 1043 | 1206 |

Nothing is installed or deleted (games, HOME menu icons). The Apps tab lists
those as not measured.

### Running T29 (SD card)

Tick T29 (A asks first) and run. It takes from about 15 seconds to a minute,
with the card's speed; B stops it.

- The test file is `sdmc:/config/boreale/probe/sdtest.tmp`, the only file the
  trial writes or erases. It is erased at the end, after B, after an error and,
  when the console stopped in the middle, at the probe's next start.
- It is at most 512 MiB and leaves 1 GiB free. With less than 1 GiB and 64 MiB
  free, nothing is written (`card too full`).
- First, with 4 GiB free or more, the empty file is sized to 4 GiB without being
  written: a FAT32 card refuses, an exFAT one accepts. Pulka asks the card the
  same way.
- Each block is different, so a block read back changed or from the wrong place
  is seen (`read back wrong`: check or replace the card).
- The card is flushed every 32 MiB. The rate is given over the whole file and
  over its slowest 32 MiB; a slowest one under half the average is a warning.

The report gets `sdcard=` (size and the 4 GiB answer), `sdfree=`, `sdwrite=`,
`sdread=` and `sdpulka=`, the last one saying what it changes for Pulka's
downloads: how long 1 GB takes to write at least (the card's part, not the
network's), and on a FAT32 card that a `nup` package of 4 GiB or more is kept in
parts. An installed game is stored by the console itself, not as one file of the
homebrew's. No name of a file of the card is read or written. Compare shows the
card when it differs, and a rate only when it is apart by half or more. Not run
on a console yet.

### Running T20 and T21 (HOME-button LED and block)

The probe cannot see the LED or press HOME: it sets, waits and logs, and **you**
note what happened. Run it four ways, and write what you saw (and the log) in
workbench#1048: from the album (applet mode) and from a game that loads NROs
(application mode); on the Switch 1 as the control and on the Switch 2.

- **T20**: have a Joy-Con or a Pro Controller paired. Watch the HOME button's
  light. (a) A soft pulse, two cycles: it must fade up and down and be dark again
  within about six seconds. (b) An endless pulse with a 4 s timeout: it must stop
  by itself near four seconds. The log gives the result of each call for each
  controller; the trial then sends an "off" pattern to all of them, so the light
  cannot stay on after the run (if one does, switch the controller off and on).
- **T21**: during each of the three windows, press HOME (a short press, then a
  long one). The log counts the focus changes of the window. `BLOCKED`: the
  presses did nothing in the block window but moved the focus in the control one.
  `NOT-BLOCKED`: the press went through. `UNKNOWN`: nothing happened even in the
  control window, so nobody pressed, or HOME does not move the focus here. Each
  block is ended in the same function that began it.

Nothing was run on a console when these trials were written (boreale-link, lot
OQ4 of workbench#1190; the probe lived there then): the build is checked by CI, the behaviour is not.

## A PIN in front of the homebrew menu (console trial, Switch 2)

`boreale-hbgate.nro` is a trial apart from the probe (CI artifact `-hbgate`,
in no release). kaiHEN's loader starts `/hbmenu.nro` when a game is started
with R held; the trial takes that place, asks for the console's parental
controls PIN, then starts the real menu, kept in `/config/boreale/hbgate/`.
It moves files of the SD card only and changes no setting of the console.

1. Copy `boreale-hbgate.nro` to `/switch/` and start it from the homebrew menu.
2. **A**: the system's PIN screen opens twice. Type your PIN, then leave with
   B. Nothing installs until both have worked.
3. **Y** installs, **+** leaves. Close kaiHEN's menu and open it again with R.

Opening the menu then asks for the PIN, once per start of the menu: coming back
from a homebrew does not ask again. B goes back to the HOME Menu. The gate
opens the menu when the console has no PIN or the screen cannot be shown.

**Way back**: **X** in the same app. If the menu no longer starts, copy
`/config/boreale/hbgate/hbmenu.nro` over `/hbmenu.nro` on a computer. A kaiHEN
update writes its own `/hbmenu.nro`: the PIN is gone until **Y** again.

It does not cover a homebrew that has its own HOME Menu tile, nor someone who
edits the SD card on a computer. Send back `/config/boreale/hbgate/hbgate.log`.

## Updates

The probe works offline. It goes to the Internet only when you ask it to (an
update, or the T28 trial you ticked), or once a day after you turned that on.

On the **About** tab, **A** opens the updates:

- **A** checks the latest release on GitHub.
- **Y** turns the daily check on or off. It is off by default. When on, the
  probe looks at its first start of the day; offline, it says nothing.
- When a newer release exists, **A** again (then a confirmation) downloads the
  file of this console (`boreale-probe.nro` or `boreale-probe-switch2.nro`),
  checks its size and SHA-256 against the release's `boreale-probe.json`, puts
  it in place of the one running and restarts on it. **B** cancels a transfer.
  If anything fails, the file you have stays as it is.

Only the probe itself is replaced: the Switch 2 kaiHEN plugin is updated by
hand, from the release's zip.

The setting, the date of the last check and the release it saw are in
`probe.conf` (`update_daily`, `update_checked`, `update_latest`). A start from
`probe.conf`'s `ui=off` (no screen) never checks. Until the first release is
published, the check says so. None of this has been tried on a console yet.

## A HOME icon for the homebrew menu (console trial, Switch 2)

`boreale-hbicon.nro` builds one HOME Menu icon that opens the homebrew menu. It
is not in the releases: take it from a pull request's `-hbicon` artifact.

**Read this first.** Installing an unsigned title writes to the console's own
title database. It can leave a console that no longer starts, and a console that
goes online with one can be banned. Keep it offline.

You need, already on your console: kaiHEN, and SeedSwap with one Switch 2 game
added as a host (the icon borrows the signed part of its `main.npdm`, and
SeedSwap installs its own signature patch when it needs it). The probe ships
and downloads none of these.

1. Start the app from the homebrew menu and press **A**. It writes
   `/switch/seedswap/nsp/boreale-hbicon.nsp` and changes nothing else.
2. In SeedSwap: **HOME**, **Add a game to HOME**, pick that file, install to
   **System Memory**.
3. Open the icon "Homebrew (essai)": the homebrew menu should open.
4. To remove it: SeedSwap, **HOME**, the title, **Remove from home**.

After a restart of the console, start kaiHEN and open SeedSwap once before the
icon. What the app did is in `/config/boreale/hbicon.log`.

## The log and the report

`sdmc:/config/boreale/probe/probe-<switch1|switch2>.report.txt` is the short
summary to paste in workbench#1048: under the title, the report's `schema=1`, what the console was when
the run began (`utc=`, `hos=` with `mode=handheld|docked`, `firmware=` from `set:sys`, and kaiHEN's own
`/kaihen/system.json` on one line when the card has it), then one row per trial
(state, errors/warnings, milliseconds, verdict), when T1 ran a table of the
services it tried (open, refused with the code, or skipped) with what each is for
in our programs where the repositories say so (`agent` marks the ones
[boreale-link](https://github.com/boreale-labs/boreale-link)'s agent declares), and the overall result. Each run
also leaves `probe-<flavor>-<YYYYMMDD-HHMMSS>.report.txt` (UTC; `nodate` when
the console's clock was never set), so a second run, on the other console or
docked after handheld, does not take the first one's place; the five newest are
kept. On a Switch 2, T0 also logs what HEN says about LayeredFS and about the
last game it saw start (an older HEN answers with a result code instead).
Both builds carry the usual homebrew facts for the launcher (name, author, version in the NACP, and `icon.jpg`), and the screen shows the logo and an About tab. The Report tab reads the newest report on the console, with where the
last run stood (`probe.run`).

## The report as a QR code

On the **Report** tab, **Y** shows the report on the card as a QR code to scan
with a phone's camera. It is plain text, so any camera app reads it: nothing to
install, no page to open, and the console sends nothing anywhere. It is a short
version of the report: the probe's version, the date, the console and its
firmware, what PlayGuard and Pulka could do, each trial's state, the result
codes (of trials and refused services) and the measures (memory, network, SD
card). The text of the verdicts stays out (play time, games), as does kaiHEN's
`system.json`.

A long report takes more than one code: **Left** and **Right** turn them, and
each one starts with its number. The whole report and the log are still the
files below.

## What to send back

From `sdmc:/config/boreale/probe/`: `probe-<flavor>.report.txt`,
`probe-<flavor>.log` (and `.previous.log` if the run before matters),
`probe.run` if a run stopped by itself, `writes-backup.txt` after a write trial, `ui.state` and `probe.conf` if the screen
did not show. Say whether the console was docked or handheld, which firmware and
which kaiHEN build (the report has them), and which trial it stopped in.

The detail is the log:

`sdmc:/config/boreale/probe/probe-<switch1|switch2>.log`, one line per call, in the
format of the Boréale journals (`HH:MM:SS.mmm L module text`, the console's local
time; `L` is `E` error, `W` warning, `I` info, `D` debug or `V` verbose; the module
is the trial's id or `probe`), written and flushed line by line: a freeze or a
reboot leaves the log up to the call that caused it (the last `begin Tn` with no
`end Tn`). The run before is kept as `….previous.log`. Result codes are given
as the raw value and as the number the system shows (`0x00000E15 (2021-0007)`).

## Build

Two builds of the same source. The Switch one needs devkitPro (libnx, deko3d,
`uam`); the Switch 2 one needs
[ounce-devkit](https://github.com/ouncebrew/ounce-devkit), drako3d and `uam2`,
which Aurore's
[image](https://github.com/boreale-labs/Aurore/tree/main/platforms/switch2/scripts)
holds and CI uses.
[boreale-link](https://github.com/boreale-labs/boreale-link) and
[boreale-kit](https://github.com/boreale-labs/boreale-kit) are submodules under
`library/` (or `LINK=` and `KIT=` point elsewhere).

```sh
git submodule update --init
make                        # out/boreale-probe.nro          (libnx)
make PLATFORM=switch2       # out/boreale-probe-switch2.nro  (libounce)
```

`PROBE_VERSION` is the version alone, `PROBE_BUILD` (optional) the full build the
screen, the log and the report show (`0.1.0-main+a1b2c3d`). `PROBE_VERSION=1.2.0
./dist.sh` then writes the manifest `out/boreale-probe.json` for the `.nro`
files it finds in `out/`.

A release carries both `.nro` files, the manifest and `SHA256SUMS.txt`; CI keeps
those of a pull request and of `main` as artifacts
(`boreale-probe-<version>-<ref>-<commit>-switch` and `-switch2`). On a pull
request the Switch 2 build needs the `ci-full` label.

### The manifest

`boreale-probe.json`, `schema` 1: `name`, `version`, `commit` (the probe's),
`kit` and `link` (the commits of the two libraries) and `files` (`platform`,
`name`, `size`, `sha256`). A key added keeps the `schema`.

## Tests

`make test` runs the host tests: the pure parts (the line writer, the result code
names, the verdicts, `source/probe_text.c` and `source/probe_menu.c`,
`tests/probe`) and the transfer of T22 and T23 (`source/probe_link.c`,
`tests/probe_link`, both ends over the loopback).
