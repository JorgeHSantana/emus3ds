# Emus for 3DS — Documentation

Technical context documentation for the **emus3ds** repository — three emulator cores (NES, PC-Engine, Mega Drive) sharing one 3DS frontend.
Generated 2026-08-15 from source analysis of the codebase at commit `a10138f` (R-YaTian release **R3**).

## Table of Contents

| Document | Contents |
|---|---|
| [Overview](overview.md) | What the project is, fork lineage, the three cores, repository layout |
| [Build System](build-system.md) | Three makefiles, toolchain, flags, the i18n build, CIA packaging |
| [Architecture](architecture.md) | Shared layer ↔ pluggable core, the `impl3ds*` contract, per-frame control flow |
| [Platform Layer](platform-layer.md) | `3dsmain`, `3dsgpu`, `3dsvideo`, input, files, config, and the other `3ds*` modules |
| [Rendering Pipeline](rendering.md) | The two render paths (software blit vs GPU tile cache), `gpulib`, the parallax-barrier trick |
| [Audio and Timing](audio-and-timing.md) | CSND ring buffer, mixing thread, tick-derived play position, frame pacing |
| [VirtuaNES Core](core-virtuanes.md) | NES core provenance, mappers, software PPU, palettes |
| [TemperPCE Core](core-temperpce.md) | PC-Engine core, the GPU-accelerated VDC, CD-ROM² and syscards |
| [PicoDrive Core](core-picodrive.md) | Mega Drive / Master System / **Sega CD** / **32X**, SH2 DRC, the SVC hack |
| [Settings and Storage](settings-and-storage.md) | Global vs per-game settings, config format, SD card layout |
| [Save States and Cheats](saves-and-cheats.md) | Per-core state formats, SRAM, cheat formats and engine |
| [Menu and UI](menu-ui.md) | Second-screen menu system, software rasterizer, themes, fonts, GBK/pinyin |
| [Internationalization](i18n.md) | The gettext pipeline, why the source strings are Chinese, adding a language |
| [Project Meta](project-meta.md) | Releases, fork lineage, licensing, what this project does *not* have |
| [Developer Gotchas](developer-gotchas.md) | Cross-cutting invariants, dead code and live bugs to know before changing code |
| [**Code Audit**](code-audit.md) | Verified defects with severity, mechanism and fix — memory safety, leaks, dead code, redundancy |
| [**snes9x_3ds ↔ emus3ds**](snes9x-convergence.md) | Measured differences between the two projects and a staged path to merging them |
| [Coding Standard](CODING_STANDARD.md) | Style and discipline for new code written in this fork |

## Quick Facts

* **What**: three separate 3DS applications built from one repository — `virtuanes_3ds`, `temperpce_3ds`, `picodrive_3ds` — sharing the whole frontend (`src/3ds/`).
* **Lineage**: bubble2k16/emus3ds → **R-YaTian/emus3ds** (current upstream) → this fork.
* **Current versions**: VirtuaNES **v1.04R**, TemperPCE **v1.04R**, PicoDrive **v0.96R** (the `R` suffix marks R-YaTian's continuation).
* **Language/toolchain**: C++23 (C++17 for TemperPCE), devkitARM, libctru, **stock citro3d** — but the code uses the *legacy* libctru GPU API through a vendored [`gpulib`](rendering.md#gpulib--the-legacy-gpu-shim) shim.
* **Audio**: **CSND**, channels 10/11, 44.1 kHz — not NDSP.
* **ROM formats**: `.nes/.fds` (VirtuaNES), `.pce/.cue` (TemperPCE), `.sms/.md/.smd/.gen/.rom/.bin/.iso/.32x` (PicoDrive).
* **Data root on console**: `sdmc:/emus3ds/` — but per-game files (config, SRAM, save states) live **next to the ROM**.
* **UI language**: source strings are **Simplified Chinese**; English is a translation loaded from romfs. See [i18n](i18n.md).
* **License**: no `LICENSE` file at the root; each core carries its own upstream license. See [Project Meta](project-meta.md#licensing).

## Reading order

If you are coming from **snes9x_3ds**, start with [snes9x_3ds ↔ emus3ds](snes9x-convergence.md) — it measures exactly where the two projects diverged and what that costs. Then [Architecture](architecture.md) for the `impl3ds*` contract (recognisable, but only 7 function names survive in both projects), and [Developer Gotchas](developer-gotchas.md) for the traps that differ most from what you would expect.

Otherwise: [Overview](overview.md) → [Architecture](architecture.md) → the core you care about.

## Conventions in these documents

* Source references are clickable and line-anchored: [`3dsmain.cpp:903`](../src/3ds/3dsmain.cpp#L903).
* Chinese UI strings are quoted as they appear in source, with an English gloss — the source language really is Chinese, see [i18n](i18n.md).
* Statements about defects were verified against the source at `a10138f` and are collected in [Developer Gotchas](developer-gotchas.md); each carries the file and line so you can confirm before acting.
