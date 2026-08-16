# Coding Standard — New Code

[← Back to index](README.md)

This standard applies to **all new code** written in this fork, and to code substantially modified. Legacy code is not retrofitted; minimal edits inside legacy files follow the local style of that file.

It is the same standard used in `snes9x_3ds`, adapted where this codebase's realities differ — those adaptations are called out explicitly, because several of them are things to *fix* rather than things to imitate.

The spirit: embedded-systems discipline — deterministic memory, defensive interfaces, zero hidden costs. Not MISRA, but MISRA-adjacent where it pays off.

## 0. Read this first — the local hazards

Four properties of this codebase change how you write new code:

* **No warnings are enabled.** Nothing here passes `-Wall`. Compile your own work with `-Wall -Wextra` locally even though the makefile does not — several existing defects ([`memset` sizeof](developer-gotchas.md#3dssound-memset-clears-4-bytes-and-the-null-check-is-too-late), the [format string](developer-gotchas.md#3dsconfig-format-string-and-off-by-one)) are things a warning would have caught.
* **No tests exist.** See [§8](#8-testing).
* **The UI source language is Chinese.** New user-facing strings are authored in Simplified Chinese, wrapped in `getText("…")`, and translated in `po/en_US/emus3ds.po`. See [i18n](i18n.md).
* **Config files are positional.** New settings go at the **end** of `impl3dsReadWriteSettings*` or you corrupt every existing user config. See [Settings and Storage](settings-and-storage.md#config-file-format).

## 1. Naming

| Entity | Convention | Example |
|---|---|---|
| Class / struct / enum type | PascalCase | `Md1State`, `AudioBackend` |
| Function / method | snake_case | `bool open_track(...)` |
| Local variable / parameter | snake_case | `track_number` |
| Private member variable | snake_case with trailing `_` | `audio_file_` |
| Compile-time constant / static global | SCREAMING_SNAKE_CASE | `MD1_PCM_HEADER_SIZE` |
| Enum class values | PascalCase | `Md1Result::TrackMissing` |
| File names | snake_case | `md1.cpp` |

**Legacy-boundary exception**: symbols that plug into an existing subsystem keep that subsystem's pattern so call sites stay consistent — platform entry points prefixed `snd3ds*`/`gpu3ds*`/`ui3ds*`/`file3ds*`, core hooks named `impl3ds*`. Everything *behind* those entry points follows this standard.

Note the existing layer is not internally consistent (`3dshack.c` uses `hack3ds*`, `inputRedirect.cpp` uses `initIRED`/`finishSysIRED`). Match the file you are in; do not propagate the inconsistency to new files.

## 2. Types

* Fixed-width types always: `uint8_t`, `int32_t`, `size_t` — never bare `int`/`long` in interfaces. (`SSettings3DS` is all bare `int`; do not extend that pattern into new modules.)
* `enum class` always, with explicit underlying type when stored or serialized: `enum class Md1Event : uint8_t { … }`.
* `nullptr`, never `NULL` or `0` for pointers.
* `static_assert` invariants that matter — struct sizes for serialized data, buffer-size relationships. A `static_assert(sizeof(SCheat::code) > MAX_CODE_LEN)` would have caught the [cheat overflow](developer-gotchas.md#3dscheat-buffer-overflow).
* No magic numbers — named constants. **Never `sizeof` an expression** where you meant a byte count.

## 3. Functions and parameters

* **Primitives by value** (`uint32_t offset`) — a `const uint8_t&` is a pointer in disguise and costs more than the copy.
* **Non-trivial types by `const T&`** when read-only; by `T&` when written to. West-const: `const T&`.
* **Pointers only where absence is legitimate.** Every pointer parameter is null-checked at function entry **before use** — not after, as in [`snd3dsInitialize`](developer-gotchas.md#3dssound-memset-clears-4-bytes-and-the-null-check-is-too-late). Every index/offset/size parameter is range-checked.
* **Fallible functions return a status** — `bool` for simple success/failure, `enum class …Result : uint8_t` when the caller needs the reason. Outputs go through reference parameters. Never rely on the caller having validated anything.
* Failure behaviour: return the error, never crash, never leave a resource half-open. **Do not return `true` unconditionally** — `impl3dsSaveState` in TemperPCE does, and reports a failed write as success.
* Early return on validation failure; keep the happy path unindented. **Every early return must release what the function acquired** — `loadTranslations()` has eleven returns and zero `fclose` calls.

## 4. Memory

* **No dynamic allocation at runtime.** All buffers allocated once at subsystem init (static storage or one `linearAlloc`, matching the `snd3dsInitialize` pattern) and freed once at teardown. No `new`/`malloc` per frame, per track, or per call.
* No STL containers in hot paths; fixed-size arrays with explicit capacity constants. (`3dsgettext.cpp` uses `std::map` and `std::string` — acceptable there because it runs once per language switch, not per frame. Do not extend that into the frame or mixing paths.)
* No smart pointers — with no dynamic allocation there is nothing to manage. Each `FILE*` has exactly one owning struct; every teardown path (ROM switch, reset, exit, error) closes it.

### Bounded functions only

**The principle: two independent stopping conditions, not one.**

`strcpy(dst, src)` has exactly one — a `\0` somewhere in `src`. If that byte is not where it should be, the copy keeps going until it finds a zero somewhere else in memory. And it is genuinely easy for it not to be there: a truncated file read, a field that filled its array exactly, a hand-edited `.chx` on the SD card, an earlier `strncpy` that did not terminate. There is no second line of defence, because there is no second mechanism.

`snprintf(dst, sizeof(dst), "%s", src)` has two, and they are **independent**: the terminator *and* the destination's capacity. Either one alone stops the write. That is the whole value of the length-taking family — you stop depending on the data being well-formed, which matters here because most of this data comes off a user-writable SD card.

The corollary is the rule two blocks down: the bound must describe the **destination**. A bound copied from somewhere else is a second mechanism that is *wrong*, which is worse than one that is right — it reads as safe and is not. That is exactly how [#1](https://github.com/JorgeHSantana/emus3ds/issues/1) happened.

**Always the length-taking variant.** An unbounded string or buffer call is a defect on sight, not a style preference. This section carries the most weight in this codebase: **four of the audit's findings are exactly this mistake** — [#1](https://github.com/JorgeHSantana/emus3ds/issues/1), [#2](https://github.com/JorgeHSantana/emus3ds/issues/2), [#3](https://github.com/JorgeHSantana/emus3ds/issues/3), [#11](https://github.com/JorgeHSantana/emus3ds/issues/11).

| Never | Always | Note |
|---|---|---|
| `strcpy` | `snprintf(dst, sizeof(dst), "%s", src)` | see below — `strncpy` is *not* the safe default |
| `strcat` | `snprintf` into a cursor, or an explicit length check | the `3dsconfig` `strcat` is [#3](https://github.com/JorgeHSantana/emus3ds/issues/3) |
| `sprintf`, `vsprintf` | `snprintf`, `vsnprintf` | the save-state dialogs are [#11](https://github.com/JorgeHSantana/emus3ds/issues/11) |
| `gets` | `fgets(buf, sizeof(buf), fp)` | |
| `scanf("%s")` | `scanf("%<N>s")` with an explicit width | |
| `strcmp` on fixed fields | `strncmp` with the field size | |
| `atoi`, `atol` | `strtol` with `errno`/`endptr` checked | no error signal otherwise |
| `memcpy(dst, src, n)` where `n` is not derived from `dst` | derive `n` from the destination, then copy | |

**The bound must come from the destination, never from a literal.** This is the part that actually prevents overflows, and the part that is usually skipped:

```cpp
strncpy(cheats[i].code, code, 99);                          // WRONG — code[] is 50 bytes
strncpy(cheats[i].code, code, sizeof(cheats[0].code) - 1);  // right
```

The first line is [#1](https://github.com/JorgeHSantana/emus3ds/issues/1), shipped in this codebase until it was fixed on `fix/bounded-functions` (`0875143`). It *uses* the "n" variant and still writes up to 49 bytes past the end, because `99` was copied from the neighbouring `name[100]` field. `sizeof(dst)` survives someone resizing the field; a literal does not.

`sizeof` only works on a real array. Once the destination has decayed to a pointer, pass its capacity explicitly alongside it.

**Know what each bounded function does *not* do:**

* **`strncpy` does not null-terminate** when `strlen(src) >= n`. It also pads the whole remaining destination with `\0`, wasted work on large buffers. If you use it, terminate explicitly:
  ```cpp
  strncpy(dst, src, sizeof(dst) - 1);
  dst[sizeof(dst) - 1] = '\0';
  ```
  Prefer `snprintf(dst, sizeof(dst), "%s", src)` — it always terminates and states its intent.
* **`snprintf` returns the length it *wanted* to write**, not what it wrote. Truncation is silent unless you check:
  ```cpp
  int n = snprintf(buf, sizeof(buf), fmt, ...);
  if (n < 0 || n >= (int)sizeof(buf)) { /* truncated — handle it */ }
  ```
* **`strncat`'s bound is the space remaining**, not the buffer size — an easy off-by-one. Prefer building with `snprintf` and a running offset.

**Never pass a runtime string as a format string.** `fprintf(fp, fileBuffer)` is [#2](https://github.com/JorgeHSantana/emus3ds/issues/2) — a format-string injection reachable from a ROM filename. Use `fputs(fileBuffer, fp)`. This applies to anything arriving from a file, a translation catalogue or an SD-card path.

**Comparison bounds get the same treatment.** `if (used + needed >= sizeof(dst))`, never `> 4096` against a `char[4096]` — the literal form is off by one *and* does not survive a resize. That is [#3](https://github.com/JorgeHSantana/emus3ds/issues/3).

**Translated format strings are still format strings.** `msgfmt -c` validates specifier consistency at build time, but nothing bounds the *length* of a translation. `sprintf(text, getText("…%d…"), slot)` into a `char[200]` is [#11](https://github.com/JorgeHSantana/emus3ds/issues/11).

> Inherited upstream code (`_splitpath`/`_makepath` in [`3dsfiles.cpp`](../src/3ds/3dsfiles.cpp#L59), the emulator cores) is not retrofitted — see the preamble. But any line you touch in those files comes up to this standard, and no new call site may use an unbounded variant.

### Do not re-derive what you already know — avoid `strlen`

`strlen` walks the whole string on every call, and it inherits the *same* fragility we just designed away: it trusts a terminator to be there. Calling it in a loop turns an O(n) job into O(n²) for no gain. On a 268 MHz ARM11 that is not a theoretical concern. Prefer, in this order:

1. **Compile-time.** `sizeof(arr)` on a real array in scope; `sizeof("literal") - 1` for a string literal. Free — the compiler folds it.
2. **Carried.** Keep the length next to the buffer and update it when you write. See the buffer type below.
3. **Returned.** `snprintf` already tells you how much it wrote — use its return instead of measuring afterwards:
   ```cpp
   int n = snprintf(buf, sizeof(buf), "%s", src);        // n is the length, for free
   if (n < 0 || n >= (int)sizeof(buf)) { /* truncated */ }
   ```
   Building a path in several steps means carrying a running offset, not re-measuring. [`3dsconfig.cpp`](../src/3ds/3dsconfig.cpp#L79) currently calls `strlen(fileBuffer)` on a growing 4 KB accumulator **on every single setting written** — that is the O(n²) case, and it is also where the off-by-one lives ([#3](https://github.com/JorgeHSantana/emus3ds/issues/3)). Tracking `used` fixes both at once:
   ```cpp
   static char   fileBuffer[4096];
   static size_t fileBufferUsed = 0;
   ...
   if (fileBufferUsed + n >= sizeof(fileBuffer)) { flush(); }
   memcpy(fileBuffer + fileBufferUsed, tempBuffer, n);
   fileBufferUsed += n;
   ```
4. **`strlen` last**, only when the length genuinely is not known and the string is trusted-terminated (a literal, or a buffer this code just terminated itself).

**The `sizeof` trap.** It only works on an array *in scope*. Once the buffer has decayed to a pointer, `sizeof` silently gives you the pointer size:

```cpp
void f(char *dst)      { snprintf(dst, sizeof(dst), ...); }   // WRONG — 4 bytes
void f(char (&dst)[N]) { ... }                                // array reference keeps the size
void f(char *dst, size_t capacity) { ... }                    // or pass it explicitly
```

If a function takes a buffer, it takes its capacity too — always, in the same signature. `cheat3dsAddCheatToMenu(bool, char *name, char *code)` takes neither, which is the structural reason [#1](https://github.com/JorgeHSantana/emus3ds/issues/1) was possible.

### Carrying the size with the buffer

The cleanest way to stop re-deriving anything is to make the size travel with the data. A small fixed-capacity POD is fully in-idiom here — no heap, no STL, no virtuals:

```cpp
template <size_t N>
struct FixedString {
    static constexpr size_t Capacity = N - 1;   // usable characters, terminator excluded
    char   data[N];
    size_t length = 0;                          // maintained on write, never re-derived

    bool assign(const char *src);               // false if it would truncate
    bool append(const char *src);               // false if it would truncate
    void clear() { data[0] = '\0'; length = 0; }
    const char *c_str() const { return data; }
};
```

What this buys:

* The capacity cannot be got wrong at a call site — it is not a number anyone types. `SCheat` becomes `FixedString<100> name; FixedString<50> code;` and [#1](https://github.com/JorgeHSantana/emus3ds/issues/1) is unrepresentable.
* `length` is O(1) and always current, so no `strlen`.
* `Capacity` is a compile-time constant, so `static_assert` can enforce relationships between buffers — for example that the `.chx` line buffer cannot produce a field larger than its destination.
* Truncation becomes a return value instead of silent corruption.

**Do not retrofit it everywhere.** Introduce it where new code owns a buffer; at legacy boundaries keep passing `data` and `Capacity` explicitly. The goal is that new code never types a length literal, not a project-wide rewrite.

## 5. Polymorphism and coupling

* **Function-pointer tables instead of virtual methods** — matches the codebase idiom and the `impl3ds*` contract itself, which is effectively a compile-time-bound interface. A backend is a struct of function pointers installed at init; production installs the real implementation, tests install fakes. No vtables, no RTTI.
* New modules depend on narrow interfaces, never on platform headers directly, so their logic can compile on the host.
* One module = one responsibility = one pair of `.h`/`.cpp`. If a file needs a section-comment table of contents, split it. (The three `3dsimpl.cpp` files are 52–58 KB each and violate this thoroughly; new work goes in new files.)

### Cross-core code goes in `src/3ds/`

If a new subsystem is useful to more than one core, it belongs in the shared layer behind an interface, not copy-pasted into each `3dsimpl.cpp`. If it needs per-core behaviour, add it to `3dsinterface.h` as a documented `impl3ds*` entry point — following the header's existing comment style, which is the best-documented file in the repository.

**Do not extend `int OtherOptions[50]`.** It is untyped, unnamespaced, and two cores can collide on an index. New per-core settings get named fields.

## 6. Error handling

* No exceptions (`-fno-exceptions` project-wide; `virtuanes-make` also lacks `-fno-rtti`, but do not rely on RTTI).
* Status enums propagate up; the boundary with legacy code translates to whatever the call site expects.
* **Never pass user data as a format string.** `fprintf(fp, buffer)` is a defect, not a shortcut — use `fputs`.
* This project has no logging facility (snes9x_3ds's `3dslog` was never ported). Bare `printf` writes to the second-screen console and is inappropriate in frame or mixing paths. If you need diagnostics, add a proper gated logger rather than scattering `printf`.

### Check every return value

§3 requires fallible functions to *return* a status. This is the other half: **at the call site, every fallible call is checked.** With exceptions disabled, an ignored return is the only way an error can disappear — and it disappears silently, surfacing later as corrupted data or a crash with no connection to its cause.

Ones that bite in this codebase, with the live example where there is one:

| Call | What an unchecked return hides | Live case |
|---|---|---|
| `fopen` | every subsequent `fread`/`fwrite` on a `NULL` handle | |
| `fread` / `fwrite` | short read/write — a truncated savestate that loads as garbage | |
| `fgets` | end-of-file; the buffer keeps its **previous** contents and is parsed again | [#10](https://github.com/JorgeHSantana/emus3ds/issues/10) §3 |
| `fscanf` / `sscanf` | items *not* converted; the destination keeps its previous value | [`3dsconfig.cpp:90`](../src/3ds/3dsconfig.cpp#L90) — a short config file silently keeps stale values |
| `snprintf` | silent truncation (it returns the length it *wanted*) | [#11](https://github.com/JorgeHSantana/emus3ds/issues/11) |
| `malloc` / `linearAlloc` | a `NULL` dereferenced a line later | [#5](https://github.com/JorgeHSantana/emus3ds/issues/5) |
| `impl3dsSaveState` and friends | a failed write reported to the user as success | TemperPCE returns `true` unconditionally |
| `svc*`, `APT_*`, `GSPGPU_*`, `csndInit`, `ndspInit` | a `Result` code; the operation simply did not happen | |

Two consequences worth stating:

* **Check before you use, not after.** A null check placed below the first dereference is not a check — that is precisely [#5](https://github.com/JorgeHSantana/emus3ds/issues/5), where three dereferences precede the guard.
* **An intentionally ignored return is written down.** If a failure genuinely does not matter, say so at the call site — `(void)fclose(f);  // best-effort, already flushed` — so a reader can tell a deliberate decision from an oversight.

For comparison, `snes9x_3ds`'s `config3dsReadWriteInt32` checks its `fscanf` result, logs a mismatch once, and keeps defaults for the remainder. The version here does none of that. See [snes9x convergence](snes9x-convergence.md#axis-3--settings-and-configuration).

`-Wunused-result` catches only the subset the toolchain marks `warn_unused_result`; most of the table above is not covered, so this is a review rule, not a compiler rule.

## 7. Concurrency

* State shared across threads is documented at its declaration — who writes, who reads, under which lock.
* **There is no audio fence in this codebase.** snes9x_3ds's `snd3dsDrainMixing()` has no counterpart; synchronisation rests on `snd3DS.generateSilence` and `snd3dsStopPlaying()`. If new code touches core state that the mixing thread reads, **introduce a proper fence rather than assuming the existing pattern is safe** — and document it.
* `std::atomic` for single-word flags, matching `snd3DS.generateSilence`.
* Remember the mixing thread does not exist on emulators; do not write code whose correctness depends on it running.

## 8. Testing

There is **no test harness in this repository**. That is a gap, not a licence.

* New logic that can be made host-testable should be: keep it free of `<3ds.h>` types behind a narrow interface, exactly as `3dsstereosig.h` does in snes9x_3ds (*"Kept free of emulator types so the host test suite can exercise them"*).
* If you introduce a meaningful new subsystem, bring the `tests/` harness with it — doctest plus a `tests/Makefile` compiling production objects with `-fno-rtti -fno-exceptions`. Porting it is a bounded, one-time cost.
* Until then, every function that validates parameters gets at least a manual check with garbage input (null, out-of-range, truncated), and every init→teardown cycle is verified to close what it opened.

## 9. Build discipline

* **RTTI and exceptions stay disabled.** `-fno-exceptions` is set for all three cores; `-fno-rtti` for two. Production code must never rely on `throw`, `try`, `typeid` or `dynamic_cast`.
* New third-party dependencies require explicit maintainer approval. Note the repository already carries an unresolved licensing situation — see [Project Meta](project-meta.md#licensing) — so adding dependencies is not cost-free.
* A change that compiles for one core is **not** proven; the three makefiles differ in C++ standard and flags. Build all three.
* Do not add files to a *new* directory without also adding its `mkdir -p` line to each makefile's `$(BUILD)` rule.

## 10. Dependencies — decisions on record

* **ETL (Embedded Template Library)** — deferred (YAGNI), carried over from the snes9x_3ds standard. Fixed arrays plus parameter validation already provide determinism without heap. Pre-approved candidate if a future feature genuinely needs fixed-capacity container semantics.
* **Pure C conversion** — rejected. The enforced C++ subset compiles to the same machine code as C; converting loses compile-time safety for zero runtime gain.
* **citro3d** — already linked, not used. Any new GPU code should be written against citro3d rather than `gpulib`, since `gpulib` is a compatibility shim with no future. See [snes9x convergence](snes9x-convergence.md#axis-1--gpu-api-the-blocker).

## 11. Formatting

* Braces always, even for single-statement `if`s.
* 4-space indent, no tabs. (The existing layer mixes tabs and spaces; new files are spaces.)
* One declaration per line.
* Comments state constraints the code cannot (`// guarded by the mixing-thread stop`), not what the next line does.
* **Code comments and identifiers in English.** Only user-facing strings inside `getText(…)` are Chinese.
