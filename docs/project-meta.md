# Project Meta — Releases, Lineage, Licensing

[← Back to index](README.md)

## What this project does not have

Stated first, because the absences are structural rather than incidental:

| | Status |
|---|---|
| CI | **None** — no `.github/` directory, no workflows, no automated build |
| Tests | **None** — no `tests/`, no host harness, no test target |
| `LICENSE` at the root | **None** — see [Licensing](#licensing) |
| `CHANGELOG.md` | **None** — per-core history lives at the bottom of each `readme-*.md` |
| Contribution policy | **None** — no `CONTRIBUTING.md`, no PR template, no branch policy |
| Issue templates | **None** |

There is exactly one build entry point per core and it is manual.

## Releases

Tagged releases live on **[R-YaTian/emus3ds/releases](https://github.com/R-YaTian/emus3ds/releases)**:

| Tag | Date | Notes |
|---|---|---|
| `ver_r3` | 2025-09-25 | current — linear filter option, translation updates |
| `ver_r2` | 2024-11-05 | i18n, dark mode, screen swap |
| `chs_v1` | 2023-12-12 | first Chinese release, fork consolidation |

Each release ships `.3dsx` and `.cia` for all three applications. The root `Makefile` still carries `APP_VERSION := R2` — stale relative to the R3 tag.

Application versions are independent of the release tag and are hardcoded as `impl3dsTitleText`:

| Application | Version string |
|---|---|
| `virtuanes_3ds` | `VirtuaNES for 3DS v1.04R` |
| `temperpce_3ds` | `TemperPCE for 3DS v1.04R` |
| `picodrive_3ds` | `PicoDrive for 3DS v0.96R` |

The trailing `R` marks R-YaTian's continuation.

## Git context of this checkout

* Remotes: `origin` = JorgeHSantana/emus3ds (personal fork), `ryatian` = R-YaTian/emus3ds (upstream), `bubble2k16` = the original project (network root).
* **234 commits.** Authorship: bubble2k16 199, R-YaTian 20, fangrong 14, James-Makoto 1.
* HEAD is `a10138f` — *"Add linear filter option, update translations"*, 2025-09-25.

### Fork consolidation

R-YaTian's first five commits (2023-11-30) merged the worthwhile community forks in one pass:

```
Merge from CarlosEFML's emus3ds fork (#1)
Merge from JoKeRzBoX's; Update Makefile and clean...
Merge from sleepingkirby's emus3ds
Merge from TBirdSoars's emus3ds fork
Merge from xxxxst's emus3ds fork
```

This is why R-YaTian's is the only fork worth tracking: the other 30 forks of `bubble2k16/emus3ds` are either untouched or already absorbed here.

### Themes since

| Period | Work |
|---|---|
| Dec 2023 | Chinese support, pinyin sorting, exit-crash fixes, PicoDrive mappers from libretro, *Demons of Asteborg* fix, TemperPCE warning cleanup, sound-after-menu and HOME-button freeze fixes |
| Oct 2024 | `gnu++23`, lodepng update, GPU code refresh, disable-3D-slider option, **screen swap**, **dark mode** |
| Nov 2024 | **i18n** (`ver_r2`) |
| Sep 2025 | linear filter option (`ver_r3`) |

### Related third-party work

**[sandraromain/emus3ds](https://github.com/sandraromain/emus3ds)** — active August 2026, 17 commits ahead of bubble2k16. Adds a GitHub Actions workflow for PicoDrive and `picodrive3ds_ram_cheats_fix.patch`, which fixes the 16-bit cheat-width defect described in [Save States and Cheats](saves-and-cheats.md#per-core-decoders). Not merged upstream.

## Open issues (R-YaTian's tracker)

Only three have ever been filed:

* **#5** *Out of sync sound in Picodrive* — open. Relevant background in [Audio and Timing](audio-and-timing.md#where-the-play-head-is--the-central-hack): the play position is derived from ticks rather than read from hardware, so drift is a structural risk.
* **#4** *PicoDrive region-locked games stuck on the region screen* — open, with a workaround posted.
* **#3** *English branch* — closed by the i18n work.

Expect little maintainer throughput. This is a fork you carry, not one you contribute to.

## Licensing

**There is no `LICENSE` file at the repository root and no `THIRD_PARTY_NOTICES`.** The combined work has no stated licence. What exists is per-component:

| Component | Licence | Evidence |
|---|---|---|
| **PicoDrive** | **MAME licence** | `pico/pico.c` header: *"This work is licensed under the terms of MAME license. See COPYING file in the top-level directory."* — **and that `COPYING` file is not present in this repository** |
| **VirtuaNES** | Norix's original terms | `NES/*.cpp` headers carry authorship (*"NES Emulation core — Norix, written 2001/02/22"*) but no licence text |
| **Temper** | Exophase's original terms | no licence header in `main.c`; `src/cores/temperpce/README.md` is the GCW0 readme |
| **`3dsgettext.cpp/.h`** | **GPL-3.0-or-later** | full header: *"Copyright (C) 2024 R-YaTian, ported from ftpd, Copyright (C) 2024 Michael Theall"* |
| **lodepng** | zlib | vendored in `src/3ds/lodepng.cpp` |
| **`gpulib`** | derived from libctru | libctru is zlib-licensed |
| **`gpu3dsSetParallaxBarrier`, `gpu3dsCheckSlider`** | RetroArch-derived | annotated *"Taken from RetroArch"* in `3dsgpu.cpp` |
| **makerom binaries** | Project_CTR | bundled with **no provenance documentation** — no versions, no hashes |

Two consequences worth being explicit about:

1. **The GPL-3.0 `3dsgettext` is linked into every build.** GPL-3 is not compatible with the MAME licence's non-commercial restrictions in the way a single distributable binary requires. Redistribution of the compiled applications sits on unresolved ground.
2. **PicoDrive's `COPYING` is referenced but missing.** The file its own headers point at was not carried over when the cores were consolidated into this repository.

If you plan to redistribute, restore the per-core licence files from upstream first.

## Emulator compatibility

The code detects emulators through `emulator.isReal3DS` and adapts in three places:

* **No audio mixing thread** — under Citra/Azahar the thread is never created; audio must be pumped explicitly ([`3dssound.cpp:403`](../src/3ds/3dssound.cpp#L403)).
* **Different shaders** — `shaderslow2` (vertex only) replaces `shaderfast2` (geometry shader, stride 6), and vertex lists are allocated smaller.
* **Frame pacing** was meant to be skipped, but that guard is inside `#ifndef EMU_RELEASE` and is therefore dead — see [Developer Gotchas](developer-gotchas.md#emu_release-is-always-on).

There is no `make citra` target; launching under an emulator is manual.

## Installing on console

* `.cia` — install with FBI or an equivalent title manager. **Required for PicoDrive 32X**, because the SVC hack that enables the SH2 dynarec only succeeds under CIA with appropriate custom firmware.
* `.3dsx` — copy to `sd:/3ds/`, launch through the Homebrew Launcher. Works for all three, but PicoDrive runs the interpreter instead of the recompiler.

Application data goes to `sdmc:/emus3ds/` — see [Settings and Storage](settings-and-storage.md#sd-card-layout).
