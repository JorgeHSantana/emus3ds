# Build System

[← Back to index](README.md)

## There is no single build

The root `Makefile` **does not build anything**. It exists only to regenerate the i18n template (see [i18n](i18n.md)). The three applications are built by invoking their own makefile explicitly:

```bash
make -f virtuanes-make
make -f temperpce-make
make -f picodrive-make
```

Each is a self-contained devkitPro two-pass makefile (`ifneq ($(BUILD),$(notdir $(CURDIR)))` re-invokes itself inside `build/`). They are ~90 % identical; the differences are catalogued below.

## Toolchain

* **devkitPro / devkitARM** (`DEVKITARM` is a hard requirement), libctru, **stock citro3d**, zlib (PicoDrive only).
* External tools via `3ds_rules`: `picasso` (shaders), `bin2s`, `3dsxtool`, `smdhtool`.
* **`msgfmt`** (GNU gettext) is required — it is a build dependency, not optional: the default `all` target compiles `po/*/emus3ds.po` into `romfs/locale/*/emus3ds.mo` before linking.
* `makerom` is **bundled** in `makerom/`, selected by host detection.

### The libctru problem

The 2018 codebase calls ~100 `GPU_*` functions that modern libctru **removed** (`GPU_SetFloatUniform`, `GPU_SetTexEnv`, `GPU_SetAlphaTest`, `GPU_SetViewport`, `GPU_DepthMap`, `GPU_SetScissorTest`, …). R-YaTian solved this by vendoring [`src/3ds/gpulib.cpp`](../src/3ds/gpulib.cpp) — a re-implementation of the removed API on top of direct GPU register writes. Its own header calls it *"Deprecated GPU functions which should not be used in new code."*

This is why bubble2k16's original repository no longer compiles on a current toolchain and R-YaTian's does. `-lcitro3d` appears in `LIBS`, but **no `C3D_*` call exists anywhere in `src/3ds/`** — citro3d is linked, not used. See [Rendering Pipeline](rendering.md#gpulib--the-legacy-gpu-shim).

## Compiler flags

Common to all three:

```
ARCH   = -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
CFLAGS = -g -O3 -mword-relocations -finline-limit=20000 -ffunction-sections
         -D__3DS__ -DUSE_FILE32API -DLSB_FIRST -DARM_ARCH
```

Per-core differences — these are real and easy to trip over:

| | VirtuaNES | TemperPCE | PicoDrive |
|---|---|---|---|
| C++ standard | `gnu++23` | **`gnu++17`** | `gnu++23` |
| `-fno-rtti` | **absent** | present | present |
| `-fpermissive` | **absent** | present | present |
| `-fno-exceptions` | present | present | present |
| Extra libs | — | — | `-lz` |

There is **no `-Wall`, no `-Wextra`, and no `-Werror`** in any of the three. A change that would fail snes9x_3ds's strict build will compile silently here.

PicoDrive additionally defines the core's feature set:

```
-D_ASM_DRAW_C -D_ASM_MEMORY_C -D_ASM_MISC_C -D_ASM_YM2612_C -D_ASM_CD_MEMORY_C
-D_ASM_32X_DRAW -DEMU_C68K -D_USE_DRZ80 -D__arm__ -DDRC_SH2 -D_SVP_DRC
```

`-DDRC_SH2` and `-D_SVP_DRC` enable the dynamic recompilers — see [PicoDrive Core](core-picodrive.md).

`RELEASE=1` adds `-DEMU_RELEASE`, but see the [gotcha](developer-gotchas.md#emu_release-is-always-on) — the macro is also hardcoded in `3dsemu.h`, so this flag changes nothing.

## Source list

Unlike snes9x_3ds's hand-maintained `CPPFILES`, **everything is globbed**:

```make
CFILES   := $(foreach file,$(notdir $(wildcard src/3ds/*.c)), 3ds/$(file)) \
            $(foreach file,$(notdir $(wildcard src/cores/picodrive/*.c)), …) …
```

Adding a new `.c`/`.cpp` to an already-listed directory works with no makefile edit. Adding a new **directory** does require two edits: the glob line *and* a matching `mkdir -p` in the `$(BUILD)` rule (~25 hand-written `mkdir` lines for PicoDrive, [`picodrive-make:220-244`](../picodrive-make#L220)).

## Shaders

`src/cores/<core>/3ds/*.v.pica` (plus optional matching `.g.pica` geometry shaders) are assembled by `picasso` through a local `shader-as` macro that also generates the `*_shbin.h` header. Each core ships four: `shaderfast2`, `shaderslow`, `shaderslow2` (+ geometry variants).

## Targets

| Target | Produces |
|---|---|
| `all` (default) | `.mo` files → `build/` → **`cia`** |
| `$(BUILD)` | creates every `build/…` subdirectory, then recurses into the second pass |
| `cia` | `picodrive_3ds.cia` via bundled `makerom` and the core's `assets/cia.rsf` |
| `$(OUTPUT).3dsx` | `.3dsx` + `.smdh` (built from `$(OUTPUT).elf`) |
| `clean` | removes `build/`, `.3dsx`, `.cia`, `.smdh`, `.elf` |

### makerom host detection

[`picodrive-make:190-211`](../picodrive-make#L190) maps host to binary:

| `uname -s` | `uname -m` | Binary |
|---|---|---|
| `Darwin` | `x86_64` | `makerom/darwin_x86_64/makerom` |
| `Linux` | `x86_64` | `makerom/linux_x86_64/makerom` |
| `CYGWIN_NT` / `MINGW64_NT` / `MSYS_NT` | any | `makerom/windows_x86_64/makerom.exe` |

**How these projects are actually built:** inside the `devkitpro/devkitarm` container with the repo bind-mounted, e.g.

```bash
docker run --rm --platform linux/amd64 \
  -v "$PWD":/emus3ds -w /emus3ds \
  devkitpro/devkitarm make -f picodrive-make
```

The image is multi-arch (`linux/amd64` + `linux/arm64`); the **amd64** variant is the one in use, so `uname -sm` inside reports `Linux x86_64`, the second row matches, and packaging works. Note that on Apple Silicon a plain `docker run devkitpro/devkitarm` — with no `--platform` — pulls the **arm64** image instead and reports `Linux aarch64`, which matches nothing.

Two environments are therefore unhandled, neither of them the current workflow:

* **macOS host, no container** → `Darwin arm64`.
* **Native arm64 container** → `Linux aarch64`.

In either case `MAKEROM` stays empty and the `cia` rule fires `$(error "CIA creation is not supported on this platform (…)")`. Because `all` depends on `cia`, that lands **after the entire tree has compiled**.

Filling the gaps needs both a makefile case and a matching binary — only three x86_64 binaries are bundled. `snes9x_3ds/makerom/macos_arm64/makerom` covers Darwin; Linux aarch64 needs a Project_CTR build. See [Code Audit §4.3](code-audit.md#43-portability-makerom-host-detection-is-incomplete).

The bundled binaries carry **no provenance documentation** — no versions, no SHA-256. There is no equivalent of snes9x_3ds's `makerom/BINARY_SOURCES.md`.

## CIA packaging

`makerom -rsf <core>/assets/cia.rsf -elf … -icon cia.icn -banner cia.bnr -f cia -DAPP_ROMFS=…`

Unlike snes9x_3ds there is no CCI/`.3ds` target and no encrypted variant. The banner and icon are **prebuilt and committed** per core; there is no `bannertool` rule.

`APP_ROMFS` points at `src/cores/<core>/assets/romfs`, which carries the top-screen splash PNG and the compiled `locale/<lang>/emus3ds.mo`.

## i18n build

```make
MO_FILES := $(foreach lang,en_US,$(APP_ROMFS)/locale/$(lang)/emus3ds.mo)

$(MO_FILES): $(APP_ROMFS)/locale/%/emus3ds.mo: $(TOPDIR)/po/%/emus3ds.po
	msgfmt -c --output-file=$@ $<
```

The language list is **hardcoded in each of the three makefiles**. Adding a language means editing all three `foreach lang,…` lines, not just dropping a `.po` in `po/`. See [i18n](i18n.md#adding-a-language).
