# TemperPCE Core (TurboGrafx-16 / PC-Engine)

[← Back to index](README.md)

Application `temperpce_3ds`, version string **`TemperPCE for 3DS v1.04R`** ([`3dsimpl.cpp:346`](../src/cores/temperpce/3ds/3dsimpl.cpp#L346)). Built with `make -f temperpce-make`.

**This is the only core of the three that renders on the GPU** — its structure is the closest thing in this repository to snes9x_3ds.

## Provenance

Exophase's **Temper**, originally written for the GP2X, then Dingoo, then GCW-Zero. `src/cores/temperpce/README.md` is still the GCW0 readme. bubble2k16 ported the GCW0 branch and replaced its software rasteriser with a PICA200 renderer.

The readme is candid about the trade: *"This port heavily relies on the 3DS's 3D GPU hardware to achieve 60 FPS (or close to 60 with frame skips). Since we are using the hardware, some games that utilise special palette effects may not work so well."*

## Layout

```
src/cores/temperpce/
├── cpu.c (132 KB)            # HuC6280 (65C02 derivative + integrated PSG/timer/IO)
├── video.c (155 KB)          # VDC — the original SOFTWARE renderer (mostly bypassed)
├── video_hw.cpp (33 KB)      # THE 3DS GPU RENDERER (added by the port)
├── vsect.cpp/.h              # vertical section tracking
├── memory.c (44 KB)          # bank switching, MPR registers
├── psg.c (28 KB)             # 6-channel wavetable PSG
├── adpcm.c (16 KB)           # CD-ROM² ADPCM
├── cd.c (38 KB)              # CD-ROM² subsystem
├── bin_cue.c (29 KB)         # .cue sheet parser + track handling
├── arcade_card.c (23 KB)     # Arcade Card mapper
├── main.c, io.c, irq.c, timer.c, event.c, screen.c
├── menu.c (55 KB)            # original Temper menu — DEAD, the 3DS frontend replaces it
├── debug.c, disasm.c, op_list.h
├── arm/                      # ARM assembly helpers
├── 3ds/                      # the 3DS glue
└── assets/
```

`cpu.c` at 132 KB and `video.c` at 155 KB are large because both are heavily macro-expanded — Temper generates specialised opcode and rendering paths at compile time.

## The 3DS glue (`temperpce/3ds/`)

15 files, including the tile cache the other cores lack:

| File | Role |
|---|---|
| `3dsimpl.cpp` (58 KB) | the `impl3ds*` contract + menus |
| `3dsimpl_gpu.cpp/.h` | final composition, side borders |
| `3dsimpl_tilecache.cpp/.h` (9 KB) | the VDC tile atlas — **live**, unlike PicoDrive's copy |
| `platform.c` (11 KB) | platform shims Temper expects (file I/O, config paths) |
| shaders | `shaderfast2`, `shaderslow`, `shaderslow2` |

### Hardware rendering (`video_hw.cpp`)

The PC-Engine VDC is reproduced with the same techniques snes9x_3ds uses for the SNES PPU:

**Priority becomes depth.** Fixed depth constants ([`video_hw.cpp:25`](../src/cores/temperpce/video_hw.cpp#L25)):

```c
int bg_depth     = 3 << 8;                 // background
int spr_depth[2] = {2 << 8, 4 << 8};       // sprites behind / in front of BG
```

The `<< 8` shift matches the vertex attribute packing — depth occupies the high bits of the Y attribute, exactly as in the shared shader lineage.

**Tiles become an atlas.** `cache_tile()` / `cache_pattern()` decode VRAM into the 1024×1024 RGBA5551 texture; `cache3dsGetTexturePositionFast(tile_number * 32, palette_idx)` ([`:98`](../src/cores/temperpce/video_hw.cpp#L98)) resolves a slot per draw. `reset_video_hw()` clears a 2048 × 32 (tile × palette) mapping table — the PC-Engine has 2048 tiles and 32 palettes.

**Mid-frame changes become vertical sections.** [`vsect.h`](../src/cores/temperpce/vsect.h) — whose include guard is still `_PPUVSECT_H_`, betraying its snes9x_3ds origin — tracks `{StartY, EndY, Value, Value2, Value3, Value4}` runs so a register changed mid-screen does not force a full redraw. This is the same mechanism as snes9x_3ds's `ppuvsect.cpp`, generalised to four values.

**SuperGrafx.** `video.h` declares a second VDC (`vdc_b`) and the VPC priority controller (`vpc_struct vdp`, `vpc_select_enum`), so the dual-VDC SuperGrafx hardware is modelled.

### Per-frame

`impl3dsEmulationRunOneFrame()` ([`:895`](../src/cores/temperpce/3ds/3dsimpl.cpp#L895)) — note it does **not** call `video3dsTransferFrameBufferToScreenAndSwap()` first, because there is no software buffer:

```c
impl3dsEmulationPollInput();
if (!skipDrawingFrame)
    currentFrameIndex ^= 1;
gpu3dsUseShader(1);
gpu3dsSetRenderTargetToTexture(emuMainScreenHWTarget, emuDepthForScreens);
update_frame(skipDrawingFrame);        // emits GPU geometry as the VDC renders
if (config.cd_loaded)
    update_cdda();
…
gpu3dsDrawVertexes();
```

GPU resources allocated at [`:431`](../src/cores/temperpce/3ds/3dsimpl.cpp#L431):

| Resource | Size | Location |
|---|---|---|
| `emuTileCacheTexture` | 1024×1024 RGBA5551 | linear RAM |
| `emuMainScreenHWTarget` | 512×256 RGBA8 | VRAM (0.25 MB) |
| `emuMainScreenTarget[0..1]` | 512×256 RGBA8 | linear RAM (0.25 MB each) |
| `emuDepthForScreens` | 512×256 RGBA8 | VRAM (0.25 MB) |

## CD-ROM² support

TemperPCE's CD support is materially better integrated than PicoDrive's:

* **`.cue` is a first-class ROM extension** — `impl3dsRomExtensions = "pce,cue"` ([`:333`](../src/cores/temperpce/3ds/3dsimpl.cpp#L333)). `bin_cue.c` parses the sheet and handles multi-track layouts, so standard `.cue`/`.bin` rips work directly. (Contrast PicoDrive, which accepts only `.iso`.)
* **System cards are user-selectable** from the menu ([`:151`](../src/cores/temperpce/3ds/3dsimpl.cpp#L151)) rather than auto-detected:

  | Option | File |
  |---|---|
  | CD-ROM v1 | `syscard1.pce` |
  | CD-ROM v2 | `syscard2.pce` |
  | CD-ROM v3 | `syscard3.pce` |
  | Arcade CD | `syscard3.pce` + Arcade Card |

  Stored in `settings3DS.OtherOptions[SETTINGS_BIOS]`. Changing it **restarts the ROM** — the menu text says so explicitly.
* **BIOS location**: `sdmc:/emus3ds/temperpce_3ds/syscards/`.
* **Arcade Card** — `arcade_card.c` implements the 2 MB expansion mapper; `initialize_arcade_card()` at [`:408`](../src/cores/temperpce/3ds/3dsimpl.cpp#L408), `reset_arcade_card()` at [`:688`](../src/cores/temperpce/3ds/3dsimpl.cpp#L688).
* **ADPCM and CDDA** are separate paths: `adpcm.c` for the CD-ROM² ADPCM channel, `update_cdda()` per frame for redbook audio.

### CDDA pacing

When a CD game is running, the frame pacer is overridden from the CDDA buffer occupancy ([`:922`](../src/cores/temperpce/3ds/3dsimpl.cpp#L922)):

```c
#define SYNC_SAMPLES (735 * 2 * 2)
if (config.cd_loaded && cd.has_samples) {
    int diff = cd.cdda_audio_buffer_index - cd.cdda_audio_read_buffer_index;
    if (diff < 0) diff += CD_AUDIO_BUFFER_SIZE;
    if (diff < SYNC_SAMPLES)
        emulator.waitBehavior = FPS_WAIT_NONE;   // stop sleeping, refill the ring
}
```

`735` is one NTSC frame of 44.1 kHz audio; `SYNC_SAMPLES` is therefore two frames of stereo headroom. See [Audio and Timing](audio-and-timing.md#waitbehavior--the-audio-override).

## Audio

Fixed configuration — the simplest of the three cores ([`:394`](../src/cores/temperpce/3ds/3dsimpl.cpp#L394)):

```c
snd3dsSetSampleRate(true, 44100, 60, true);   // stereo, 44.1 kHz, 60 loops/s, own thread
```

No Old/New 3DS distinction; the PSG is cheap enough to run at full rate everywhere.

## Settings exposed

Shared set plus:

* **Game screen** (top/bottom), **screen stretch** (5 modes), **max frame skips**, **frame rate**, **SRAM interval**, **turbo speeds** — identical to VirtuaNES.
* **BIOS / system card** picker (above) — the one genuinely PC-Engine-specific option.
* **Button mapping** targets the PC-Engine's own layout: `I`, `II`, `III`, `IV`, `V`, `VI`, `SELECT`, `RUN` ([`:110-118`](../src/cores/temperpce/3ds/3dsimpl.cpp#L110)) — the 6-button Avenue Pad 6 set.

## Known characteristics

* The GPU renderer breaks games that rely on unusual per-line palette manipulation — an acknowledged trade in the readme.
* `menu.c` (55 KB) is Temper's own portable menu system and is **dead code** here; the 3DS frontend supplies the UI.
* `temperpce-make` is the only makefile still on **`gnu++17`** — the other two moved to `gnu++23`. Something in this core does not compile under the newer standard; raising it is not a free change.
* Save states use the extension `.sav` alongside the ROM. See [Save States and Cheats](saves-and-cheats.md).
