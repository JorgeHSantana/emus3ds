# Code Audit — Defects, Redundancy and Dead Code

[← Back to index](README.md)

Source-level audit of `emus3ds` at commit `a10138f` (R-YaTian R3), covering the shared platform layer (`src/3ds/`, ~40,700 lines) and the three cores' 3DS glue. Vendored upstream code (`lodepng`, `3dsfont`, `3dsutf8togbk`, and the emulator cores themselves) was scanned but is out of scope for fixes.

> **Status.** Every finding below has been addressed on two branches, verified by
> a clean three-core container build and, where the code is host-testable, by the
> test suite in `tests/` (47 cases / 2289 assertions):
>
> | Findings | Branch / commit |
> |---|---|
> | 1.1, 1.2, 1.3, 2.2 (partly), 5.5 + the `fclose` hardening of 3.2 | `fix/bounded-functions` @ `0875143` |
> | 2.1, 2.2 (rest), 3.1, 4.1, 4.2*, 4.3 (Darwin arm64 half), 5.2, 5.3, 5.4* | `fix/remaining-audit-issues` @ `7446c04` |
>
> \* 4.2 (`EMU_RELEASE`) and 5.4 (`printf` gating) are intentionally **not** fixed —
> flipping `EMU_RELEASE` enables a large amount of dead diagnostics and changes
> emulator-mode pacing, so it needs its own change (issue #8's comment). 5.1
> (`OtherOptions[]`) is deferred to the convergence work. `Linux aarch64` (4.3)
> still lacks a makerom binary. Line numbers in this document refer to the
> pre-fix code at `a10138f`.

Every finding was verified by reading the surrounding code. The findings also appear condensed in [Developer Gotchas](developer-gotchas.md); this document is the long form, with severity, mechanism and fix.

**Headline:** unlike [snes9x_3ds](../../snes9x_3ds/docs/code-audit.md), this codebase has real memory-safety defects. There are **three** exploitable-class bugs (a heap overflow reachable from an SD-card file, a format-string injection, and an off-by-one), **two** correctness bugs, **two** resource leaks, and one **unreachable subsystem**. The direct cause of most of them is that no warnings are enabled: `-Wall` alone would have caught four.

| # | Finding | Severity |
|---|---|---|
| [1.1](#11-heap-overflow-in-the-cheat-loader) | `3dscheat` writes 99 bytes into a 50-byte field | **high** |
| [1.2](#12-format-string-injection-in-the-config-writer) | `fprintf(fp, fileBuffer)` with user data | **high** |
| [1.3](#13-off-by-one-in-the-config-write-buffer) | `strcat` past a 4096-byte buffer | medium |
| [2.1](#21-setlanguage-compares-pointers-not-strings) | `language_ == "zh_Hans"` compares addresses | medium |
| [2.2](#22-the-audio-ring-is-not-cleared-and-the-null-check-is-too-late) | `sizeof` of an expression clears 4 bytes | medium |
| [3.1](#31-loadtranslations-leaks-a-file-on-every-path) | 11 returns, zero `fclose` | medium |
| [3.2](#32-config3dsopenfile-can-strand-the-singleton-handle) | static `FILE*` never reset on an error path | low |
| [4.1](#41-the-ndsp-audio-backend-is-unreachable) | ~30 lines of dead audio backend | medium |
| [4.2](#42-emu_release-is-hardcoded) | `RELEASE=1` does nothing; a guard is disabled | medium |
| [4.3](#43-portability-makerom-host-detection-is-incomplete) | makerom detection lacks `Darwin arm64` and `Linux aarch64` | low |
| [5.x](#5-redundancy-and-collisions) | duplication, ID and index collisions | low |

---

## 1. Memory safety

### 1.1 Heap overflow in the cheat loader

**`src/3ds/3dscheat.cpp:55`** · severity: **high** · confidence: certain · reachable from data

```cpp
typedef struct {
    bool  enabled;
    char  name[100];
    char  code[50];        // ← 50 bytes
} SCheat;

SCheat cheats[MAX_CHEATS + 1];

void cheat3dsAddCheatToMenu(bool enabled, char *name, char *code) {
    …
    strncpy(cheats[cheatCount].name, name, 99);    // ok — 100-byte field
    strncpy(cheats[cheatCount].code, code, 99);    // ← up to 49 bytes past the end
```

**Mechanism.** `cheats[]` is a contiguous global array. A `code` string of 50–99 characters overruns `code[]` into the *next* `SCheat`, corrupting its `enabled` flag and the start of its `name`. At the last populated index it runs into `cheats[MAX_CHEATS]`, the spare terminator slot.

**Reachability.** `code` comes straight from a `.chx` line — a plain text file on the SD card, editable by the user and routinely downloaded from cheat collections:

```
Y,<up to 398 characters here>,Name
```

`cheat3dsLoadCheatTextFile()` reads with `fgets(line, 399, fp)` and splits on commas without bounding the code field, so anything up to ~398 bytes reaches `strncpy` — of which 99 are copied.

Note the call is *guarded* only by `impl3dsAddCheat()` returning true first, so in practice the core's decoder rejects most oversized strings. But PicoDrive's `decode_cheat()` accepts a Game Genie code by prefix and length checks that do not bound the whole string, so a crafted line can pass.

**Neither `strncpy` null-terminates** either, when the source reaches the limit. `cheats[]` being a zero-initialised global is the only reason `name` is currently safe.

**Fix:**
```cpp
strncpy(cheats[cheatCount].name, name, sizeof(cheats[0].name) - 1);
cheats[cheatCount].name[sizeof(cheats[0].name) - 1] = '\0';
strncpy(cheats[cheatCount].code, code, sizeof(cheats[0].code) - 1);
cheats[cheatCount].code[sizeof(cheats[0].code) - 1] = '\0';
```

A `static_assert` on the relationship between the `.chx` line buffer and the field sizes would prevent recurrence.

### 1.2 Format-string injection in the config writer

**`src/3ds/3dsconfig.cpp:42`, `:81`, `:135`** · severity: **high** · confidence: certain

```cpp
static char fileBuffer[4096];
…
fprintf(fp, fileBuffer);      // fileBuffer is the FORMAT STRING
```

**Mechanism.** `fileBuffer` accumulates the config text, which includes two user-controlled strings written by `config3dsReadWriteString()`:

```cpp
config3dsReadWriteString("Dir=%s\n", "Dir=%1000[^\n]s\n", file3dsGetCurrentDir());
config3dsReadWriteString("ROM=%s\n", "ROM=%1000[^\n]s\n", romFileNameLastSelected);
```

A directory or ROM filename containing `%` conversion specifiers is interpreted by `fprintf`. `%s` dereferences a garbage vararg (crash or information disclosure into the config file); `%n` **writes to memory** through a garbage pointer.

**Reachability.** The user names their own folders and ROM files. `%` is legal in FAT32 filenames. This is more likely to be hit by accident — a ROM named `100% Pass.smc` produces `% P`, an invalid specifier — than maliciously, but the mechanism is the same.

**Fix:** these are not format calls at all.
```cpp
fputs(fileBuffer, fp);
```

`-Wformat-security` (part of `-Wall -Wextra` on most distributions, and available standalone) flags this exact pattern.

### 1.3 Off-by-one in the config write buffer

**`src/3ds/3dsconfig.cpp:79-84`** (and the identical `:133-138`) · severity: medium · confidence: certain

```cpp
static char fileBuffer[4096];
…
if (strlen(fileBuffer) + strlen(tempBuffer) > 4096) {
    fprintf(fp, fileBuffer);
    fileBuffer[0] = 0;
}
strcat(fileBuffer, tempBuffer);
```

**Mechanism.** When the sum is **exactly** 4096 the condition is false, no flush happens, and `strcat` writes 4096 characters **plus** the NUL terminator — one byte past the end of the array.

**Fix:**
```cpp
if (strlen(fileBuffer) + strlen(tempBuffer) >= sizeof(fileBuffer)) { … }
```

The `sizeof` form also survives someone changing the array size without updating the literal.

---

## 2. Correctness

### 2.1 `setLanguage` compares pointers, not strings

**`src/3ds/3dsgettext.cpp:167`** · severity: medium · confidence: certain

```cpp
void setLanguage(char const *const language_) {
    if (language_ == "zh_Hans") {              // pointer comparison
        if (!s_translations.empty()) s_translations.clear();
    } else
        loadTranslations(language_);
}
```

**Mechanism.** `language_` is a `char const*`. Comparing it to a string literal with `==` compares *addresses*, not contents. The only caller passes the literal `"zh_Hans"` from a **different translation unit** (`3dsui.cpp:185`), so this evaluates true only if the toolchain merges identical `.rodata` string constants across objects. GCC's `-fmerge-constants` (on at `-O3`) usually does — but it is not guaranteed and is not something to rely on.

**Symptom when it fails.** Switching English → Chinese falls into the `else`, calling `loadTranslations("zh_Hans")`. No `romfs:/locale/zh_Hans/emus3ds.mo` exists, `fopen` returns NULL, the function returns early **without clearing `s_translations`** — and the UI stays in English. The user's setting is saved, so it also survives a restart, appearing as "the Chinese option is broken".

**Fix:** `if (strcmp(language_, "zh_Hans") == 0)`.

`-Waddress` warns on comparison of a pointer with a string literal.

### 2.2 The audio ring is not cleared, and the null check is too late

**`src/3ds/3dssound.cpp:348-357`** · severity: medium · confidence: certain

```cpp
snd3DS.fullBuffers = (short *)linearAlloc(SAMPLEBUFFER_SIZE * 2 * 2);   // 176,400 bytes
snd3DS.leftBuffer  = &snd3DS.fullBuffers[0];                            // dereference #1
snd3DS.rightBuffer = &snd3DS.fullBuffers[SAMPLEBUFFER_SIZE];            // dereference #2
memset(snd3DS.fullBuffers, 0, sizeof(SAMPLEBUFFER_SIZE * 2 * 2));       // dereference #3

if (!snd3DS.fullBuffers) { … return false; }                            // ← too late
```

Two defects in five lines.

**(a) `sizeof` of an expression.** `SAMPLEBUFFER_SIZE * 2 * 2` is an integer expression; `sizeof` of it is the size of its *type* — **4 bytes** on this target, not 176,400. The audio ring is therefore left holding whatever `linearAlloc` returned. Since CSND starts playing the buffer immediately and the mixer only overwrites the region ahead of the play head, the uninitialised remainder is audible until the first full lap — the expected symptom is a burst of noise at startup.

**(b) Use before null check.** Three dereferences precede the guard. If the allocation fails the crash has already happened, and the `snd3dsFinalize(); return false;` path is unreachable.

**Fix:**
```cpp
snd3DS.fullBuffers = (short *)linearAlloc(SAMPLEBUFFER_SIZE * 2 * 2);
if (!snd3DS.fullBuffers) { printf("Unable to allocate sound buffers\n"); snd3dsFinalize(); return false; }
snd3DS.leftBuffer  = &snd3DS.fullBuffers[0];
snd3DS.rightBuffer = &snd3DS.fullBuffers[SAMPLEBUFFER_SIZE];
memset(snd3DS.fullBuffers, 0, SAMPLEBUFFER_SIZE * 2 * 2);
```

`-Wsizeof-array-argument` / `-Wsizeof-pointer-memaccess` catch variants of (a); a static analyser catches (b).

---

## 3. Resource leaks

### 3.1 `loadTranslations` leaks a `FILE*` on every path

**`src/3ds/3dsgettext.cpp:99-162`** · severity: medium · confidence: certain

The function contains **11 `return` statements** after its `fopen` and **zero `fclose` calls** — the whole file has none:

```cpp
FILE *file = fopen(path, "rb");
if (file == NULL) return;

std::uint32_t magic;
if (!read(file, magic, true))  return;        // leak
if (magic == 0x950412DE) le = true;
else if (magic == 0xDE120495) le = false;
else return;                                   // leak
if (!read(file, version, le) || version != 0) return;   // leak
…
std::swap(strings, s_translations);            // success path — also leaks
```

**Reachability.** `setLanguage()` is called from the menu on every language change, and once at startup. Each call leaks one descriptor. The 3DS FS service has a bounded handle table; a user toggling language repeatedly will eventually exhaust it, after which **all** file operations fail — save states, SRAM, config.

**Fix:** wrap the body so every exit closes the handle. With `-fno-exceptions` in force, the cleanest form here is a small RAII holder or a single exit label:

```cpp
struct FileHolder {
    FILE *f;
    ~FileHolder() { if (f) fclose(f); }
} holder{file};
```

### 3.2 `config3dsOpenFile` can strand the singleton handle

**`src/3ds/3dsconfig.cpp:13-30`** · severity: low · confidence: certain

```cpp
static FILE *fp = NULL;

bool config3dsOpenFile(const char *filename, bool fileWriteMode) {
    if (!fp) {
        …
        fp = fopen(filename, fileWriteMode ? "w+" : "r");
        return fp ? true : false;
    }
    return false;      // ← a file is already open
}
```

`fp` is a static singleton. Any path that opens a config and returns before `config3dsCloseFile()` leaves `fp` non-NULL forever; from then on **every** `config3dsOpenFile` returns false and every read/write is a silent no-op — settings appear to stop saving with no error.

The current call sites are balanced, so this is latent. It is worth hardening because the failure mode is silent and indistinguishable from "settings don't persist".

**Fix:** assert or log on the already-open branch, and give `config3dsCloseFile()` an unconditional `fp = NULL`.

---

## 4. Dead and unreachable code

### 4.1 The NDSP audio backend is unreachable

**`src/3ds/3dssound.cpp:371-398`** · severity: medium (misleading) · confidence: certain

`SSND3DS` documents `audioType`: `0 - no audio, 1 - CSND, 2 - DSP`, carries an `ndspWaveBuf waveBuf`, and `snd3dsInitialize()` contains a complete NDSP setup block. It can never run:

```cpp
ret = csndInit();
if (!R_FAILED(ret)) { snd3DS.audioType = 1; }
else { printf("Unable to initialize 3DS CSND service\n"); return false; }   // ← early exit
…
if (snd3DS.audioType == 1) { snd3dsStartPlaying(); }
else { /* ~28 lines of NDSP setup — audioType can only be 1 here */ }
```

If `csndInit()` fails the function returns before the branch; if it succeeds `audioType` is 1. The `else` is dead in both directions.

**Why it matters beyond tidiness.** Anyone porting a streaming-audio feature (MSU-1, MD+) will find this block and reasonably assume NDSP works. It does not. See [snes9x convergence](snes9x-convergence.md#axis-4--everything-else).

**Fix:** either finish it (attempt `ndspInit()` when `csndInit()` fails and set `audioType = 2`) or delete it and the `waveBuf` member. Leaving it as-is is the worst option.

### 4.2 `EMU_RELEASE` is hardcoded

**`src/3ds/3dsemu.h:12`** · severity: medium · confidence: certain

```c
// Uncomment this to convert before releasing this to remove
// all the debugging stuff.
#define EMU_RELEASE
```

The comment says "uncomment", but it **is** uncommented. Meanwhile the makefiles do:

```make
ifneq ($(RELEASE),)
	CXXFLAGS += -DEMU_RELEASE
endif
```

The header wins unconditionally, so:

* `RELEASE=1` changes nothing.
* Every `#ifndef EMU_RELEASE` diagnostic is dead — the whole startup `printf` trail, the VirtuaNES mapper/CRC dump.
* **A real guard is disabled.** `emulatorLoop()`'s frame pacing is wrapped as:
  ```c
  #ifndef EMU_RELEASE
     if (emulator.isReal3DS)
  #endif
      { …frame pacing… }
  ```
  ([`3dsmain.cpp:981`](../src/3ds/3dsmain.cpp#L981)). With the macro defined the `if` vanishes and pacing runs under Citra/Azahar too — where the tick-derived timing it depends on is not meaningful.

**Fix:** comment out the `#define` and let the makefile own it. Then verify the emulator path still behaves.

### 4.3 Portability: makerom host detection is incomplete

**`picodrive-make:190-211`** (and the other two) · severity: **low** · confidence: certain

> **Scope correction.** An earlier revision of this document claimed the build fails on Apple Silicon. That was measured on the macOS **host**. Builds for this project run inside the `devkitpro/devkitarm` container, and the image in use is **amd64** — `uname -sm` there returns `Linux x86_64`, which matches the existing branch and selects the bundled `makerom/linux_x86_64/makerom`. **Nothing is broken in the current workflow.**

The detection handles `Darwin x86_64`, `Linux x86_64` and the three Windows shells. Two gaps remain:

| Environment | `uname -s` / `-m` | Branch | Bundled binary |
|---|---|---|---|
| Container, amd64 image *(current workflow)* | `Linux` / `x86_64` | ✅ matches | ✅ present |
| macOS host, Apple Silicon | `Darwin` / `arm64` | ❌ none | ❌ none |
| Container, **native** arm64 image | `Linux` / `aarch64` | ❌ none | ❌ none |

The second row matters because `devkitpro/devkitarm` is multi-arch: a plain `docker run devkitpro/devkitarm` on an Apple Silicon Mac pulls `linux/arm64` and would report `aarch64`. Moving to the native image for speed would break packaging until a matching makerom exists.

In either failing case `MAKEROM` stays empty and the `cia` rule fires `$(error ...)` — **after the whole tree has compiled**, since `all: $(MO_FILES) $(BUILD) cia`.

`snes9x_3ds` has the same latent gap from the other side: its `Makefile` `else` branch hardcodes `linux_x86_64/makerom` without consulting `uname -m`.

**Fix, when picked up:** add the two cases and supply the binaries. `snes9x_3ds/makerom/macos_arm64/makerom` covers Darwin; Linux aarch64 needs a Project_CTR build.

Independent of the above: the bundled binaries carry **no provenance documentation** — no versions, no hashes. `snes9x_3ds/makerom/BINARY_SOURCES.md` is the model.

## 5. Redundancy and collisions

### 5.1 `OtherOptions[50]` indices collide across cores

`SSettings3DS::OtherOptions` is an untyped, unnamespaced escape hatch, and each core defines its own indices:

| Index | PicoDrive | TemperPCE | VirtuaNES |
|---|---|---|---|
| 0 | `SETTINGS_ALLSPRITES` | **`SETTINGS_SOFTWARERENDERING`** | `SETTINGS_ALLSPRITES` |
| 1 | `SETTINGS_IDLELOOPPATCH` | `SETTINGS_IDLELOOPPATCH` | — |
| 2 | `SETTINGS_BIOS` | `SETTINGS_BIOS` | — |
| 3 | `SETTINGS_CPUCORE` | `SETTINGS_CPUCORE` | — |
| 4 | `SETTINGS_LOWPASSFILTER` | — | — |
| 5 | `SETTINGS_CONTROLLERTYPE` | — | — |
| 6 | `SETTINGS_REGION` | — | — |

Harmless **today** because one build hosts one core. It becomes a live bug the moment the frontend hosts more than one core or shares a config file — which is exactly the [convergence](snes9x-convergence.md) goal. Replace with named fields before that.

### 5.2 Cheat menu IDs collide with a settings checkbox

Cheat *n*'s checkbox is `50000 + n` ([`3dscheat.cpp:57`](../src/3ds/3dscheat.cpp#L57)), while `50002` is the "apply volume to all games" checkbox in PicoDrive's option menu. **Cheat index 2 and that setting share an ID.** Whether this misfires depends on which tab dispatches first; either way it is a coincidence waiting to break. Move cheats to a range no settings ID can reach (e.g. `100000 + n`).

### 5.3 `while (!feof(fp))` with an unchecked `fgets`

**`src/3ds/3dscheat.cpp:85-90`**

```cpp
while (!feof(fp)) {
    fgets(line, 399, fp);
    cheat3dsStripNewLine(line);
```

The classic misuse: `feof` only becomes true *after* a failed read, so the final iteration processes stale `line` contents. Benign here only because the parser `continue`s when it cannot find two commas. `while (fgets(line, sizeof(line), fp))` is both shorter and correct.

### 5.4 Unguarded `printf` in the cheat loader

**`src/3ds/3dscheat.cpp:107`, `:112`** — `printf("C: %s, %s, %s\n", …)` and `printf("added success")`, **not** wrapped in `#ifndef EMU_RELEASE` unlike the rest of the codebase's diagnostics. They run on every cheat load, writing to the second-screen console. (The second also lacks a newline.)

### 5.5 Format strings come from the translation catalogue

**`src/3ds/3dsmain.cpp:574`, `:581`, `:587`, `:609`**

```cpp
char text[200];
#define getText getTextFromMap
sprintf(text, getText("保存到存档位 %d...\n请稍后"), slot);
```

The format string is fetched from the runtime `.mo`, so a translator controls it.

* **Specifier mismatch** is mitigated at build time: the makefiles run `msgfmt -c`, which validates `c-format` consistency between `msgid` and `msgstr`. Good.
* **Length is not.** `sprintf` is unbounded into `char text[200]`; `msgfmt -c` does not constrain translated string length. A verbose translation overflows the stack buffer.

**Fix:** `snprintf(text, sizeof(text), …)`. Cheap, and it removes the only part `msgfmt` cannot check.

---

## 6. Checked and clean

| Area | Concern | Why it is fine |
|---|---|---|
| `3dsfiles.cpp:59-110` | `_splitpath`/`_makepath` unbounded `strcpy`/`strcat` | Same inherited Snes9x shim as snes9x_3ds; all callers pass `_MAX_PATH` buffers. Latent, not live — [same note there](../../snes9x_3ds/docs/code-audit.md#41-_splitpath--_makepath-are-unbounded) |
| `3dsgettext.cpp:102` | `std::sprintf(path, "romfs:/locale/%s/…", language_)` into `char path[64]` | `language_` is always one of two hardcoded literals; longest result is 34 characters |
| save-state slot naming | `sprintf(ext, ".st%d", slotNumber - 1)` into `char ext[_MAX_PATH]` | `slotNumber` is menu-bounded to 1–10 |
| `3dsimpl.cpp:1196`, `:1255` | `sprintf(buttonNameFormat, "ButtonMap%s_%d=%%d\n", …)` into `char[50]` | longest expansion is `ButtonMapSELECT_1=%d\n` — 22 characters |
| `inputRedirect.cpp` | UDP packet parsing into `ControlIRED` | fixed-size struct, `recvfrom` bounded by `sizeof` |
| assignment inside `if` | `if (x = y)` | none found |
| `memset`/`memcpy` `sizeof` misuse | — | only [§2.2](#22-the-audio-ring-is-not-cleared-and-the-null-check-is-too-late); every other call uses a real array or struct |
| `linearAlloc` pairing | leaks | balanced |

---

## 7. Suggested order

**Do first — one-line fixes, real consequences:**

1. [§1.1](#11-heap-overflow-in-the-cheat-loader) — bound the two `strncpy` calls.
2. [§1.2](#12-format-string-injection-in-the-config-writer) — `fprintf(fp, buf)` → `fputs(buf, fp)`, three sites.
3. [§1.3](#13-off-by-one-in-the-config-write-buffer) — `> 4096` → `>= sizeof(fileBuffer)`, two sites.
4. [§2.1](#21-setlanguage-compares-pointers-not-strings) — `==` → `strcmp`.
5. [§2.2](#22-the-audio-ring-is-not-cleared-and-the-null-check-is-too-late) — reorder and drop the `sizeof`.
6. [§5.5](#55-format-strings-come-from-the-translation-catalogue) — `sprintf` → `snprintf`, four sites.

**Then — before doing any real work in this tree:**

7. **Turn on `-Wall -Wextra`** in all three makefiles. Four of the six above would have been reported. Expect noise from the vendored cores; scope the flags to `src/3ds/` first if needed.
8. [§3.1](#31-loadtranslations-leaks-a-file-on-every-path) — the FD leak.
9. [§4.3](#43-portability-makerom-host-detection-is-incomplete) — portability only; nothing is broken today.

**Then — structural, tied to the convergence plan:**

10. [§4.1](#41-the-ndsp-audio-backend-is-unreachable) — decide NDSP's fate; it gates MSU-1/MD+ work.
11. [§4.2](#42-emu_release-is-hardcoded) — restore the release/debug distinction.
12. [§5.1](#51-otheroptions50-indices-collide-across-cores) and [§5.2](#52-cheat-menu-ids-collide-with-a-settings-checkbox) — before any multi-core frontend.

Items 1–6 are roughly an hour of work and remove every memory-safety defect found. Item 7 is what stops them coming back.
