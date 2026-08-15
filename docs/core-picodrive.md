# PicoDrive Core (Mega Drive / Master System / Sega CD / 32X)

[← Back to index](README.md)

Application `picodrive_3ds`, version string **`PicoDrive for 3DS v0.96R`** ([`3dsimpl.cpp:365`](../src/cores/picodrive/3ds/3dsimpl.cpp#L365)). Built with `make -f picodrive-make`. The largest and most capable of the three cores — and the only one that escalates to kernel privileges.

## It supports Sega CD and 32X. The main readme is wrong.

`readme.md` at the repository root claims:

> *"Currently supports Sega Master System and Mega Drive games only. If you want Sega CD and 32X support, Retroarch is your best bet for now."*

That sentence is **stale** — it predates PicoDrive v0.92/v0.93 and was copied forward unchanged, including into R-YaTian's fork. The evidence in the tree contradicts it:

| Evidence | Location |
|---|---|
| `pico/cd/*.c`, `pico/32x/*.c`, `cpu/sh2/*` are compiled | [`picodrive-make:110-118`](../picodrive-make#L110) |
| `-DDRC_SH2 -D_SVP_DRC` | [`picodrive-make:56`](../picodrive-make#L56) |
| `POPT_EN_32X \| POPT_EN_PWM` and the four `POPT_EN_MCD_*` flags are set | [`3dsimpl.cpp:424`](../src/cores/picodrive/3ds/3dsimpl.cpp#L424) |
| `.iso` and `.32x` are accepted extensions | [`3dsimpl.cpp:352`](../src/cores/picodrive/3ds/3dsimpl.cpp#L352) |
| `find_bios()` + `PicoLoadMedia()` with CD media types | [`3dsimpl.cpp:616`](../src/cores/picodrive/3ds/3dsimpl.cpp#L616), [`:684`](../src/cores/picodrive/3ds/3dsimpl.cpp#L684) |

`readme-picodrive.md` — the accurate one — documents Mega CD arriving in v0.92 and 32X in v0.93, and states: *"You can play Master System, Mega Drive games and Sega CD games, and 32X games."*

The [requirements](#sega-cd-requirements) below are why it may appear not to work.

## Provenance

notaz's **PicoDrive 1.92** (`platform/common/version.h`). Already heavily ARM-optimised upstream, so bubble2k16's port kept the original renderer and CPU cores and concentrated on offloading FM synthesis to the 3DS's second core.

```
src/cores/picodrive/
├── pico/
│   ├── draw.c, draw2.c, draw_arm.s, draw2_arm.s   # renderers (ARM asm is the live one)
│   ├── memory.c (40 KB), cart.c, media.c, sek.c, videoport.c, state.c
│   ├── sms.c, mode4.c                              # Master System
│   ├── 32x/                                        # 32X hardware
│   ├── cd/                                         # Sega CD / Mega CD
│   ├── carthw/  carthw.c (30 KB) + svp/            # cart mappers + SVP DSP
│   └── sound/                                      # YM2612, SN76496
├── cpu/
│   ├── cyclone/ + DrZ80/     # ARM-assembly 68000 and Z80 recompilers
│   ├── fame/ + musashi/      # portable 68000 alternatives (not selected here)
│   ├── sh2/ + sh2/mame/      # SH2 for 32X
│   └── drc/                  # the dynamic recompiler
├── platform/common/          # mmap.c (RWX memory), version.h
├── 3ds/                      # the 3DS glue — 23 files, the largest of the three
└── assets/
```

CPU selection is by makefile define: `-DEMU_C68K` picks **Cyclone** (ARM-assembly 68000), `-D_USE_DRZ80` picks **DrZ80** (ARM-assembly Z80). `fame/` and `musashi/` are compiled out.

## The 3DS glue (`picodrive/3ds/`)

23 files — the richest of the three:

| File | Role |
|---|---|
| `3dsimpl.cpp` (58 KB) | the `impl3ds*` contract + menus |
| `3dsimpl_gpu.cpp/.h`, `3dsimpl_tilecache.cpp/.h` | GPU glue; **the tile cache is inherited but unused** on the frame path |
| `3dssoundqueue.c/.h` (16 KB) | lock-free ring buffers for FM and DAC audio |
| `3dsfilereadahead.c/.h` (5 KB) | 128 KB read-ahead layer over CD image I/O |
| `cheats.c` (12 KB) | Game Genie / Action Replay decoding and application |
| `platform.c`, `debug.c`, `extern.h` | shims PicoDrive expects |
| shaders | `shaderfast2`, `shaderslow`, `shaderslow2` |

### Per-frame

[`:967`](../src/cores/picodrive/3ds/3dsimpl.cpp#L967):

```c
apply_cheats();  ROMCheatUpdate();  RAMCheatUpdate();

if (!skipDrawingPreviousFrame)
    video3dsTransferFrameBufferToScreenAndSwap();

emulator.waitBehavior = FPS_WAIT_FULL;
if (dacQueueGetLength(&dacQueue) <= soundSamplesPerGeneration * 2)
    emulator.waitBehavior = FPS_WAIT_NONE;      // audio starving — don't sleep

impl3dsEmulationPollInput();
PicoIn.skipFrame = skipDrawingFrame;
PicoDrawSetOutBuf(video3dsGetCurrentSoftwareBuffer(), 1024);   // stride: 512 px × 2 B
PicoFrame();

if (!skipDrawingFrame)      video3dsCopySoftwareBufferToTexture();
if (!skipDrawingPreviousFrame) impl3dsRenderDrawTextureToFrameBuffer();
skipDrawingPreviousFrame = skipDrawingFrame;
```

Cheats are applied **before** the frame, three times over, because Mega Drive cheating needs three different mechanisms: patch-on-load (`apply_cheats`), per-frame ROM-space rewrite (`ROMCheatUpdate`) and per-frame RAM poke (`RAMCheatUpdate`).

The renderer is upstream's ARM assembly writing straight into the shared linear buffer. **No per-plane information survives** this step — see [Rendering Pipeline](rendering.md#the-software-path-virtuanes-picodrive) for why that matters.

### Core option flags

[`:424`](../src/cores/picodrive/3ds/3dsimpl.cpp#L424):

```c
defaultConfig.s_PicoOpt =
    POPT_EN_STEREO | POPT_EN_FM | POPT_EN_PSG | POPT_EN_Z80 |
    POPT_EN_MCD_PCM | POPT_EN_MCD_CDDA | POPT_EN_MCD_GFX | POPT_EN_MCD_RAMCART |
    POPT_ACC_SPRITES |
    POPT_EN_32X | POPT_EN_PWM | POPT_DIS_IDLE_DET;
```

All four Mega CD subsystems (PCM, CDDA, the ASIC graphics processor, the RAM cart) and both 32X subsystems (the SH2 pair and PWM audio) are on by default. `POPT_ACC_SPRITES` (accurate sprite rendering) is exposed in the menu as a speed/compatibility toggle — *"faster but may freeze"* vs *"slower for better compatibility"* ([`:190`](../src/cores/picodrive/3ds/3dsimpl.cpp#L190)) — and is cleared or set at [`:1385`](../src/cores/picodrive/3ds/3dsimpl.cpp#L1385).

## The SVC hack and dynarec

This is what separates PicoDrive from the other two cores. Both the SH2 recompiler (32X) and the SVP recompiler (Virtua Racing) need memory that is simultaneously writable and executable — which a normal 3DS process cannot obtain.

[`:507`](../src/cores/picodrive/3ds/3dsimpl.cpp#L507):

```c
if (hack3dsInitializeSvcHack()) {
    if (hack3dsTestDynamicRecompilation()) {
        ctr_svchack_successful = 1;
        PicoIn.opt |= POPT_EN_DRC;
    }
}
aptSetHomeAllowed(false);
```

Note the discipline: privilege escalation is **attempted, then proven** by actually recompiling and running code, before `POPT_EN_DRC` is set. If either step fails the emulator continues with the interpreter — slower, but correct. `platform/common/mmap.c` branches on `ctr_svchack_successful` in five places to choose between RWX allocation and a plain fallback.

`aptSetHomeAllowed(false)` immediately afterwards is not incidental: with kernel patches applied, letting the HOME menu take over is unsafe.

**Practical consequence:** the escalation only succeeds from the `.cia` build with appropriate custom firmware. From `.3dsx` the DRC stays off, and 32X is unplayably slow. This is exactly what `readme-picodrive.md` means by *"32X games can only be played at a reasonable speed on a New 3DS using the .CIA version."*

## Sega CD requirements

Both must hold, or the ROM silently fails to load:

**1. BIOS files, exact names, exact directory.** `find_bios()` ([`:616`](../src/cores/picodrive/3ds/3dsimpl.cpp#L616)) probes a per-region list in order and takes the first hit:

```
sdmc:/emus3ds/picodrive_3ds/bios/
```

| Region | Candidates, in probe order |
|---|---|
| US (`*region == 4`) | `us_scd2_9306.bin`, `SegaCDBIOS9303.bin`, `us_scd1_9210.bin`, `bios_CD_U.bin` |
| EU (`*region == 8`) | `eu_mcd2_9306.bin`, `eu_mcd2_9303.bin`, `eu_mcd1_9210.bin`, `bios_CD_E.bin` |
| JP (`*region == 1 or 2`) | `jp_mcd2_921222.bin`, `jp_mcd1_9112.bin`, `jp_mcd1_9111.bin`, `bios_CD_J.bin` |

Any other region value returns 0 immediately — no BIOS, no boot.

> **Note the data root.** R-YaTian moved everything from `/3ds/` to **`/emus3ds/`**. Documentation written against bubble2k16's build (and `readme-picodrive.md`, which still says `/3ds/picodrive_3ds/bios`) points at the wrong folder for this build.

**2. `.iso` only.** The extension list is `sms,md,smd,gen,rom,bin,iso,32x` — there is **no `.cue`, no `.chd`, no `.bin`+`.cue` pairing**. A standard multi-track rip must be converted to a single ISO, which also means redbook CDDA tracks are lost. (TemperPCE, by contrast, parses `.cue` natively — see [TemperPCE Core](core-temperpce.md#cd-rom-support).)

`impl3dsLoadROM()` ([`:679`](../src/cores/picodrive/3ds/3dsimpl.cpp#L679)) calls `PicoLoadMedia(path, "/emus3ds/picodrive_3ds/carthw.cfg", find_bios, NULL)` and rejects `PM_BAD_DETECT`, `PM_BAD_CD`, `PM_BAD_CD_NO_BIOS` and `PM_ERROR` by returning `false` — with **no message distinguishing them**. A missing BIOS and a corrupt image look identical to the user.

### CD read-ahead

SD-card latency would make CD games unplayable, so `3dsfilereadahead.c` interposes a **128 KB buffer** (`CD_READ_AHEAD_BUFFER_SIZE = 65536*2`) with its own `ftell`/`fseek`/`fread` wrappers. A seek that lands inside the buffer costs nothing. `readme-picodrive.md` records a v0.93 fix here: a read-ahead bug used to make small ISOs boot into the CD player instead of the game.

## Audio

Two ring buffers in `3dssoundqueue.h` — `SOUNDQUEUE_SIZE 8192` for FM/PSG, `DACQUEUE_SIZE 4096` for the DAC — with a blocking-with-timeout API (`dacQueueWaitUntilLength`, `dacQueueWaitUntilNotFull`) so the emulation thread and mixing thread can rendezvous without a mutex.

Sample rate is model-dependent ([`setSampleRate()`, `:650`](../src/cores/picodrive/3ds/3dsimpl.cpp#L650)):

```c
int sampleRate = 30000;
APT_CheckNew3DS(&new3DS);
if (new3DS) sampleRate = 44100;
soundSamplesPerGeneration = snd3dsComputeSamplesPerLoop(sampleRate, Pico.m.pal ? 50 : 60);
PicoIn.sndRate = …;  snd3dsSetSampleRate(…);  PsndRerate(preserveState ? 0 : 1);
```

30 kHz on Old 3DS is a deliberate compromise — `readme-picodrive.md` explains the second core cannot synthesise YM2612 FM at 44.1 kHz on that hardware, and that high-pitched notes and samples suffer as a result. `setSampleRate()` is re-run whenever the region changes, with `preserveState` controlling whether `PsndRerate` keeps channel state.

A **low-pass filter** checkbox is exposed in the menu. `readme-picodrive.md` also records a PWM fix: 32X PWM samples had their DC offset removed because CSND cannot reliably play samples with significant DC bias.

## Cheats

`3ds/cheats.c` supports three formats ([`decode_cheat()`, `:74`](../src/cores/picodrive/3ds/cheats.c#L74)):

* **16-bit Game Genie** — `ABCD-EFGH` (Mega Drive)
* **8-bit Game Genie** — `DDA-AAA-XXX` (Master System)
* **Action Replay** — `AAAAAA:DDDD`

Applied through `ROMCheatUpdate()` ([`:406`](../src/cores/picodrive/3ds/cheats.c#L406)) for ROM-space codes and `RAMCheatUpdate()` ([`:453`](../src/cores/picodrive/3ds/cheats.c#L453)) for RAM pokes, both every frame.

> **Known upstream bug**, fixed in a third-party fork but not here: Mega Drive Game Genie and `AAAAAA:DDDD` Action Replay codes patch **16-bit words**, but this decoder does not record an operand width, so they are applied as 8-bit writes. See [sandraromain/emus3ds](https://github.com/sandraromain/emus3ds) (`picodrive3ds_ram_cheats_fix.patch`, August 2026), which adds a `data_size` field to `SCheat`.

## Cart hardware

`carthw.c` (30 KB) plus `carthw.cfg` — a **78-entry** database keyed by ROM, selecting mappers for SSF2/SSF1 bank switching, EEPROM types (`eeprom_spi.c`), Pier Solar, and the pirate/multicart mappers. R-YaTian imported additional mappers from libretro in December 2023 (commits `Implement standard/ssf2 mapper`, `Implement more mapper from libretro`) and fixed *Demons of Asteborg* in the process.

`carthw/svp/` is the Sega Virtua Processor (Virtua Racing), with its own recompiler enabled by `-D_SVP_DRC`.

## Settings exposed

The richest option set of the three cores:

* **Screen stretch — 8 modes** (vs 5 for the other cores), because the Mega Drive has both H32 and H40 widths and both NTSC and PAL aspect ratios: no stretch, width-only NTSC 4:3 (320 px), NTSC 4:3 (320×240), PAL 5:4 (300×240), fullscreen, plus cropped variants of the last three.
* **Region** — ROM default / US / Europe / Japan. Changing it re-derives the frame rate *and* the sample rate.
* **Frame rate** — follow ROM/region / force 50 / force 60.
* **Controller type** — 3-button or 6-button pad.
* **Button mapping** — A, B, C, X, Y, Z, Mode, Start (two slots per 3DS button, plus per-button turbo speed 0–10).
* **Accurate sprites** — the speed/compatibility toggle described above.
* **Low-pass filter**, **volume boost** gauge (0–8, default 4).
* Plus the shared global set: language, theme, font, linear filter, game screen, hide bottom text, disable 3D slider, auto save-state.

## Known characteristics

From `readme-picodrive.md`'s change history and the code:

* Old 3DS: CD games need 1–2 frame skips; New 3DS runs them well. 32X needs New 3DS **and** the CIA build.
* **Virtua Fighter** and **Virtua Racing Deluxe** crash — the readme notes RetroArch's versions crash identically, so this is upstream 32X, not the port.
* The ASM 32X renderer needed fixing to stop crashing (Blackthorne).
* SRAM is saved next to the ROM as `.sram`; battery-backed CD RAM was added in v0.94.
* Save states are `.sta` (auto) and `.st0`…`.stN` (slots), also next to the ROM — see [Save States and Cheats](saves-and-cheats.md).
* Region-locked games can hang on the region-warning screen; issue [#4](https://github.com/R-YaTian/emus3ds/issues/4) on R-YaTian's tracker documents a workaround.
* Issue [#5](https://github.com/R-YaTian/emus3ds/issues/5) — out-of-sync sound — is open.
