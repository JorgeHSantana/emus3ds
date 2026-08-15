# Save States, SRAM and Cheats

[← Back to index](README.md)

## Save states

The shared layer knows nothing about state formats. It calls `impl3dsSaveState(slot)` / `impl3dsLoadState(slot)` and each core delegates to its own upstream serialiser.

### Slot naming — identical across all three cores

```c
if (slotNumber == 0) sprintf(ext, ".sta");        // the auto slot
else                 sprintf(ext, ".st%d", slotNumber - 1);
```

So slot 1 in the UI becomes `.st0` on disk, slot 2 becomes `.st1`, and the auto-save slot is `.sta`. Files are written **next to the ROM** via `file3dsReplaceFilenameExtension()`.

| Core | Serialiser | Source |
|---|---|---|
| VirtuaNES | `nes->SaveState(path)` / `nes->LoadState(path)` | `NES/State.h`, `Nes.cpp` |
| TemperPCE | `save_state(path, NULL)` / `load_state(path)` | `main.c` |
| PicoDrive | `PicoState(path, 1)` / `PicoState(path, 0)` | `pico/state.c` |

### Load-path differences

**VirtuaNES** ([`:852`](../src/cores/virtuanes/3ds/3dsimpl.cpp#L852)) guards on `nes` being non-null and returns `false` otherwise.

**PicoDrive** ([`:1078`](../src/cores/picodrive/3ds/3dsimpl.cpp#L1078)) is the most defensive — it checks the file exists *and* resets the console before loading:

```c
if (!IsFileExists(file3dsReplaceFilenameExtension(romFileNameFullPath, ext)))
    return false;
impl3dsResetConsole();
PicoState(path, 0);
```

The reset is necessary because `PicoState` restores over live state rather than replacing it wholesale.

**TemperPCE** ([`:1076`](../src/cores/temperpce/3ds/3dsimpl.cpp#L1076)) `return true` unconditionally on save — a full disk or a read-only card is reported as success.

### Auto save state

`settings3DS.AutoSavestate` (menu: *"auto-save state on exit and auto-load on start"*) writes slot 0 (`.sta`) when the ROM is closed and reloads it on next launch. It is a **global** setting, not per-game.

### What is missing

No save-state screenshots or previews, no broken-state detection, no format validation before overwriting the running game, and no post-load fixup pass. If a state file is truncated, behaviour is whatever the upstream core does with it. All four exist in snes9x_3ds and none was ported.

## SRAM

Handled entirely core-side, with no shared abstraction:

* **PicoDrive** — `emu_save_load_sram(<rom>.sram, 1)` on load ([`:690`](../src/cores/picodrive/3ds/3dsimpl.cpp#L690)) and `…, 0)` on save ([`:1042`](../src/cores/picodrive/3ds/3dsimpl.cpp#L1042)). Battery-backed RAM for **CD games** was added in v0.94.
* **TemperPCE** — `.sav` alongside the ROM.
* **VirtuaNES** — battery-backed WRAM through VirtuaNES's own path.

`settings3DS.SRAMSaveInterval` selects 1 s / 10 s / 60 s / off. The "off" option is labelled *"touch the bottom screen to save"* — with autosave disabled, opening the pause menu is the flush point. On Old 3DS a long interval is preferable because an SD write stalls emulation.

Unlike snes9x_3ds, the audio mixer is **not** switched to silence during the write; a long SRAM write can produce an audible artefact.

## Cheats

### The `.chx` text format

Shared across all three cores, implemented in [`3dscheat.cpp`](../src/3ds/3dscheat.cpp). One cheat per line, three comma-separated fields:

```
Y,ABCD-EFGH,Infinite lives
N,FFF0A2:0009,Max rings
```

| Field | Meaning |
|---|---|
| 1 | `Y`/`y` = enabled, anything else = disabled |
| 2 | the code, in whatever syntax the core's decoder accepts |
| 3 | display name (everything after the second comma, so names may contain commas) |

The file lives next to the ROM as `<rom>.chx`. `cheat3dsSaveCheatTextFile()` rewrites it on exit, preserving the enable flags the user toggled in the menu — so the format round-trips.

### Loading

`cheat3dsLoadCheatTextFile()` ([`:70`](../src/3ds/3dscheat.cpp#L70)) splits each line, then hands the code to the core:

```c
bool addedSuccess = impl3dsAddCheat(cheatEnabled, name, code);
if (addedSuccess)
    cheat3dsAddCheatToMenu(cheatEnabled, name, code);
```

**Only codes the core accepts reach the menu.** A malformed or unsupported code is dropped silently — there is no error surfaced to the user. With no cheats loaded the menu shows a single disabled row reading *"No cheats available for this game."*

Capacity is `MAX_CHEATS`; the menu array is `cheatMenu[MAX_CHEATS + 1]`, the extra slot holding the `MENU_MAKE_LASTITEM()` terminator.

### Per-core decoders

Only **PicoDrive** implements a real decoder ([`3ds/cheats.c`](../src/cores/picodrive/3ds/cheats.c)):

| Format | Syntax | Console |
|---|---|---|
| Game Genie, 16-bit | `ABCD-EFGH` | Mega Drive |
| Game Genie, 8-bit | `DDA-AAA-XXX` | Master System |
| Action Replay | `AAAAAA:DDDD` | Mega Drive |

Application is split across two per-frame passes — `ROMCheatUpdate()` for ROM-space patches and `RAMCheatUpdate()` for RAM pokes — both called from `impl3dsEmulationRunOneFrame()` before `PicoFrame()`, together with a one-shot `apply_cheats()`.

> **Known defect.** `decode_cheat()` does not record an operand width, so Mega Drive Game Genie codes and `AAAAAA:DDDD` Action Replay codes — both of which patch **16-bit words** — are applied as 8-bit writes. A fix exists in [sandraromain/emus3ds](https://github.com/sandraromain/emus3ds) (`picodrive3ds_ram_cheats_fix.patch`, August 2026) adding a `data_size` field to the cheat struct. It has not been merged upstream.

VirtuaNES has `NES/Cheat.h` from upstream; TemperPCE has no cheat support beyond the shared menu plumbing.

### Defects in the shared cheat loader

See [Developer Gotchas](developer-gotchas.md#3dscheat-buffer-overflow) — `cheat3dsAddCheatToMenu()` copies up to 99 bytes into a 50-byte field.
