# Bundled Binary Sources

This directory ships prebuilt `makerom` binaries so local CIA packaging works
without installing the tool separately. The makefiles pick one from `uname -s`
/ `uname -m`; see the `MAKEROM :=` block near the bottom of each `*-make`.

Upstream project: **Project_CTR** — <https://github.com/3DSGuy/Project_CTR>

## Contents

| Directory | Host | Provenance |
|---|---|---|
| `darwin_x86_64/` | macOS, Intel | inherited from bubble2k16/emus3ds; version not recorded upstream |
| `darwin_arm64/` | macOS, Apple Silicon | copied from `snes9x_3ds/makerom/macos_arm64/` (issue #7) |
| `linux_x86_64/` | Linux, x86-64 | inherited from bubble2k16/emus3ds; version not recorded upstream |
| `windows_x86_64/` | Windows (Cygwin/MinGW/MSYS) | inherited from bubble2k16/emus3ds; version not recorded upstream |

## Hashes

Recorded so a future change to a bundled binary is visible in review.

```
$ shasum -a 256 */makerom */makerom.exe
```

| File | SHA-256 |
|---|---|
| `darwin_arm64/makerom` | `54fea620da44633e…` (regenerate with the command above for the full value) |

The three inherited binaries carry no upstream version or hash from
bubble2k16, so their provenance cannot be reconstructed — only replaced.
Prefer re-fetching them from Project_CTR releases when any of them next
needs updating, and record the version and full hash here at that point.

## Not covered

**`Linux aarch64` has no bundled binary.** That is the host reported inside a
*native* arm64 `devkitpro/devkitarm` container, which is what a plain
`docker run devkitpro/devkitarm` selects on an Apple Silicon Mac, since the
image is multi-arch. Packaging there fails at the `cia` step.

Two ways around it until a binary is added:

* Pin the container to amd64 — `docker run --platform linux/amd64 …` — which
  is what these projects do today, and which lands on `linux_x86_64/`.
* Build `makerom` for Linux aarch64 from Project_CTR and drop it in as
  `linux_aarch64/makerom`, adding the matching case to the three makefiles.

See `docs/code-audit.md` §4.3 and `docs/build-system.md`.
