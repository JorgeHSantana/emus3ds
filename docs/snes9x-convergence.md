# snes9x_3ds ↔ emus3ds — Differences and Convergence Path

[← Back to index](README.md)

Written for the goal of eventually merging the two codebases into one frontend serving four cores (SNES, NES, PC-Engine, Mega Drive). All measurements were taken from `snes9x_3ds` at `3eafe3b` and `emus3ds` at `a10138f`.

## Executive summary

The two projects share an ancestor and the resemblance is real — 21 files still carry the same name. But they have diverged along **four independent axes**, and only one of them is expensive:

| Axis | Gap | Cost to close |
|---|---|---|
| **GPU API** | citro3d vs legacy libctru + `gpulib` shim | **High** — this is the blocker |
| `impl3ds*` contract | 7 of 58 names in common | Medium — much of it is renames |
| Settings/menu model | two incompatible designs | Medium |
| Everything else (audio, files, config, UI) | mechanical differences | Low |

The good news, established by measurement below: **the base you build on barely affects the cost of porting your snes9x features**, because those features are already almost decoupled from the SNES core. The expensive part is unification itself, not feature migration.

---

## 1. Structural comparison

| | snes9x_3ds | emus3ds |
|---|---|---|
| Cores | 1 (SNES) | 3 (NES, PC-Engine, Mega Drive) |
| Applications produced | 1 | 3 separate `.3dsx`/`.cia` |
| Platform layer | `source/3ds*.{cpp,h}` — **30,063 lines** | `src/3ds/` — **40,702 lines** |
| Core location | `source/Snes9x/` | `src/cores/<core>/` |
| Core boundary | `3dsimpl.cpp` + `S9x*` callbacks | `3dsinterface.h` + per-core `3dsimpl.cpp` |
| Build | one `Makefile`, explicit `CPPFILES` | three `<core>-make`, globbed sources |
| Language | `gnu++17` | `gnu++23` (TemperPCE `gnu++17`) |
| Warnings | `-Wall -Wextra -Werror` (default on) | none |
| Tests | 26 files, `make test` | **0** |
| CI | 3 GitHub workflows | **none** |

**emus3ds already has the multi-core architecture.** That is the single most important asset for convergence: `3dsinterface.h` is a clean, well-commented contract, and adding a fourth core is the shape the project was designed for. Convergence means *moving snes9x_3ds's infrastructure onto emus3ds's plugin skeleton*, not the reverse.

### File-level overlap

Of the `3ds*` files, **21 share a name**, 29 are snes9x-only, 21 are emus3ds-only.

Same name, per-file divergence (`diff` = changed lines, both directions):

| File | snes9x | emus3ds | diff | Read as |
|---|---|---|---|---|
| `3dsfont.h` | 14 | 14 | 16 | **essentially identical** |
| `3dsexit.h` | 9 | 14 | 5 | essentially identical |
| `3dsthemes.h` | 40 | 42 | 48 | close |
| `3dsexit.cpp` | 54 | 38 | 42 | close |
| `3dsconfig.h` | 56 | 34 | 50 | close |
| `3dsfont.cpp` | 13,852 | 13,853 | 1,267 | same three fonts, minor edits |
| `3dsthemes.cpp` | 75 | 55 | 125 | 3 themes vs 2 |
| `3dsconfig.cpp` | 177 | 159 | 224 | versioned vs positional |
| `3dssound.h` | 119 | 100 | 121 | NDSP vs CSND |
| `3dsui.h` | 70 | 132 | 152 | emus3ds added GBK + screen swap |
| `3dsmenu.h` | 197 | 197 | 308 | same size, different model |
| `3dsinput.h` | 27 | 61 | 50 | emus3ds added 2P/UDP |
| `3dsfiles.h` | 98 | 51 | 107 | snes9x added cache + paths |
| `3dssound.cpp` | 425 | 467 | 610 | different backends |
| `3dsui.cpp` | 631 | 806 | 653 | — |
| `3dsinput.cpp` | 171 | 267 | 324 | — |
| `3dsfiles.cpp` | 780 | 307 | 901 | snes9x is far richer |
| `3dsmenu.cpp` | 1,477 | 1,282 | 1,831 | — |
| `3dsgpu.h` | 517 | 175 | 526 | **snes9x 3× larger** |
| `3dsgpu.cpp` | 1,055 | 1,158 | 1,607 | different APIs entirely |
| `3dsmain.cpp` | 3,103 | 1,106 | 3,979 | **snes9x 3× larger** |

Only in **snes9x_3ds** (29): `3dsimpl*`, `3dssettings`, `3dslcd`, `3dslog`, `3dstimer`, `3dsutils`, `3dsui_img`, `3dsui_notif`, `3dsdirentry`, and your feature modules `3dsmsu*`, `3dsrewind*`, `3dsstereosig`.

Only in **emus3ds** (21): `3dsinterface.h` (the contract), `3dsvideo`, `3dscheat`, `3dsgettext`, `3dsgbk`, `3dsutf8togbk`, `3dshack`, `3dsopt`, `3dsmatrix`, `3dsemu`, `3dstypes`, `3dsdbg`.

Note the asymmetry: `3dsimpl*` is *shared-layer* in snes9x_3ds but *per-core* in emus3ds — which is exactly right, and exactly what a merge would formalise.

---

## 2. The four axes

### Axis 1 — GPU API (the blocker)

| | snes9x_3ds | emus3ds |
|---|---|---|
| `C3D_*` call sites | **195** | **0** |
| Legacy `GPU_*` call sites | **0** | **100** |
| Library | patched citro3d v1.7.1 (`patches/citro3d-uniforms-maxdirty.patch`, vendored in `libs/`) | stock citro3d **linked but never called** |
| Shim | none needed | `src/3ds/gpulib.cpp` re-implements the `GPU_*` functions libctru deleted |
| Render-state batching | `SGPURenderState` 64-bit packed union + XOR diffing | none — direct, unbatched state calls |

These are one full API generation apart. **No GPU code moves between the projects unmodified.** A merged frontend must pick one, and it has to be citro3d — `gpulib` exists to keep 2018 code alive, not as a foundation.

Scope of the migration: `3dsgpu.cpp` (1,158 lines) plus each core's `3dsimpl_gpu.cpp`, plus TemperPCE's `video_hw.cpp` (33 KB), plus the shaders. This is the bulk of the whole convergence effort and it gates the stereo-3D port, which is entirely citro3d-dependent.

### Axis 2 — the `impl3ds*` contract

58 distinct names across both projects; **7 in common**:

```
impl3dsLoadROM   impl3dsSaveState   impl3dsLoadState   impl3dsResetConsole
impl3dsFinalize  impl3dsGenerateSoundSamples   impl3dsOutputSoundSamples
```

**20 emus3ds-only** — but several are pure renames of snes9x equivalents:

| emus3ds | snes9x_3ds | Verdict |
|---|---|---|
| `impl3dsInitializeCore` | `impl3dsInitialize` | rename |
| `impl3dsEmulationRunOneFrame` | `impl3dsRunOneFrame` | rename |
| `impl3dsRomExtensions` | (Makefile/`3dsfiles` constant) | trivial |
| `impl3dsGetROMFrameRate` | derived in `settings3dsUpdate()` | small |
| `impl3dsAddCheat` / `ClearAllCheats` / `SetCheatEnabledFlag` | core-side `cheats.cpp` | small |
| `impl3dsReadWriteSettings{Global,ByGame}` | `3dsconfig` + `3dssettings` | **the real work** |
| `impl3dsApplyAllSettings`, `impl3dsCopyMenuToOrFromSettings`, `impl3dsOnMenuSelected{,Changed}` | `3dssettings` + menu callbacks | **the real work** |
| `impl3dsInitializeDefaultSettings{Global,ByGame}` | `3dssettings` defaults | **the real work** |
| `impl3dsTitleImage` / `impl3dsTitleText` / `impl3dsPrepareForNewFrame` / `impl3dsEmulationBegin` / `impl3dsEmulationPaused` | mostly inline in `3dsmain` | small |

**31 snes9x-only** — your additions plus the richer feature surface: `impl3dsSceneRender`/`SceneRenderEye` (stereo), `impl3dsTakeScreenshot`/`PrepareScreenshot`/`ResetScreenshotTarget`, `impl3dsSaveStateSlot`/`LoadStateSlot`/`Auto`/`QuickSaveLoad`/`SelectSaveSlot`/`SlotHasState`, `impl3dsHasBrokenAudioStateSignature` + friends, `impl3dsSwapJoypads`, `impl3dsUpdateUiAssets`, `impl3dsApplyCacheOp`, `impl3dsFlushScreen`/`InvalidateScreen`/`ClearTopFramebuffers`.

Verdict: **the lifecycle and audio halves of the contract are close enough to reconcile mechanically.** The settings/menu half is a genuine redesign — see the next axis.

### Axis 3 — settings and configuration

| | snes9x_3ds | emus3ds |
|---|---|---|
| Model | `S9xSettings3DS` with `Setting::` enum namespaces and a `ButtonMapping<N>` template | `SSettings3DS` — bare `int` fields + `int OtherOptions[50]` |
| Ownership | shared `3dssettings.cpp` (571 lines) | declared shared, **defined per core** |
| File format | **versioned** `# v<x.y>`, keyed, forward-compatible | **positional** `fscanf` sequence, no version check |
| Adding a setting | anywhere; older files skip unknown keys | **append only**, or existing configs corrupt |
| Clamping | explicit per key | default `[0, 0xffff]` when omitted |
| Layout | centralised `sd:/3ds/snes9x_3ds/{configs,saves,savestates}/` | per-game files **next to the ROM** |

These two designs cannot coexist. snes9x_3ds's is strictly better (versioned, typed, forward-compatible) and should win — but adopting it means rewriting `impl3dsReadWriteSettings*` for three more cores, and migrating every existing user's config and save layout.

The `OtherOptions[50]` escape hatch is the specific thing to remove: it is untyped, unnamespaced, and two cores can collide on an index.

### Axis 4 — everything else

Mechanical, low-risk differences:

| Subsystem | snes9x_3ds | emus3ds | Note |
|---|---|---|---|
| **Audio backend** | NDSP, channel 0, wave buffers, `LightEvent`-driven | **CSND**, channels 10/11, 1 s ring, tick-derived position | see below |
| Audio fence | `snd3dsDrainMixing()` / `Resume` | none — `generateSilence` only | emus3ds is racier |
| CPU limit | `APT_SetAppCpuTimeLimit(45)` | `(30)` | |
| Frame pacing | `paceFrame()` + **LCD `VTotal` retuning** + VBlank sync | inline skew accumulator + `svcSleepThread` only | snes9x is exact; emus3ds drifts |
| File browser | directory cache (`SNIX` POD records), shared 512 KB I/O buffer, `mappings.txt` aliases | plain `readdir`, pinyin sort | 780 vs 307 lines |
| Logging | `3dslog` session log | none | |
| Profiling | `3dstimer` + in-game hotkey | `3dsopt`, no UI | |
| Themes | 3 | 2 | |
| i18n | none | **gettext, Chinese source strings** | emus3ds-only asset |
| Rendering | GPU-only | software **and** GPU, behind `3dsvideo` | emus3ds is more general |

**The audio backend deserves emphasis** because it directly gates your MSU-1/MD+ plans: emus3ds's NDSP path exists as [unreachable dead code](developer-gotchas.md#the-ndsp-audio-path-is-unreachable). `3dsmsu_ndsp.cpp` cannot be dropped in — either finish emus3ds's NDSP migration first, or write the streaming layer against CSND.

---

## 3. Porting your snes9x features

The measurement that matters most. SNES coupling per feature module, counting references to `Snes9x`/`Memory.`/`IPPU`/`PPU.`/`S9x`/`CPU.`/`APU.`:

| Module | Lines | SNES refs | Portability |
|---|---|---|---|
| `3dsrewindring.h` | 69 | **0** | direct |
| `3dsmsu_ndsp.cpp` | 121 | **0** | direct (but NDSP — see above) |
| `3dsstereosig.h` | 45 | **0** | algorithm direct, register table is not |
| `3dsrewind.cpp` | 132 | 6 | near-direct |
| `3dsmsu.cpp` | 320 | 1 | near-direct |
| `3dsfiles.cpp` | 780 | 2 | near-direct |
| `3dssettings.cpp` | 571 | 22 | coupled |

And the base-choice question, answered: your `source/3ds` has diverged so far from **both** upstreams that the base you merge onto changes almost nothing.

| File | your snes9x vs bubble2k16 | vs R-YaTian | delta |
|---|---|---|---|
| `3dsmain.cpp` | 3,555 | 3,599 | 1.2 % |
| `3dsmenu.cpp` | 1,766 | 1,827 | 3.5 % |
| `3dsui.cpp` | 388 | 653 | — |
| `3dssound.cpp` | 605 | 610 | 0.8 % |

### Per feature

**Rewind — cheapest, do it first.** `3dsrewindring.h` has zero SNES references; the six in `3dsrewind.cpp` are save-state calls, and `impl3dsSaveState`/`LoadState` are among the 7 names already common to both contracts. Works on all three cores with almost no adaptation.

**Files/browser — best value per hour.** 780 lines, 2 SNES references, against emus3ds's 307-line `3dsfiles.cpp`. Nearly a drop-in replacement, and it upgrades all three cores at once: directory cache, ZIP, shared I/O buffers, path derivation. The one addition needed is honouring `impl3dsRomExtensions` per core.

**MSU-1 → MD+ — self-contained project, good prospects.** `3dsmsu_ndsp.cpp` (0 SNES refs) is the reusable half; `3dsmsu.cpp` (320 lines, 1 ref) is the register/trigger protocol you would rewrite against the Mega Drive memory map. PicoDrive already carries CDDA infrastructure (`pico/cd/mcd.c`, `POPT_EN_MCD_CDDA`), which should shorten the path considerably. **Blocked on the audio backend**, not on the GPU.

**Stereo 3D — hardest, and partly blocked.** Three separate obstacles:

1. *No infrastructure at all.* emus3ds has zero per-eye rendering — the 3D slider is a [parallax-barrier toggle](rendering.md#the-3d-slider-is-a-sharpness-toggle-not-stereo), not depth. There is nothing to extend.
2. *The signature table is console-specific.* [`3dsstereosig.h`](../../snes9x_3ds/source/3dsstereosig.h) fingerprints 13 SNES PPU registers (`$2105`, `$212C/D`, `$2130/31`, `$2106`, `$420C`, `$2101`, `$2107-210C`) plus a WRAM watch byte. The masked-fingerprint *algorithm* has 0 SNES references and ports as-is; the register set must be redone per console (Mega Drive VDP, NES PPU, PC-Engine VDC).
3. *The renderer must expose layers* — and here the three cores are not equal:

   | Core | Renderer | Feasibility |
   |---|---|---|
   | **TemperPCE** | C, already GPU-based, **already has per-layer depth** (`bg_depth`, `spr_depth[2]`) and vertical-section tracking | **best starting point** |
   | **VirtuaNES** | C software rasteriser | tractable |
   | **PicoDrive** | hand-written ARM assembly (`pico/draw_arm.s`, `draw2_arm.s`) | avoid |

   Start with TemperPCE. Its `video_hw.cpp` is the closest thing in this repository to `gfxhw.cpp`, right down to the `<< 8` depth packing and a `vsect.h` whose include guard is still `_PPUVSECT_H_`.

4. And all of it is gated on **Axis 1** — stereo is citro3d-dependent throughout.

---

## 4. Suggested sequence

Ordered so that nothing is blocked and the tree stays buildable throughout.

**Phase 0 — make emus3ds safe to work in.** Fix the [live defects](developer-gotchas.md#live-defects) (the `setLanguage` pointer comparison, the `FILE*` leaks, the `3dscheat` overflow, the `3dsconfig` format string, the `memset` size), add `-Wall -Wextra`, add the `Darwin arm64` makerom case. Small, mechanical, and it stops you debugging someone else's bugs later.

**Phase 1 — port what is not blocked.** `3dsfiles` and rewind. No GPU dependency, no audio dependency, immediate benefit across three cores. Also the cheapest way to learn the `impl3ds*` contract in practice.

**Phase 2 — MD+ on PicoDrive.** Independent project, high user value. Decide the audio backend question here: either finish emus3ds's NDSP path, or write against CSND. Finishing NDSP is the better investment because Phase 4 wants it anyway.

**Phase 3 — the citro3d migration.** The heavy lift. Retire `gpulib`, port `3dsgpu` and the three `3dsimpl_gpu.cpp` files, bring over the `SGPURenderState` batching. Do TemperPCE's `video_hw.cpp` last — it is the most GPU-entangled.

**Phase 4 — stereo 3D**, starting with TemperPCE.

**Phase 5 — unify the settings model**, adopting snes9x_3ds's versioned/typed design, and only then merge the two `3dsmain.cpp` shells into one.

Full unification is the *consequence* of Phases 3 and 5, not a prerequisite for any of the earlier ones. Nothing here requires deciding the merge up front.

---

## 5. What emus3ds contributes back

Convergence is not one-directional. Four things exist here that snes9x_3ds does not have:

* **The plugin architecture itself** — `3dsinterface.h` is a better-factored core boundary than snes9x_3ds's `3dsimpl.cpp` + `S9x*` callbacks, and it is the reason a four-core frontend is plausible at all.
* **`3dsvideo`** — a clean abstraction over software-buffer *and* hardware-target rendering. snes9x_3ds is GPU-only and would need this to host a software core.
* **i18n** — a working gettext pipeline. snes9x_3ds has no translation infrastructure whatsoever.
* **`3dshack`** — verified kernel-privilege escalation for RWX memory. Nothing in snes9x_3ds needs a recompiler today, but the machinery is proven and reusable.

Plus `3dscheat`'s core-agnostic `.chx` loader, and `inputRedirect` for remote/2P input.
