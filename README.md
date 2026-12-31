<div align="center">

<picture>
  <source media="(prefers-color-scheme: light)" srcset=".github/readme/banner-light.webp">
  <img src=".github/readme/banner-dark.webp" alt="boreale-probe: what a Switch console lets a homebrew do, tried and written down" width="760">
</picture>

</div>

# boreale-probe

A small homebrew that asks a console which of the system services the Boréale homebrews use it lets a program reach, and writes the answers to a log and a short report on the SD card. It opens on a list of trials, each with a box to tick, shows the results as they come in and ends on a summary. One source, two builds: the Switch and the Switch 2.

It is a tool for testers and developers. No app installs it on its own, and none needs it: [PlayGuard](https://github.com/boreale-labs/PlayGuard) and [Pulka](https://github.com/boreale-labs/Pulka) offer it in their developer mode.

[![status](https://img.shields.io/badge/release-coming_soon-lightgrey.svg)](https://github.com/boreale-labs/boreale-probe/releases)
[![CI](https://github.com/boreale-labs/boreale-probe/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/boreale-labs/boreale-probe/actions/workflows/ci.yml?query=branch%3Amain)
[![license: GPLv3](https://img.shields.io/badge/license-GPLv3-blue.svg)](LICENSE)

[Using it](docs/guide.md) · [Releases](https://github.com/boreale-labs/boreale-probe/releases)

## Requirements

A Switch or a Switch 2 that already starts homebrew.

> [!WARNING]
> Some trials act on the console, and eleven **write** (parental controls, play timer, clock, PIN, and, last, unlinking the phone app and deleting the parental controls, which cannot be undone). None is ticked by default, and the screen asks before it ticks one. A write trial saves the value on the SD card, changes it and puts it back; the PIN screen and the last two are the exceptions: nothing puts them back. None was run on a Switch 2 yet. Every other trial only reads.

## Install

There is no release yet. Until then, the `.nro` files of a run of [CI](https://github.com/boreale-labs/boreale-probe/actions/workflows/ci.yml) on `main` are the way to try it: copy `boreale-probe.nro` (Switch) or `boreale-probe-switch2.nro` (Switch 2) to `/switch/` on the SD card and start it from the album.

## Features

- Which services a session opens on (parental controls, play log, applications, network, clock), with a verdict.
- The read commands of the parental controls and the play log, as result codes and bytes, and what the album, the saves and the clocks answer.
- Whether a homebrew can change each parental-control setting, the play timer and the clock, one confirmed trial at a time.
- Which game is running, by every source a homebrew can ask.
- Whether the graphics library PlayGuard and Pulka draw with starts and keeps the rate, and the memory left from the album or over a game.
- HTTPS, a Lantern server on the local network, your MQTT broker (nothing published) and a short download rate, only when you tick that trial.
- Whether the SD card takes a large file, how fast, and whether one over 4 GiB (exFAT or FAT32), only when you tick that trial: the test file is erased.
- On a Switch 2, what kaiHEN says about itself and its plugins.
- A direct wireless link between two consoles, with its throughput.
- A log written line by line, in the format of the Boréale journals, and a short report.
- On the console: a journal like the apps', with its five levels and a filter by trial, and the last report.
- For PlayGuard and Pulka, function by function: what this console would let them do (possible, impossible or not measured, with the reason), on the screen and in the report.
- The report as a QR code (**Y** on the Report tab): a short plain text any phone camera reads, with nothing sent from the console.
- A trial that froze or closed the program is left out at the next start.
- Updates itself from the About tab, after checking the download. Offline by default: the Internet is used only when you ask (an update or the network trial), or once a day if you turn the update check on.

The log and the report hold no serial number, account name or PIN. [`docs/guide.md`](docs/guide.md) lists every trial and what to send back.

## Known limits

- The screen, the trials T17 to T41 and the update have not been run on a console yet.
- The answers are those of an NRO, not of a sysmodule or a kaiHEN plugin.

## Build

```sh
git submodule update --init
make test                     # host tests, no devkit needed
make                          # out/boreale-probe.nro          (devkitPro)
make PLATFORM=switch2         # out/boreale-probe-switch2.nro  (ounce-devkit)
make plugin PLATFORM=switch2  # out/plugin/, the kaiHEN plugin
```

## Layout

| Path | What |
|---|---|
| `source/` | The homebrew: trials, screen, report |
| `assets/` | The screen's landscape and display face |
| `hbgate/` | A console trial: a PIN in front of the Switch 2's homebrew menu ([guide](docs/guide.md#a-pin-in-front-of-the-homebrew-menu-console-trial-switch-2)) |
| `hbicon/` | A console trial: a Switch 2 HOME icon for the homebrew menu ([guide](docs/guide.md#a-home-icon-for-the-homebrew-menu-console-trial-switch-2)) |
| `tests/` | Host tests of the parts that need no console |
| `library/boreale-link` | Submodule: parental control calls, `key=value` files |
| `library/boreale-kit` | Submodule: console facts and the journal |

## Contributing

[`CONTRIBUTING.md`](CONTRIBUTING.md) has the build, the tests and the rules for pull requests; [`SECURITY.md`](SECURITY.md) says how to report a vulnerability privately. Releases are cut by release-please. Commits follow [Conventional Commits](https://www.conventionalcommits.org/).

## How it's made

[![Human-led, AI-assisted](https://raw.githubusercontent.com/boreale-labs/boreale/main/branding/badge-ai.svg)](https://boreale.dev/how/?utm_source=github&utm_medium=readme)

boreale-probe is built by [JigSawFr](https://github.com/JigSawFr), a full-stack
engineer who has shipped production software for years, with AI coding
assistants as part of the toolbox.

- **I decide**: architecture, scope, what ships and what doesn't.
- **AI helps write**: first drafts of code and tests, docs, and the translations.
- **I review everything**: every change is read, tested (on a real console when it touches
  the console) and signed before it reaches `main`.

Nothing in the probe calls an AI service. More on [boreale.dev](https://boreale.dev/how/?utm_source=github&utm_medium=readme).

## License and credits

GPLv3 or later (see [LICENSE](LICENSE)). The screen's code is adapted from Civ-Autoloader (MIT), stb draws the text and the pictures, the titles are in Sora (OFL): [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).

The probe was part of [boreale-link](https://github.com/boreale-labs/boreale-link) until December 2026; its history came with it.

This project is not affiliated with or endorsed by Nintendo.
