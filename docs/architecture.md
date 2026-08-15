# High-Level Architecture

[← Back to index](README.md)

The project is a **shared frontend plus one pluggable core**, selected at *build* time. Each of the three makefiles compiles the whole of `src/3ds/` together with exactly one core directory, producing a self-contained application. There is no runtime core switching and no dynamic loading.

```
┌─────────────────────────────────────────────────────────────────┐
│  Shared 3DS frontend (src/3ds/) — identical in all 3 builds      │
│  3dsmain    — app shell, menus, emulation loop, frame pacing    │
│  3dsgpu     — GPU wrapper (legacy libctru API + gpulib shim)    │
│  3dsvideo   — software-buffer ↔ texture ↔ screen plumbing       │
│  3dssound   — CSND ring buffer + mixing thread (2nd core)       │
│  3dsmenu/3dsui/3dsthemes/3dsfont — second-screen UI             │
│  3dsinput/3dsfiles/3dsconfig/3dscheat/3dsgettext/3dshack/…      │
└───────────────────────────▲─────────────────────────────────────┘
                            │ impl3ds* contract (3dsinterface.h)
┌───────────────────────────┴─────────────────────────────────────┐
│  EXACTLY ONE core, chosen by which makefile you invoke          │
│                                                                 │
│  src/cores/virtuanes/   NES        + virtuanes/3ds/3dsimpl.cpp  │
│  src/cores/temperpce/   PC-Engine  + temperpce/3ds/3dsimpl.cpp  │
│  src/cores/picodrive/   Mega Drive + picodrive/3ds/3dsimpl.cpp  │
└─────────────────────────────────────────────────────────────────┘
```

The frontend contains **zero console-specific code**. Every console difference is expressed through the contract below.

## The `impl3ds*` contract

Declared in [`src/3ds/3dsinterface.h`](../src/3ds/3dsinterface.h) — a well-commented header that is the single best starting point for the codebase. Each core provides one `3dsimpl.cpp` implementing all of it.

### Data the core must export

| Symbol | Purpose |
|---|---|
| `impl3dsRomExtensions` | Comma-separated extension filter for the file browser (`"nes,fds"`, `"pce,cue"`, `"sms,md,smd,gen,rom,bin,iso,32x"`) |
| `impl3dsTitleImage` / `impl3dsTitleText` | Splash PNG name and the version string shown bottom-right in the menu |
| `input3dsDKeys[4]` | The console's UP/DOWN/LEFT/RIGHT joypad bitmasks |
| `input3dsValidButtonMappings[10]` | Which console buttons may be bound (D-pad excluded) |
| `input3dsDefaultButtonMappings[10]` | Defaults for the 3DS A, B, X, Y, L, R, ZL, ZR, SELECT, START |
| `optionMenu[]`, `controlsMenu[]`, `cheatMenu[]` | Menu tabs, built by the core so it can expose its own settings |

### Lifecycle

```
impl3dsInitializeCore()      once at boot — must call snd3dsSetSampleRate() here
impl3dsLoadROM(path)         per ROM
impl3dsGetROMFrameRate()     → 50 or 60, drives settings3DS.TicksPerFrame
impl3dsResetConsole()
impl3dsEmulationBegin()      entering the emulation loop
  impl3dsPrepareForNewFrame()
  impl3dsEmulationRunOneFrame(firstFrame, skipDrawingFrame)   ← the heartbeat
impl3dsEmulationPaused()     bottom screen touched → pause menu
impl3dsFinalize()
```

### Audio (called from the mixing thread, other core)

```
impl3dsGenerateSoundSamples(n)
impl3dsOutputSoundSamples(n, leftSamples, rightSamples)
```

### Settings, saves and cheats

`impl3dsInitializeDefaultSettingsGlobal/ByGame`, `impl3dsReadWriteSettingsGlobal/ByGame(writeMode)`, `impl3dsApplyAllSettings`, `impl3dsCopyMenuToOrFromSettings`, `impl3dsOnMenuSelected`, `impl3dsOnMenuSelectedChanged`, `impl3dsSaveState(slot)`, `impl3dsLoadState(slot)`, `impl3dsClearAllCheats`, `impl3dsAddCheat`, `impl3dsSetCheatEnabledFlag`.

### The shared settings object

`SSettings3DS settings3DS` ([`3dsinterface.h:14-110`](../src/3ds/3dsinterface.h#L14)) is declared in the shared header but **defined by each core**, so a core may extend behaviour through the deliberately generic `int OtherOptions[50]` array. See [Settings and Storage](settings-and-storage.md).

## Per-frame control flow

```
3dsmain: emulatorLoop()                                  (3dsmain.cpp:903)
  ├─ svcGetSystemTick()  → startFrameTick
  ├─ aptMainLoop()  → break if appExiting/appSuspended
  ├─ gpu3dsStartNewFrame()
  ├─ if game screen is TOP and slider enabled:
  │     gfxSet3D(true) → gpu3dsCheckSlider()             (parallax barrier, NOT stereo)
  ├─ updateFrameCount()                                  (FPS text every 60 frames)
  ├─ input3dsScanInputForEmulation() (+ …2P)
  ├─ impl3dsEmulationRunOneFrame(firstFrame, skipDrawingFrame)
  └─ frame pacing: skew accumulator → skip drawing OR svcSleepThread()

audio thread (core 1/syscore): snd3dsMixingThread()      (3dssound.cpp:177)
  └─ snd3dsMixSamples()                                  (3dssound.cpp:88)
       ├─ impl3dsGenerateSoundSamples(samplesPerLoop)
       ├─ position arithmetic against snd3dsGetSamplePosition()
       ├─ impl3dsOutputSoundSamples(n, &left[p], &right[p])
       └─ every 8th block: CSND_FlushDataCache(...)
```

### What each core does inside `impl3dsEmulationRunOneFrame`

The three cores diverge sharply here, and this is the most important structural fact in the project:

| Core | Path |
|---|---|
| **VirtuaNES** ([`3dsimpl.cpp:756`](../src/cores/virtuanes/3ds/3dsimpl.cpp#L756)) | `video3dsTransferFrameBufferToScreenAndSwap()` → point the PPU at `video3dsGetCurrentSoftwareBuffer()` → `nes->EmulateFrame()` → upload → draw |
| **PicoDrive** ([`3dsimpl.cpp:967`](../src/cores/picodrive/3ds/3dsimpl.cpp#L967)) | cheats → `PicoDrawSetOutBuf(video3dsGetCurrentSoftwareBuffer(), 1024)` → `PicoFrame()` → `video3dsCopySoftwareBufferToTexture()` → draw |
| **TemperPCE** ([`3dsimpl.cpp:895`](../src/cores/temperpce/3ds/3dsimpl.cpp#L895)) | `gpu3dsUseShader(1)` → `gpu3dsSetRenderTargetToTexture(...)` → `update_frame()` emits **GPU geometry** → `gpu3dsDrawVertexes()` |

So VirtuaNES and PicoDrive are *software renderers with a texture blit*; TemperPCE is a *hardware renderer* in the same spirit as snes9x_3ds. See [Rendering Pipeline](rendering.md).

### Audio-driven pacing override

Both PicoDrive and TemperPCE can push back on the frame pacer when their audio queue is about to starve, by writing `emulator.waitBehavior`:

```c
// picodrive/3ds/3dsimpl.cpp:982
emulator.waitBehavior = FPS_WAIT_FULL;
if (dacQueueGetLength(&dacQueue) <= soundSamplesPerGeneration * 2)
    emulator.waitBehavior = FPS_WAIT_NONE;      // don't sleep — catch up now
```

TemperPCE does the same against the CDDA buffer when a CD game is loaded ([`3dsimpl.cpp:922`](../src/cores/temperpce/3ds/3dsimpl.cpp#L922)). `emulatorLoop()` consumes the flag when deciding how long to sleep, then resets it to `FPS_WAIT_FULL` every frame — a core must re-assert it each frame. See [Audio and Timing](audio-and-timing.md#frame-pacing).

## Application state machine

`emulator.emulatorState` holds `EMUSTATE_PAUSEMENU` / `EMUSTATE_EMULATE` / `EMUSTATE_END`; `main()` ([`3dsmain.cpp:1071`](../src/3ds/3dsmain.cpp#L1071)) alternates between `menuPause()` and `emulatorLoop()`. `emulatorLoop()` breaks out whenever the state stops being `EMUSTATE_EMULATE`, or on APT suspend/exit.

Startup order is fixed in `emulatorInitialize()` ([`3dsmain.cpp:729`](../src/3ds/3dsmain.cpp#L729)):

```
file3dsInitialize → gpu3dsInitialize → impl3dsInitializeCore → snd3dsInitialize
  → ui3dsInitialize → romfsInit → osSetSpeedupEnable(1) → enableAptHooks
  → emulatorSettingsLoad(global) → optional screen swap → srvInit
```

Note that `impl3dsInitializeCore()` runs **before** `snd3dsInitialize()` — that is why the contract requires the core to call `snd3dsSetSampleRate()` from inside it, and why the sample rate cannot be changed afterwards.
