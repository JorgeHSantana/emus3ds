# The Shared 3DS Platform Layer

[← Back to index](README.md)

Everything under `src/3ds/` — 48 files, compiled identically into all three applications. GPU modules (`3dsgpu`, `3dsvideo`, `gpulib`) are covered in [Rendering Pipeline](rendering.md); audio (`3dssound`) in [Audio and Timing](audio-and-timing.md); menus (`3dsmenu`, `3dsui`, `3dsthemes`, `3dsfont`, `3dsgbk`) in [Menu and UI](menu-ui.md); translation (`3dsgettext`) in [i18n](i18n.md).

## `3dsmain.cpp` — application shell

The largest shared file (33 KB) and the only one containing an `int main()`.

* **`main()`** ([`:1071`](../src/3ds/3dsmain.cpp#L1071)): `emulatorInitialize()` → logo → `ui3dsSetFont()` → `ui3dsSetLanguage()` → alternate `menuPause()` / `emulatorLoop()` until `appExiting`.
* **`emulatorInitialize()`** ([`:729`](../src/3ds/3dsmain.cpp#L729)): strict subsystem order — files → GPU → **core** → sound → UI → romfs → `osSetSpeedupEnable(1)` → APT hooks → load global settings → optional screen swap → `srvInit()`. The core comes up *before* audio because `impl3dsInitializeCore()` is contractually required to call `snd3dsSetSampleRate()`.
* **`emulatorFinalize()`** ([`:792`](../src/3ds/3dsmain.cpp#L792)): reverse teardown with two `gspWaitForVBlank()` calls straddling `gpu3dsWaitForPreviousFlush()` before the sound and GPU shutdowns.
* **`emulatorLoop()`** ([`:903`](../src/3ds/3dsmain.cpp#L903)): the per-frame sequence and the frame pacer. Detailed in [Architecture](architecture.md#per-frame-control-flow) and [Audio and Timing](audio-and-timing.md#frame-pacing).
* **`menuPause()`** ([`:459`](../src/3ds/3dsmain.cpp#L459)): builds the in-game tab set — `模拟器` (Emulator) and `设置` (Settings) plus the core's `optionMenu`/`controlsMenu`/`cheatMenu`. With no ROM loaded only two tabs exist: `选项` (Options) and `选择 ROM` (Select ROM), built at [`:346`](../src/3ds/3dsmain.cpp#L346).
* **`emulatorLoadRom()`** ([`:157`](../src/3ds/3dsmain.cpp#L157)) and **`menuSelectFile()`** ([`:339`](../src/3ds/3dsmain.cpp#L339)) drive ROM selection; `fileMenu[]` is a flat `MAX_FILES`-entry array rebuilt on each directory change by `fileGetAllFiles()` ([`:225`](../src/3ds/3dsmain.cpp#L225)).
* **`swapScreenTransition()`** ([`:117`](../src/3ds/3dsmain.cpp#L117)) and `clearScreen()` implement R-YaTian's screen-swap feature — the game can be moved to the bottom screen and the menu to the top (`settings3DS.GameScreen`).
* **`updateFrameCount()`** ([`:852`](../src/3ds/3dsmain.cpp#L852)): recomputes the FPS/skip counters every 60 frames; suppressed by `settings3DS.HideUnnecessaryBottomScrText`.

Menu string literals here are Simplified Chinese wrapped in `getText(...)`; see [i18n](i18n.md).

## Other platform modules

| Module | Role |
|---|---|
| `3dsinput` | `input3dsScanInputForEmulation()` does the single `hidScanInput()` per frame and maps 3DS buttons through the 4-slot-per-button mapping table with turbo alternation. `input3dsScanInputForEmulation2P()` reads **player 2 over UDP** (see `inputRedirect`). `input3dsGetCurrentKeysHeld()` feeds the fast-forward hotkey check in `emulatorLoop()` |
| `3dsfiles` | Directory navigation only — `file3dsInitialize`, `file3dsGetCurrentDir`, `file3dsGoToParentDirectory`, `file3dsGoToChildDirectory`, plus the widely used `file3dsReplaceFilenameExtension()`. Sorting is pinyin-aware for Chinese filenames. **There is no directory cache and no shared I/O buffer** — both exist in snes9x_3ds and neither was ported here |
| `3dsconfig` | Minimal `key=value` reader/writer: `config3dsOpenFile` ([`:13`](../src/3ds/3dsconfig.cpp#L13)), `config3dsReadWriteInt32` (with min/max clamping), `config3dsReadWriteString`, `config3dsCloseFile`. **Unversioned** — there is no `# v<x.y>` header and no forward-compatibility skipping |
| `3dscheat` | Shared cheat file handling over a `SCheat cheats[MAX_CHEATS + 1]` array; parses/writes the text format and drives `cheatMenu[]`. Code *interpretation* is delegated to the core via `impl3dsAddCheat()`. See [Save States and Cheats](saves-and-cheats.md) |
| `3dsexit` | APT hooks ([`3dsexit.cpp`](../src/3ds/3dsexit.cpp)): `ONEXIT` → `appExiting`; `ONSUSPEND`/`ONSLEEP` → `appSuspended`, stop audio and call `impl3dsEmulationPaused()`; `ONRESTORE`/`ONWAKEUP` → also set `appSuspended` so the loop breaks and re-enters cleanly |
| `3dsopt` | Profiling buckets (`t3dsStartTiming`/`t3dsEndTiming`, 100 slots) used throughout the audio and frame paths. Unlike snes9x_3ds's `3dstimer` there is no in-game toggle — output is inspected by rebuilding |
| `3dsmatrix` | Small 4×4 matrix helpers for the orthographic projections held in `SGPUTexture::Projection` |
| `3dshack` | The kernel-privilege escalation used to obtain RWX memory for dynamic recompilation. Only PicoDrive calls it — see [PicoDrive Core](core-picodrive.md#the-svc-hack-and-dynarec) |
| `inputRedirect` | A UDP server on **port 4950** ([`inputRedirect.h`](../src/3ds/inputRedirect.h)) receiving a `ControlIRED { u16 buttons; u16 cPadAxis1/2; u8 cStickAxis1/2; }` packet. Started by `initIRED()` from `emulatorLoop()`, torn down by `finalizeIRED()`. Used for player 2 and for remote testing |
| `3dsdbg.h` | Debug macros; inert in release |

## `3dshack` — kernel access for dynarec

```c
int  hack3dsInitializeSvcHack(void);            // gain kernel access to all services
int  hack3dsTestDynamicRecompilation(void);     // prove it worked, by doing dynarec
int  hack3dsMapMemory(int virtualAddr, void *buffer, int size, int permission);
int  hack3dsSetMemoryPermission(void *buffer, int size, int permission);
void hack3dsInvalidateAndFlushCaches(void);
```

The point of the whole module is `svcControlProcessMemory`: with kernel access the process can mark a memory block read/write/**execute**, which is what a recompiler needs. Buffers and sizes must be `0x1000`-aligned.

The escalation is *attempted and verified*, never assumed — PicoDrive only sets `POPT_EN_DRC` after `hack3dsTestDynamicRecompilation()` actually recompiles and runs something ([`picodrive/3ds/3dsimpl.cpp:507`](../src/cores/picodrive/3ds/3dsimpl.cpp#L507)).

## Emulator vs hardware

`emulator.isReal3DS` ([`3dsemu.h`](../src/3ds/3dsemu.h)) gates behaviour in two places that matter:

* **The audio mixing thread is only created on real hardware** ([`3dssound.cpp:403`](../src/3ds/3dssound.cpp#L403)). Under Citra/Azahar nothing pumps audio unless a core calls `snd3dsMixSamples()` itself — which is exactly what the comment in `3dssound.h` means by *"should only be called externally… when running in Citra"*.
* The mixing thread inserts a 1 ms sleep per iteration on emulators ([`3dssound.cpp:186`](../src/3ds/3dssound.cpp#L186)).

Frame pacing is also skipped on emulators, but only when `EMU_RELEASE` is undefined — which it never is. See [Developer Gotchas](developer-gotchas.md#emu_release-is-always-on).

## Global state

| Symbol | Declared in | Contents |
|---|---|---|
| `SSettings3DS settings3DS` | `3dsinterface.h`, **defined per core** | all user settings; see [Settings and Storage](settings-and-storage.md) |
| `SEmulator emulator` | `3dsemu.h` | `isReal3DS`, `enableDebug`, `emulatorState`, `waitBehavior`, `fastForwarding` |
| `ScreenSettings screenSettings` | `3dsinterface.h:401` | which physical screen hosts the game vs the menu, and their widths (400/320) |
| `SSND3DS snd3DS` | `3dssound.h` | CSND buffers, play position, mixing thread handle |
| `SGPU3DS GPU3DS` | `3dsgpu.h` | render targets, projections, current shader/attribute state |
