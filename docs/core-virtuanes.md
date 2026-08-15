# VirtuaNES Core (NES / Famicom)

[← Back to index](README.md)

Application `virtuanes_3ds`, version string **`VirtuaNES for 3DS v1.04R`** ([`3dsimpl.cpp:350`](../src/cores/virtuanes/3ds/3dsimpl.cpp#L350)). Built with `make -f virtuanes-make`.

## Provenance

Norix's **VirtuaNES**, a Windows NES emulator, ported by bubble2k16. It is explicitly not a cycle-accurate emulator — the readme states it is *"not as accurate as FCEUX or Nestopia, but it runs at full 60 FPS for almost all games."* Accuracy was traded for the Old 3DS's 268 MHz ARM11.

The Windows heritage is still visible in the tree: `Windows.h`, `DirectSound.h` (empty stub), `VirtuaNESres.h` (27 KB of Win32 resource IDs) and `Config.cpp` (38 KB) survive as shims. `Pathlib.cpp` replaces the Win32 path API.

Fork-specific fixes to the MMC5 mapper renderer let it run **Rockman 4 Minus Infinity** and **Zelda: Legend of Link**, hacks that defeat most portable NES emulators. R-YaTian additionally cached "just the previous sliver" in the MMC5 renderer (commit `9223b9b`).

## Layout

```
src/cores/virtuanes/
├── NES/
│   ├── Nes.cpp (117 KB)      # the machine — bus, timing, frame loop
│   ├── Cpu.cpp (50 KB)       # 6502 / 2A03
│   ├── PPU.cpp (33 KB)       # picture unit — SOFTWARE renderer
│   ├── APU.cpp (19 KB)       # audio, dispatches to ApuEX/
│   ├── MMU.cpp, MMU_FCEUX.cpp  # memory management (+ FCEUX-derived parts)
│   ├── ROM.cpp, ROMDB.cpp, ines-correct.h, ROM_Patch.h, IPS.cpp
│   ├── PAD.cpp, VsUnisystem.cpp (29 KB)
│   ├── Mapper/               # 389 files — Mapper000…Mapper255 + named boards
│   ├── ApuEX/                # expansion sound chips
│   └── PadEX/                # 17 expansion peripherals
├── Palettes/                 # 8 .pal files + python converters
├── 3ds/                      # the 3DS glue (see below)
└── assets/                   # icon, cia.rsf/bnr/icn, romfs
```

### Mappers

**350 numbered mappers** (`Mapper000`…`Mapper255` and beyond) plus named board implementations for multicarts and pirate hardware: `BoardBS5`, `BoardCityFighter`, `BoardCoolBoy`, `BoardDragonFighter`, and others — 389 files in total under `NES/Mapper/`. Selection happens in `MapperFactory.cpp` (21 KB) from the iNES header, corrected against `ines-correct.h` (a 13 KB table of known-bad headers) and `ROMDB.cpp`.

This mapper breadth is the core's main selling point over more accurate but narrower emulators.

### Expansion audio (`NES/ApuEX/`)

Every Famicom expansion sound chip is implemented:

| File | Chip | Used by |
|---|---|---|
| `APU_INTERNAL.cpp` (30 KB) | 2A03 internal channels | all games |
| `APU_VRC6.cpp` | Konami VRC6 | Akumajou Densetsu |
| `APU_VRC7.cpp` + `emu2413/` | Konami VRC7 (YM2413 FM) | Lagrange Point |
| `APU_FDS.cpp` (10 KB) | Famicom Disk System | FDS titles |
| `APU_MMC5.cpp` | Nintendo MMC5 | Just Breed, Uchuu Keibitai SDF |
| `APU_N106.cpp` | Namco 163 | Erika to Satoru no Yumebouken |
| `APU_FME7.cpp` | Sunsoft 5B (YM2149) | Gimmick! |

### Expansion peripherals (`NES/PadEX/`)

17 devices: Zapper, VS Zapper, Paddle, Family Trainer, Crazy Climber, Exciting Boxing, Gyromite, Hyper Shot, Family BASIC Keyboard, Supor Keyboard, Mahjang controller, Oekaki Kids Tablet, Space Shadow Gun, Top Rider, Turbo File, VS Unisystem. Whether the 3DS frontend exposes a usable input path to each varies — most are reachable only through button mappings.

`VsUnisystem.cpp` (29 KB) implements the VS System arcade hardware including its DIP switches (`VS_Setting.h`).

## The 3DS glue (`virtuanes/3ds/`)

Only 13 files — the thinnest of the three cores, because the PPU stays in software.

| File | Role |
|---|---|
| `3dsimpl.cpp` (52 KB) | the whole `impl3ds*` contract + all menu definitions |
| `3dsimpl_gpu.cpp` (2.7 KB) | final quad draw with stretch/crop/filter |
| `palette.cpp/.h` (8.4 KB) | the 8 selectable palettes and colour de-emphasis |
| `shader{fast2,slow,slow2}.{v,g}.pica` | PICA200 shaders |

Note what is **absent** compared with the other two cores: no `3dsimpl_tilecache.cpp`, no `platform.c`. VirtuaNES needs neither.

### Initialisation

`impl3dsInitializeCore()` ([`:382`](../src/cores/virtuanes/3ds/3dsimpl.cpp#L382)):

1. `nespalInitialize(settings3DS.NESPalette)` — build the RGBA lookup.
2. Load two shaders, **choosing different programs for hardware vs emulator**:
   ```c
   if (emulator.isReal3DS) {
       gpu3dsLoadShader(0, shaderslow_shbin,  …, 0);   // copy to screen
       gpu3dsLoadShader(1, shaderfast2_shbin, …, 6);   // geometry stride 6
   } else {
       gpu3dsLoadShader(0, shaderslow_shbin,  …, 0);
       gpu3dsLoadShader(1, shaderslow2_shbin, …, 0);   // no geometry shader
   }
   ```
   Citra's geometry-shader support was unreliable, so emulators get a vertex-only path. All three cores do this.
3. `gpu3dsInitializeShaderRegistersForRenderTarget(0, 10)` / `…ForTexture(4, 14)` / `…ForTextureOffset(6)`.
4. `video3dsInitializeSoftwareRendering(512, 256, GX_TRANSFER_FMT_RGB565)` ([`:407`](../src/cores/virtuanes/3ds/3dsimpl.cpp#L407)).
5. Allocate vertex lists — **smaller buffers on emulators** than on real hardware.
6. `snd3dsSetSampleRate(...)` ([`:524`](../src/cores/virtuanes/3ds/3dsimpl.cpp#L524)).

### Per-frame

`impl3dsEmulationRunOneFrame()` ([`:756`](../src/cores/virtuanes/3ds/3dsimpl.cpp#L756)):

```c
if (!skipDrawingPreviousFrame)
    video3dsTransferFrameBufferToScreenAndSwap();   // show frame N-1 first
if (nes) {
    impl3dsEmulationPollInput();
    if (skipDrawingFrame) {
        nes->EmulateFrame(false);                   // emulate, don't draw
    } else {
        nes->ppu->SetScreenRGBAPtr((WORD*) video3dsGetCurrentSoftwareBuffer(), linecolor);
        nes->EmulateFrame(true);
    }
}
```

The PPU writes **RGB565 directly** into the shared linear buffer — there is no intermediate indexed-colour surface, because the palette lookup is folded into `linecolor`/`rgbaPalette` at render time. Displaying frame N-1 *before* emulating frame N is what hides the GPU transfer latency.

A debug block at [`:760`](../src/cores/virtuanes/3ds/3dsimpl.cpp#L760) prints mapper number and ROM CRCs on frame 59 of every second — compiled out, since `EMU_RELEASE` is always defined.

## Palettes

`palette.cpp` holds `SNesPalette palChoices[8][64]` — eight complete 64-entry NES palettes, sourced from the `.pal` files in `Palettes/` (converted by the bundled `pal2txt.py`):

| Index | Name | Description in menu |
|---|---|---|
| 0 | FCEUX | default |
| 1 | Composite Direct (FBX) | direct-capture palette |
| 2 | NES Classic (FBX) | extracted from the NES Classic Mini |
| 3 | PC-10 | PlayChoice-10 arcade |
| 4 | PVM Style D93 (FBX) | Sony PVM at D93 colour temperature |
| 5 | Smooth (FBX) | Firebrandx's "ultimate" palette |
| 6 | Sony CXA | consumer Sony TV decoder |
| 7 | Wavebeam | nakedarthur's professional palette |

Colour **de-emphasis** (the NES `$2001` bits that tint the whole screen) is applied by three factor tables — `redDeemphFactor`, `greenDeemphFactor`, `blueDeemphFactor` — expanded into `u16 rgbaPalette[16][64]`: 16 emphasis combinations × 64 colours, precomputed once so the PPU costs one array index per pixel.

## Settings exposed

Beyond the shared set ([Settings and Storage](settings-and-storage.md)), VirtuaNES's `optionMenu` offers:

* **Game screen** — top or bottom (R-YaTian's screen swap).
* **Screen stretch** — 5 modes: no stretch (1:1), fit 4:3 (320×240), fullscreen, cropped fit 4:3, cropped fullscreen.
* **Palette** — the 8 above (`settings3DS.NESPalette`).
* **Max frame skips** — off / 1 / 2 / 3 / 4.
* **Frame rate** — ROM default / force 50 / force 60.
* **SRAM save interval** — 1 s / 10 s / 60 s / off ("touch the bottom screen to save").
* **Turbo (per button)** — none, then 6 speeds from *slowest* (every 10th frame) to *extra fast* (every frame).

## Known characteristics

* Full 60 FPS on Old 3DS for the overwhelming majority of the library — the design goal.
* Accuracy is below FCEUX/Nestopia; timing-sensitive homebrew and some demos misbehave.
* `IPS.cpp` gives IPS soft-patching, so translation and hack patches can be applied without pre-patching the ROM.
* `virtuanes-make` is the only makefile that omits **`-fno-rtti`** and **`-fpermissive`** — the C++ here is cleaner than the other two cores. See [Build System](build-system.md#compiler-flags).
