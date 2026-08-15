# Settings, Configuration and SD Card Layout

[← Back to index](README.md)

## Settings model

One global object, `SSettings3DS settings3DS` — **declared** in the shared [`3dsinterface.h:14-110`](../src/3ds/3dsinterface.h#L14) but **defined by each core**, so its storage lives in `<core>/3ds/3dsimpl.cpp`.

The struct is plain `int` fields with C++ default member initialisers. There are no enums, no namespaces and no `ButtonMapping` template — every value is a bare `int` whose legal range exists only in the config clamp and the menu picker.

### Global settings

| Field | Meaning |
|---|---|
| `ScreenStretch` | 0 = none, 1 = fit 4:3, 2 = fullscreen, 3/4 = cropped variants, **5–7 PicoDrive-only** (PAL 5:4, cropped PAL, width-only NTSC) |
| `StretchWidth`, `StretchHeight`, `CropPixels` | derived, not persisted directly |
| `Font` | 0 Tempesta, 1 Ronda, 2 Arial |
| `NESPalette` | VirtuaNES only — 0–7, see [VirtuaNES Core](core-virtuanes.md#palettes) |
| `HideUnnecessaryBottomScrText` | suppress the FPS line and "touch screen for menu" hint |
| `UseGlobalButtonMappings`, `UseGlobalTurbo`, `UseGlobalVolume`, `UseGlobalEmuControlKeys` | per-category "apply globally" switches |
| `GlobalButtonMapping[10][4]`, `GlobalTurbo[8]`, `GlobalVolume` | the global copies |
| `GlobalButtonHotkeyOpenMenu`, `GlobalButtonHotkeyDisableFramelimit` | hotkey chords (held-key bitmasks) |
| `Disable3DSlider` | skip the parallax-barrier check — see [Rendering](rendering.md#the-3d-slider-is-a-sharpness-toggle-not-stereo) |
| `GameScreen` | 0 = game on top, 1 = game on bottom (R-YaTian's screen swap) |
| `Theme` | 0 Original, 1 Dark mode |
| `Language` | 0 `zh_Hans`, 1 `en_US` — see [i18n](i18n.md) |
| `ScreenFilter` | 0 nearest, 1 linear (ignored when stretch = none) |

### Per-game settings

`MaxFrameSkips` (0–4), `ForceFrameRate`, `Turbo[8]`, `ButtonMapping[10][4]`, `TicksPerFrame` (derived), `Volume`, `PaletteFix`, `AutoSavestate`, `SRAMSaveInterval`, `ButtonHotkeyOpenMenu`, `ButtonHotkeyDisableFramelimit`.

### The escape hatch

```c
int OtherOptions[50];   // Use this to store other options.
```

Cores index this with their own `SETTINGS_*` constants rather than extending the struct. In use today:

| Core | Slots |
|---|---|
| PicoDrive | `SETTINGS_ALLSPRITES`, `SETTINGS_IDLELOOPPATCH`, `SETTINGS_CONTROLLERTYPE`, `SETTINGS_REGION`, `SETTINGS_LOWPASSFILTER` |
| TemperPCE | `SETTINGS_BIOS` (system card selection) |

The array is **not namespaced** — two cores may use the same index for different meanings, which is harmless only because a build contains one core.

## Config file format

Written and read by [`3dsconfig.cpp`](../src/3ds/3dsconfig.cpp). It looks like `key=value` text, but the implementation is **strictly positional**:

```c
void config3dsReadWriteInt32(const char *format, int *value,
                             int minValue = 0, int maxValue = 0xffff)
{
    if (WriteMode) { snprintf(tempBuffer, 1023, format, *value); strcat(fileBuffer, …); }
    else           { fscanf(fp, format, value); clamp(*value, minValue, maxValue); }
}
```

The **format string is the key**. Reading is a sequence of `fscanf` calls in exactly the order the writer emitted them. Consequences:

* **Order is load-bearing.** Inserting a new setting anywhere but the end desynchronises every subsequent `fscanf` and silently corrupts the rest of the file. This is why the code carries `// v0.92 options`, `// v0.94 options` and `// New options come here.` markers ([`picodrive/3ds/3dsimpl.cpp:1205-1210`](../src/cores/picodrive/3ds/3dsimpl.cpp#L1205)) — **append only**.
* **There is no version negotiation.** The `#v1` line is emitted as a comment via `config3dsReadWriteInt32("#v1\n", NULL, 0, 0)` and never compared against anything. Contrast snes9x_3ds, which reads `# v<x.y>` and skips keys newer than the file.
* **A short (older) file leaves later fields untouched.** `fscanf` simply fails at EOF, which is why the readers assign defaults before reading. But the clamp still runs on whatever was there.
* **The default range is `[0, 0xffff]`.** Many calls omit min/max — e.g. `config3dsReadWriteInt32("Region=%d\n", &settings3DS.OtherOptions[SETTINGS_REGION])` — so a garbage value is clamped to something plausible-but-wrong rather than rejected.
* Writes are buffered into a 4096-byte static `fileBuffer` and flushed on overflow.
* `fp` is a **static singleton**; `config3dsOpenFile()` returns `false` if a previous file was not closed, and every subsequent read/write becomes a silent no-op.

See [Developer Gotchas](developer-gotchas.md#3dsconfig-format-string-and-off-by-one) for two defects in this module.

### Keys

Global file (`/emus3ds/<app>.cfg`), in order:

```
#v1
# Do not modify this file or risk losing your settings.
ScreenStretch, HideUnnecessaryBottomScrText, Font,
UseGlobalButtonMappings, UseGlobalTurbo, UseGlobalVolume,
TurboA..TurboR, Vol, Dir, ROM, AutoSavestate, TurboZL, TurboZR,
ButtonMap{A,B,X,Y,L,R,ZL,ZR,SELECT,START}_{0,1},
UseGlobalEmuControlKeys,
ButtonMappingDisableFramelimitHold_0, ButtonMappingOpenEmulatorMenu_0,
LowPassFilter,
Disable3DSlider, GameScreen, Theme, Language, ScreenFilter
```

`Dir` and `ROM` persist the browser's last directory and last selected ROM, so the app reopens where you left it.

Per-game file (`<rom>.cfg`), in order:

```
#v1
# Do not modify this file or risk losing your settings.
Frameskips, Framerate, TurboA..TurboR, Vol,
AllSprites, IdleLoopPatch, TurboZL, TurboZR,
ButtonMap*_{0,1},
ButtonMappingDisableFramelimitHold, ButtonMappingOpenEmulatorMenu, PalFix,
InputType,                # v0.92
Region                    # v0.94
```

Note that only **2 of the 4** button-mapping slots are persisted (`j < 2`), though `ButtonMapping` is `[10][4]`.

## SD card layout

There are two distinct locations, and this trips people up.

### Application data — `sdmc:/emus3ds/`

```
sdmc:/emus3ds/
├── virtuanes_3ds.cfg                    # global config, per application
├── temperpce_3ds.cfg
├── picodrive_3ds.cfg
├── gbk.bin                              # 2 MB GBK font table (Chinese glyphs)
├── picodrive_3ds/
│   ├── carthw.cfg                       # 78-entry cart-hardware database
│   └── bios/                            # Sega CD BIOS — see core-picodrive.md
│       ├── bios_CD_U.bin  bios_CD_E.bin  bios_CD_J.bin
│       └── us_scd2_9306.bin  eu_mcd2_9306.bin  jp_mcd2_921222.bin  …
└── temperpce_3ds/
    └── syscards/                        # syscard1.pce, syscard2.pce, syscard3.pce
```

> **This root changed.** bubble2k16's builds used `sdmc:/3ds/<app>/`. R-YaTian moved everything to `sdmc:/emus3ds/`. `readme-picodrive.md` was never updated and still documents `/3ds/picodrive_3ds/bios` — following it puts the BIOS where this build will not look.

### Per-game data — *next to the ROM*

Everything game-specific is written beside the ROM file, with the extension replaced by `file3dsReplaceFilenameExtension()`:

| Extension | Contents | Core |
|---|---|---|
| `.cfg` | per-game settings | all |
| `.sram` | battery-backed SRAM | PicoDrive |
| `.sav` | save data | TemperPCE |
| `.sta` | auto save state (slot 0) | PicoDrive |
| `.st0` … `.stN` | numbered save-state slots | PicoDrive |
| `.chx` | cheats | all |

So a folder of ROMs becomes a folder of ROMs *and their saves* — portable and self-contained, but it means the SD card's ROM directory must be writable and gets cluttered. There is no centralised `savestates/` or `configs/` directory as in snes9x_3ds.

## Applying settings

`impl3dsApplyAllSettings(bool updateGameSettings)` is the single funnel: it recomputes `StretchWidth`/`StretchHeight`/`CropPixels` from `ScreenStretch`, pushes volume and filters into the core, copies the global control arrays over the per-game ones where the matching `UseGlobal*` flag is set, and re-derives `TicksPerFrame` from `impl3dsGetROMFrameRate()`. It returns `true` if anything changed.

`impl3dsCopyMenuToOrFromSettings(bool copyMenuToSettings)` is the menu bridge, run in both directions when the pause menu opens and closes.

For PicoDrive a region change also triggers `setSampleRate()` and `PsndRerate()` — see [PicoDrive Core](core-picodrive.md#audio).

## Absent by comparison

No per-game asset packs, no thumbnail caches, no directory cache, no `mappings.txt` name aliasing, no session log, no bezel/background overrides, no save-state screenshots. Asset matching does not exist because there are no assets to match.
