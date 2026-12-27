# Third-party code in the probe

## stb_image (public domain or MIT)

`source/third_party/stb_image.h`, by Sean Barrett and contributors,
<https://github.com/nothings/stb>. The file carries its licence text at its end.

## Sora (SIL Open Font License 1.1)

`assets/sora_semibold.ttf`, the face of the titles, by The Sora Project
Authors. Licence: [`assets/OFL-Sora.txt`](assets/OFL-Sora.txt).
`assets/sky.jpg` and `assets/trees.png` are the Horizon landscape of
[boreale-kit](https://github.com/boreale-labs/boreale-kit) (ours).

## Civ-Autoloader (MIT)

`source/probe_font.{h,c}`, `source/probe_gfx.{h,c}` and the display set-up in
`source/probe_main.c` (`try_display`, `start_display`, `start_font`) are
adapted from the Switch 2 updater of Sean's Civ-Autoloader
(`packages/installer/switch2/source/`: `font.c`, `font.h`, `ui.c`, `main.c`),
<https://github.com/SeanHeuc/Civ-Autoloader>. The layout, the texts and the
screens of the probe (`probe_view.c`) are ours.

```
MIT License

Copyright (c) 2026 Sean

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

The MIT licence is compatible with this repository's GPLv3-or-later. Only the
files of the Switch 2 updater listed above were read; none of the repository's
GPL, AGPL or other components is used.

## stb_truetype (public domain / MIT)

`source/third_party/stb_truetype.h`, v1.28, from
<https://github.com/nothings/stb> (Sean Barrett), with one change: the four
bitmap-size products that CodeQL flagged (`gbm.w * gbm.h`, `pw*ph` twice, `w * h`)
are computed as `size_t` so they cannot overflow `int` before the allocation or
the `memset`. It does not check
the font file it is given; the probe only ever hands it the console's own shared
fonts, which are system data, never a file from the SD card.

## QR Code generator (MIT)

`source/third_party/qrcodegen.{c,h}`, unchanged, v1.8.0 of
[nayuki/QR-Code-generator](https://github.com/nayuki/QR-Code-generator) (`c/`),
Copyright (c) Project Nayuki. The licence is in each file's header. The probe
draws the report's QR codes with it.

## quirc (ISC), host tests only

`tests/third_party/quirc/`, v1.2 of
[dlbeer/quirc](https://github.com/dlbeer/quirc), Copyright (C) 2010-2012 Daniel
Beer, with one change: the two image-size products in `quirc.c` that CodeQL
flagged are computed as `size_t`. Licence: [`tests/third_party/quirc/LICENSE`](tests/third_party/quirc/LICENSE).
The tests read the drawn QR codes back with it; no released file contains it.

## deko3d and drako3d (zlib licence)

The display trial (`source/probe_gpu.c`) links
[deko3d](https://github.com/devkitPro/deko3d) by fincs on the Switch and
[drako3d](https://github.com/ouncebrew/drako3d), its API for the Switch 2's GPU,
on the Switch 2. Its set-up follows the Switch video context of
[Aurore](https://github.com/boreale-labs/Aurore)
(`platforms/switch/src/switch_video.cpp`, Apache 2.0).

## libkaihen (ISC) and libounce (ISC)

The Switch 2 builds link libounce, the libnx-compatible library of the Switch 2
devkit (<https://github.com/ouncebrew/libounce>, copyright 2017-2018 libnx
Authors), and the plugin (`plugin/`) also links libkaihen's plugin runtime
(<https://github.com/ouncebrew/kaihen>). Neither is copied into this repository.
Both are under the ISC licence:

```
Copyright (c) 2026 kaiHEN contributors

Permission to use, copy, modify, and/or distribute this software for any
purpose with or without fee is hereby granted, provided that the above
copyright notice and this permission notice appear in all copies.

THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.

Copyright 2017-2018 libnx Authors
```
