# Developer Gotchas

[← Back to index](README.md)

Cross-cutting invariants, traps and live defects to know before changing code. Everything here was verified against the source at commit `a10138f`.

---

## Build traps

### The root `Makefile` builds nothing

`make` at the repository root runs the i18n rule only. The applications are built with `make -f virtuanes-make`, `make -f temperpce-make`, `make -f picodrive-make`. See [Build System](build-system.md).

### makerom host detection is incomplete (not a problem in the container workflow)

Builds run inside the `devkitpro/devkitarm` container (amd64 variant), where `uname -sm` is `Linux x86_64` — that branch exists and packaging works. **Nothing is broken in the current workflow.**

Two other environments match no branch and have no bundled binary: a **macOS host build** (`Darwin arm64`) and a **native-arm64 container** (`Linux aarch64`, which is what a plain `docker run devkitpro/devkitarm` gives you on Apple Silicon, since the image is multi-arch). In either, `MAKEROM` is empty and the `cia` rule fires `$(error …)` — and because `all` depends on `cia`, that lands **after compiling everything**.

Adding the cases needs matching binaries too — only three x86_64 makeroms are bundled. [Details](build-system.md#makerom-host-detection).

### `EMU_RELEASE` is always on

`3dsemu.h` contains an **unconditional** `#define EMU_RELEASE`, while the makefiles add `-DEMU_RELEASE` only when `RELEASE` is set. The header wins in every build:

* `RELEASE=1` changes nothing.
* Every `#ifndef EMU_RELEASE` diagnostic block is dead — including the mapper/CRC dump in VirtuaNES and the whole startup `printf` trail.
* **`emulatorLoop()`'s emulator check is also dead.** The frame-pacing block is guarded by `#ifndef EMU_RELEASE if (emulator.isReal3DS) #endif` ([`3dsmain.cpp:981`](../src/3ds/3dsmain.cpp#L981)) — with the macro defined the guard vanishes, so pacing runs on emulators too.

To get diagnostics back, comment out the `#define` in `3dsemu.h`. Do not expect `RELEASE=` to do it.

### `msgfmt` is a hard dependency

`all` depends on `$(MO_FILES)`, produced by GNU gettext's `msgfmt`. Without it in `PATH` the build fails before compiling. It is not optional and not documented in any readme.

### No warnings are enabled

None of the three makefiles pass `-Wall`, `-Wextra` or `-Werror`. Code that would fail snes9x_3ds's strict build compiles silently here — several defects below are things a warning would have caught.

### Adding a source directory takes two edits

Files are globbed, so a new `.c`/`.cpp` in an existing directory needs no makefile change. A new **directory** needs both the `wildcard` line *and* a matching `mkdir -p` in the `$(BUILD)` rule (~25 hand-written lines for PicoDrive).

### Per-core compiler flags differ

`virtuanes-make` omits `-fno-rtti` and `-fpermissive`; `temperpce-make` is still on `gnu++17` while the others are on `gnu++23`. Do not assume a change that compiles for one core compiles for all three.

---

## Live defects

> **Status:** all of these are fixed on `fix/bounded-functions` (`0875143`) and
> `fix/remaining-audit-issues` (`7446c04`); the descriptions and line numbers
> below refer to the pre-fix code at `a10138f`. See `code-audit.md` for the
> mapping and issues #1–#15 for the full history.

These are bugs in the current code, not stylistic complaints.

### `setLanguage` compares pointers

[`3dsgettext.cpp:167`](../src/3ds/3dsgettext.cpp#L167):

```c
void setLanguage(char const *const language_) {
    if (language_ == "zh_Hans") { … }      // pointer comparison, not strcmp
```

`language_` is a `char const*`; comparing it to a string literal with `==` compares addresses. The caller in `3dsui.cpp:185` passes the literal `"zh_Hans"` from a **different translation unit**, so this only evaluates true if the linker happens to merge identical `.rodata` string constants — which GCC's `-fmerge-constants` usually does at `-O3`, but is not guaranteed.

**Observable symptom when it fails:** switching English → Chinese calls `loadTranslations("zh_Hans")`, which tries to open `romfs:/locale/zh_Hans/emus3ds.mo`. That file does not exist, so the function returns early **without clearing `s_translations`** — and the UI stays in English.

Fix: `if (strcmp(language_, "zh_Hans") == 0)`.

### `loadTranslations` leaks the `FILE*` on every path

[`3dsgettext.cpp:99-162`](../src/3ds/3dsgettext.cpp#L99) contains **zero `fclose` calls** — there are 11 `return` statements after the `fopen` and none of them closes the handle, including the success path. `setLanguage()` is reachable from the menu, so repeatedly toggling the language leaks a file descriptor each time until the FS handle limit is hit.

### `3dssound`: `memset` clears 4 bytes, and the null check is too late

[`3dssound.cpp:348-357`](../src/3ds/3dssound.cpp#L348):

```c
snd3DS.fullBuffers = (short *)linearAlloc(SAMPLEBUFFER_SIZE * 2 * 2);   // 176,400 bytes
snd3DS.leftBuffer  = &snd3DS.fullBuffers[0];                            // ← dereferenced
snd3DS.rightBuffer = &snd3DS.fullBuffers[SAMPLEBUFFER_SIZE];            // ← dereferenced
memset(snd3DS.fullBuffers, 0, sizeof(SAMPLEBUFFER_SIZE * 2 * 2));       // ← sizeof(int) = 4

if (!snd3DS.fullBuffers) { … return false; }                           // ← too late
```

Two bugs in five lines:

* `sizeof(SAMPLEBUFFER_SIZE * 2 * 2)` is the size of the *type* of an integer expression — **4 bytes**, not 176,400. The audio ring is effectively uninitialised; whatever `linearAlloc` returns is played until the mixer overwrites it. (An audible click at startup is the expected artefact.)
* The null check runs after three dereferences. If the allocation failed the crash already happened.

Fix: `memset(snd3DS.fullBuffers, 0, SAMPLEBUFFER_SIZE * 2 * 2);` and move the check up.

### `3dscheat`: buffer overflow

[`3dscheat.cpp:55`](../src/3ds/3dscheat.cpp#L55):

```c
typedef struct { bool enabled; char name[100]; char code[50]; } SCheat;
…
strncpy(cheats[cheatCount].name, name, 99);   // ok — 100-byte field
strncpy(cheats[cheatCount].code, code, 99);   // ← 50-byte field, up to 49 bytes overflow
```

A cheat code longer than 49 characters overruns `code[]` into the next `SCheat` in the array. Since `.chx` is a user-editable text file, this is reachable from data on the SD card.

Additionally, neither `strncpy` null-terminates when the source is exactly the limit length — the fields are only safe because `SCheat` entries happen to be zero-initialised as globals.

Fix: `strncpy(…, code, sizeof(cheats[0].code) - 1)` with an explicit terminator on both calls.

### `3dsconfig`: format string and off-by-one

[`3dsconfig.cpp:42`, `:81`, `:135`](../src/3ds/3dsconfig.cpp#L42):

```c
fprintf(fp, fileBuffer);      // fileBuffer used AS THE FORMAT STRING
```

`fileBuffer` contains user-controlled data — `Dir=` and `ROM=` hold SD-card paths. A directory or ROM filename containing `%s` or `%n` is interpreted as a conversion specifier. Fix: `fputs(fileBuffer, fp)`.

And the flush guard is off by one ([`:79`](../src/3ds/3dsconfig.cpp#L79)):

```c
static char fileBuffer[4096];
…
if (strlen(fileBuffer) + strlen(tempBuffer) > 4096) { flush; }
strcat(fileBuffer, tempBuffer);
```

When the sum is exactly 4096, no flush happens and `strcat` writes 4096 characters **plus** the terminator — one byte past the end. The comparison should be `>= sizeof(fileBuffer)`.

### The NDSP audio path is unreachable

`SSND3DS` has an `ndspWaveBuf waveBuf` and `audioType` documents `2 - DSP`, and [`3dssound.cpp:371-398`](../src/3ds/3dssound.cpp#L371) contains a complete NDSP setup block. It can never run:

```c
ret = csndInit();
if (!R_FAILED(ret)) { snd3DS.audioType = 1; }
else { printf("Unable to initialize 3DS CSND service\n"); return false; }   // ← early exit
…
if (snd3DS.audioType == 1) { snd3dsStartPlaying(); }
else { /* NDSP setup — audioType can only be 1 here */ }
```

`audioType` is 1 on every path that reaches the branch. If you need NDSP — for example to port an MSU-1-style streaming audio feature — treat this as a stub to be finished, not as working code.

### PicoDrive cheat codes are applied at the wrong width

Mega Drive Game Genie (`ABCD-EFGH`) and Action Replay (`AAAAAA:DDDD`) codes patch **16-bit words**, but `decode_cheat()` stores no operand width and they are applied as 8-bit writes. Fix available in [sandraromain/emus3ds](https://github.com/sandraromain/emus3ds), unmerged. See [PicoDrive Core](core-picodrive.md#cheats).

### `impl3dsSaveState` always reports success (TemperPCE)

[`temperpce/3ds/3dsimpl.cpp:1076`](../src/cores/temperpce/3ds/3dsimpl.cpp#L1076) calls `save_state()` and returns `true` unconditionally. A full card or read-only filesystem is reported to the user as a successful save.

---

## Ordering and concurrency invariants

* **`impl3dsInitializeCore()` runs before `snd3dsInitialize()`.** That is why the contract requires the core to call `snd3dsSetSampleRate()` from inside it, and why `3dssound.h:64` says the rate *"CANNOT be called after `snd3dsInitialize`"*. Moving the sample-rate decision later silently gets ignored.
* **`csndTicksPerSecond` must track the CSND timer.** The play position is derived from system ticks ([Audio and Timing](audio-and-timing.md#where-the-play-head-is--the-central-hack)); if the two disagree, audio drifts against video over minutes rather than failing loudly.
* **There is no audio fence.** Nothing equivalent to snes9x_3ds's `snd3dsDrainMixing()` exists. ROM switching, state loading and reset rely on `snd3DS.generateSilence` and `snd3dsStopPlaying()`. Any new teardown path touching core state while the mixing thread runs is racy by default.
* **`emulator.waitBehavior` is consumed and reset every frame.** A core must re-assert `FPS_WAIT_NONE` on each frame it wants it; setting it once has no lasting effect.
* **Display frame N−1 before emulating frame N.** Both software cores call `video3dsTransferFrameBufferToScreenAndSwap()` at the *top* of `impl3dsEmulationRunOneFrame()`, guarded by `skipDrawingPreviousFrame`. Reordering it collapses the overlap that hides the GPU transfer.
* **The mixing thread does not exist on emulators.** `if (emulator.isReal3DS)` gates `svcCreateThread` ([`3dssound.cpp:403`](../src/3ds/3dssound.cpp#L403)). Under Citra/Azahar something must call `snd3dsMixSamples()` explicitly.
* **PicoDrive disables HOME.** `aptSetHomeAllowed(false)` immediately follows the SVC hack. Kernel patches are applied; letting the HOME menu take over is unsafe. The bottom-screen hint text adapts to this.

---

## Data-format invariants

* **Config files are positional, not keyed.** New settings go **at the end** of `impl3dsReadWriteSettings*`. Inserting in the middle desynchronises every subsequent `fscanf` and corrupts existing user configs. There is no version check to catch it. See [Settings and Storage](settings-and-storage.md#config-file-format).
* **`config3dsOpenFile` is a singleton.** It returns `false` if a previous file was not closed, after which every read/write is a silent no-op.
* **Only 2 of the 4 button-mapping slots are persisted** (`for j < 2`), though `ButtonMapping` is `[10][4]`.
* **`OtherOptions[50]` is not namespaced.** Cores index it with their own `SETTINGS_*` constants; the same index means different things in different cores.
* **`MENU_MAKE_PICKER` uses `sizeof(array)/sizeof(SMenuItem)`.** Pass a real array in scope — a pointer silently yields a wrong option count.
* **Cheat menu IDs are `50000 + index`** and `50002` is also the "apply volume to all games" checkbox. Cheat #2 collides.
* **Per-game files live next to the ROM**, not in a central directory. The ROM folder must be writable.
* **The data root is `sdmc:/emus3ds/`, not `sdmc:/3ds/`.** R-YaTian moved it; `readme-picodrive.md` still documents the old path for the Sega CD BIOS folder.
* **Save slots are off by one on disk** — UI slot 1 is `.st0`; `.sta` is the auto slot.

---

## Rendering invariants

* **citro3d is linked but never called.** All GPU work goes through the legacy libctru API restored by [`gpulib`](rendering.md#gpulib--the-legacy-gpu-shim). There are zero `C3D_*` calls in `src/3ds/`. Code lifted from a citro3d-based project will not compile here.
* **The 3D slider is not stereoscopic.** It toggles the LCD parallax barrier via a raw register write. There is no per-eye rendering anywhere in this codebase.
* **Shader programs differ between hardware and emulator.** All three cores load `shaderfast2` (geometry shader, stride 6) on real hardware and `shaderslow2` (vertex only, stride 0) under Citra. Vertex-list sizes differ too. A shader change must be made in both branches.
* **PicoDrive's frame buffer stride is 1024 bytes**, i.e. 512 pixels × 2 bytes — passed explicitly to `PicoDrawSetOutBuf()`. It is not derived from anything.
* **PicoDrive's tile cache is dead weight.** `3dsimpl_tilecache.cpp` is compiled but the frame path never uses it; the ARM software renderer draws everything.
* **Per-layer information does not survive PicoDrive's renderer.** Planes A/B and sprites are composited in hand-written ARM assembly (`pico/draw_arm.s`). Anything needing to know a pixel's source plane requires modifying that assembly. VirtuaNES's C renderer is far more tractable.

---

## Dead code and stale documentation

* **`readme.md`'s PicoDrive section is wrong.** It claims Mega Drive and Master System only, and recommends RetroArch for Sega CD and 32X. Both are supported — see [PicoDrive Core](core-picodrive.md#it-supports-sega-cd-and-32x-the-main-readme-is-wrong). `readme-picodrive.md` is the accurate document.
* **`readme-picodrive.md` documents the wrong BIOS path** (`/3ds/picodrive_3ds/bios`) — the code looks in `/emus3ds/picodrive_3ds/bios`.
* **`temperpce/menu.c` (55 KB) is dead** — Temper's own portable menu, replaced by the 3DS frontend.
* **`cpu/fame/` and `cpu/musashi/` are dead** — the makefile selects Cyclone (`-DEMU_C68K`) and DrZ80 (`-D_USE_DRZ80`).
* **VirtuaNES's Windows shims** (`Windows.h`, `DirectSound.h` — an empty file, `VirtuaNESres.h`) survive only to satisfy includes.
* **The root `Makefile`'s `APP_VERSION := R2`** while the current release is R3.
* **`3dsmenu.h` defines `MENUITEM_PICKER2`** — used sparingly; check before assuming parity with `PICKER`.
* **`printf` in `cheat3dsLoadCheatTextFile`** ([`3dscheat.cpp:107`](../src/3ds/3dscheat.cpp#L107), `:112`) is **not** guarded by `EMU_RELEASE` and runs on every cheat load.
* **`while (!feof(fp))` with unchecked `fgets`** in the same function — the classic misuse; benign here only because the parser `continue`s on malformed lines.
