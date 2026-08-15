# Overview

[← Back to index](README.md)

**Emus for 3DS** is not one emulator — it is a repository that builds **three separate 3DS applications** from a single shared frontend:

| Application | Console | Core provenance |
|---|---|---|
| `virtuanes_3ds` | Nintendo Entertainment System / Famicom (+ FDS) | VirtuaNES (Norix) |
| `temperpce_3ds` | TurboGrafx-16 / PC-Engine (+ CD-ROM²) | Temper (Exophase) |
| `picodrive_3ds` | Mega Drive / Genesis, Master System, **Sega CD**, **32X** | PicoDrive 1.92 (notaz) |

Each is a distinct `.3dsx`/`.cia` with its own icon, banner and product code. They share `src/3ds/` — the entire menu, UI, input, audio, file browser, settings and GPU wrapper — and plug their core in behind the `impl3ds*` contract described in [Architecture](architecture.md).

## Fork lineage

```
VirtuaNES / Temper / PicoDrive  (PC cores)
   └─ bubble2k16/emus3ds        (original 3DS ports, consolidated into one repo in 2018)
        └─ R-YaTian/emus3ds     (current upstream — i18n, themes, screen swap, modern toolchain)
             └─ this checkout   (origin = JorgeHSantana/emus3ds, personal fork)
```

bubble2k16 also published standalone `picodrive_3ds` and `temperpce_3ds` repositories. Those are **abandoned** (last commit January 2018) and superseded by this consolidated repo — do not use them.

R-YaTian's continuation consolidated the worthwhile community forks (CarlosEFML, JoKeRzBoX, sleepingkirby, TBirdSoars, xxxxst) and is the reason this checkout builds at all: see [Build System](build-system.md#the-libctru-problem).

## Key characteristics

These distinguish it from a vanilla port of any of the three cores:

* **One frontend, three cores.** The pluggable-core design is the project's defining trait. `src/3ds/` knows nothing about any console — it calls ~25 `impl3ds*` functions that each core implements. See [Architecture](architecture.md).
* **Two different rendering strategies coexist.** VirtuaNES and PicoDrive render in software into a linear buffer that is uploaded to a texture; TemperPCE reproduces the PC-Engine VDC on the PICA200 with a tile cache and shaders. Both paths live behind the same `3dsvideo` API. See [Rendering Pipeline](rendering.md).
* **Audio is CSND, not NDSP.** A 1-second circular buffer per channel, with the play position *computed from system ticks* because CSND cannot report it. See [Audio and Timing](audio-and-timing.md).
* **The 3D slider is not stereoscopic.** It toggles the LCD parallax barrier as a sharpness hack (a trick lifted from RetroArch). There is no per-eye rendering anywhere in this codebase.
* **PicoDrive escalates to kernel privileges** via an SVC hack to obtain RWX memory for the SH2 / SVP dynamic recompilers — which is why 32X is only usable from the `.cia` build. See [PicoDrive Core](core-picodrive.md#the-svc-hack-and-dynarec).
* **The UI is authored in Chinese.** Source string literals are Simplified Chinese; English is a compiled `.mo` translation shipped in romfs. See [i18n](i18n.md).

All three run on Old 3DS/2DS; New 3DS is faster across the board and is effectively required for 32X.

## Repository layout

```
emus3ds/
├── Makefile                 # i18n ONLY (make pot) — does NOT build the emulators
├── virtuanes-make           # \
├── temperpce-make           #  > the three real build files (make -f <name>)
├── picodrive-make           # /
├── src/
│   ├── 3ds/                 # THE SHARED FRONTEND (48 files) — see platform-layer.md
│   │   ├── 3dsmain.cpp      # app shell, menus, emulation loop, frame pacing
│   │   ├── 3dsgpu.cpp       # GPU wrapper over the legacy libctru API
│   │   ├── gpulib.cpp/.h    # vendored re-implementation of GPU_* functions libctru removed
│   │   ├── 3dsvideo.cpp     # software-buffer / hardware-target render plumbing
│   │   ├── 3dssound.cpp     # CSND ring buffer + mixing thread
│   │   ├── 3dsmenu/3dsui/3dsthemes/3dsfont   # second-screen UI
│   │   ├── 3dsgettext.cpp   # .mo loader (i18n)
│   │   ├── 3dsgbk/3dsutf8togbk               # Chinese charset + font-table support
│   │   ├── inputRedirect.*  # UDP remote-input server (port 4950)
│   │   ├── 3dshack.c        # SVC/kernel hack for RWX memory (dynarec)
│   │   └── 3dsinterface.h   # THE CONTRACT every core implements
│   └── cores/
│       ├── virtuanes/       # + virtuanes/3ds/  (core-side glue)
│       ├── temperpce/       # + temperpce/3ds/
│       └── picodrive/       # + picodrive/3ds/
├── po/en_US/emus3ds.po      # English translation (214 strings)
├── emus3ds.pot              # extraction template
├── pinyin/                  # pinyin.txt + generator, for Chinese filename sorting
├── gbk.bin                  # 2 MB GBK font table
├── makerom/                 # bundled makerom binaries (3 host platforms)
├── screenshots/
└── readme.md, readme-{virtuanes,temperpce,picodrive}.md
```

Each core additionally owns `src/cores/<core>/assets/` holding its `icon.png`, `cia.rsf`, `cia.bnr`, `cia.icn` and a `romfs/` containing the top-screen splash image and the compiled `locale/*/emus3ds.mo`.

## What is *not* here

Worth stating up front, because the snes9x_3ds documentation set covers all of these and readers coming from there will look for them:

* **No CI** — there is no `.github/` directory.
* **No test suite** — no `tests/`, no host-side harness.
* **No `LICENSE` file** at the repository root.
* **No `CHANGELOG.md`** — per-core change history lives at the bottom of each `readme-*.md`.
* **No stereoscopic 3D**, no thumbnails/boxart, no save-state screenshots, no bezel overlays, no scanlines, no per-game asset packs, no directory cache, no session log.

See [Project Meta](project-meta.md) for what exists in their place.
