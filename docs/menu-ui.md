# Menu and UI System

[← Back to index](README.md)

## Split-screen model — and the swap

By default the game occupies the top screen and the menu the bottom. R-YaTian's **screen swap** (`settings3DS.GameScreen`) exchanges them, which is why nothing in the UI hardcodes a screen:

```c
typedef struct {                                   // 3dsinterface.h:401
    gfxScreen_t GameScreen   = GFX_TOP;
    gfxScreen_t SecondScreen = GFX_BOTTOM;
    int GameScreenWidth      = SCREEN_TOP_WIDTH;    // 400
    int SecondScreenWidth    = SCREEN_BOTTOM_WIDTH; // 320
} ScreenSettings;
```

Every UI routine clips against `screenSettings.SecondScreenWidth`, so the menu reflows between 320 px and 400 px. `ui3dsUpdateScreenSettings()` ([`3dsui.cpp:122`](../src/3ds/3dsui.cpp#L122)) applies a change and `swapScreenTransition()` ([`3dsmain.cpp:117`](../src/3ds/3dsmain.cpp#L117)) animates it.

When the game is on the bottom screen the 3D-slider check is skipped entirely and `gfxSet3D(false)` is forced.

The menu is **software-rendered** into the second screen's framebuffer; the game screen simultaneously shows the emulator's last frame or the core's splash PNG from romfs.

## Menu framework (`3dsmenu`)

A flat array of `SMenuItem` per tab, terminated by a sentinel. Types ([`3dsmenu.h:4-12`](../src/3ds/3dsmenu.h#L4)):

| Constant | Value | Use |
|---|---|---|
| `MENUITEM_DISABLED` | −1 | spacer or greyed text |
| `MENUITEM_HEADER1` / `HEADER2` | 0 / 1 | section headings |
| `MENUITEM_ACTION` | 2 | selectable row |
| `MENUITEM_CHECKBOX` | 3 | boolean |
| `MENUITEM_GAUGE` | 4 | bounded integer (min, max) |
| `MENUITEM_PICKER` / `PICKER2` | 5 / 6 | opens a sub-dialog of `ACTION` rows |
| `MENUITEM_LASTITEM` | 9999 | terminator |

Construction is by macro, which keeps the definitions readable in the core files:

```c
MENU_MAKE_HEADER1  (getText("音频"))
MENU_MAKE_CHECKBOX (20000, getText("  低通滤波"), 0)
MENU_MAKE_GAUGE    (14000, getText("  音量扩增"), 0, 8, 4)
MENU_MAKE_PICKER   (11000, getText("  屏幕比例"), getText("…"), optionsForStretch, DIALOG_TYPE_INFO)
MENU_MAKE_LASTITEM ()
```

`MENU_MAKE_PICKER` computes its option count with `sizeof(pickerOptions)/sizeof(SMenuItem)` — **the options array must be a real array in scope, never a pointer**, or the count silently becomes wrong.

### IDs are the dispatch mechanism

Every interactive row carries an integer ID, routed back to the core through `impl3dsOnMenuSelected(ID)` and `impl3dsOnMenuSelectedChanged(ID, value)`. The numbering is by convention, not enforced:

| Range | Meaning |
|---|---|
| 10000–12999 | emulation options (frameskip, framerate, region, auto-savestate) |
| 13000–13599 | controls (button maps, turbo speeds, controller type) |
| 14000 | volume gauge |
| 15000–15001 | screen swap, hide bottom text |
| 18000 | font |
| 20000+ | core-specific audio options |
| 21000 | TemperPCE BIOS picker |
| 23000/24000/25000 | theme / language / linear filter |
| **50000 + n** | cheat *n*'s checkbox ([`3dscheat.cpp:57`](../src/3ds/3dscheat.cpp#L57)) |
| 50002 | "apply volume to all games" |

Note the collision hazard: cheat IDs start at 50000 and 50002 is a settings checkbox — cheat index 2 and the volume-global flag share an ID.

### Tabs

Built by `menu3dsAddTab(title, items)`. Two configurations:

* **No ROM loaded** ([`3dsmain.cpp:346`](../src/3ds/3dsmain.cpp#L346)): `选项` (Options) and `选择 ROM` (Select ROM).
* **In game** ([`:469`](../src/3ds/3dsmain.cpp#L469)): `模拟器` (Emulator), `设置` (Settings), plus the core's `optionMenu`, `controlsMenu` and `cheatMenu`.

Unlike snes9x_3ds there is **no dirty-tab tracking** — tabs are rebuilt on entry.

## Software rasteriser (`3dsui`)

Framebuffer addressing is column-major and vertically flipped, matching the 3DS's native layout ([`3dsui.cpp:321`](../src/3ds/3dsui.cpp#L321)):

```c
offset = (x * 240) + (239 - y)
```

Everything is RGB565. The module provides:

* **Viewport stack** — `ui3dsSetViewport`, `ui3dsPushViewport`, `ui3dsPopViewport` ([`:193`–`:231`](../src/3ds/3dsui.cpp#L193)), clamped to the current second-screen width and 240 px height. All drawing clips against it.
* **Translation** — `ui3dsSetTranslate(tx, ty)` for slide animations.
* **Alpha blending** — `ui3dsApplyAlphaToColor`, `ui3dsOverlayBlendColor`, `ui3dsApplyAlphaToColour565`, with per-pixel blending done inline in the glyph and rect routines.
* **Rectangles** — `ui3dsDrawRect` in opaque and alpha variants, both walking columns directly.
* **Text** — `ui3dsDrawStringOnly`, `ui3dsDrawStringWithWrapping`, `ui3dsDrawStringWithNoWrapping`, `ui3dsGetStringWidth`, with horizontal alignment (`HALIGN_LEFT/CENTER/RIGHT`).

### Fonts

Three baked bitmap fonts in `3dsfont.cpp` (246 KB), 13 px tall, selected by `settings3DS.Font` ([`3dsui.cpp:52`](../src/3ds/3dsui.cpp#L52)):

```c
uint8 *fontWidthArray[]  = { fontTempestaWidth,  fontRondaWidth,  fontArialWidth };
uint8 *fontBitmapArray[] = { fontTempestaBitmap, fontRondaBitmap, fontArialBitmap };
```

Each is a 256-entry width table plus an antialiased alpha bitmap — `ui3dsDrawChar()` ([`:351`](../src/3ds/3dsui.cpp#L351)) blends the glyph's alpha against the existing pixel, so text is properly antialiased rather than 1-bit.

**The font setting applies to ASCII only** — the menu says so explicitly (*"字体(仅适用于ASCII字符)"*). Chinese glyphs come from a separate path.

### Chinese text rendering

Because the UI is authored in Chinese ([i18n](i18n.md)), the rasteriser needs CJK glyphs, which the three ASCII fonts do not have.

* **`gbk.bin`** — a 2 MB GBK glyph table loaded from `sdmc:/emus3ds/gbk.bin` into `fontGBK`. It is **not** shipped in romfs; a missing file degrades gracefully.
* **`3dsutf8togbk.cpp`** (201 KB) — a generated UTF-8 → GBK conversion table, since the source literals are UTF-8 but the glyph table is indexed by GBK code point.
* **`ui3dsDrawGBK()`** ([`3dsui.cpp:391`](../src/3ds/3dsui.cpp#L391)) — draws one 12 px-wide double-byte glyph. If `fontGBK` is null or the code point falls outside `[gbkRowStart..gbkRowEnd] × [gbkColStart..gbkColEnd]`, it **falls back to drawing `?`**.

  ```c
  if (fontGBK == NULL || r < gbkRowStart || … ) {
      ui3dsDrawChar(frameBuffer, x, y, color565, '?');
      return;
  }
  ```

  So a Chinese UI without `gbk.bin` on the SD card renders as rows of question marks — a symptom worth recognising.

* **`pinyin/pinyin.txt`** (175 KB, generated by `pinyin.py`) drives first-letter mapping so Chinese filenames sort in pinyin order in the ROM browser, and jump-to-letter works.

## Themes (`3dsthemes`)

`Theme3ds Themes[]` ([`3dsthemes.cpp:3`](../src/3ds/3dsthemes.cpp#L3)) — a table of ~20 named colours per theme:

```c
menuTopBarColor, selectedTabTextColor, tabTextColor, selectedTabIndicatorColor,
menuBottomBarColor, menuBottomBarTextColor, menuBackColor, selectedItemBackColor, …
```

Two themes ship: **Original** (index 0) and **Dark mode** (index 1) — the config clamp is `0..1`. Applied by `ui3dsSetTheme(themeIndex)` ([`3dsui.cpp:156`](../src/3ds/3dsui.cpp#L156)). snes9x_3ds's third RetroArch-style theme has no counterpart here.

## Bottom-screen hint text

While emulating, a help line is drawn once at the top of `emulatorLoop()` ([`3dsmain.cpp:934`](../src/3ds/3dsmain.cpp#L934)) — and it is assembled from three separate translatable fragments so it can adapt:

```c
std::string helpText = screenSettings.GameScreen == GFX_BOTTOM
                     ? getText("点触下屏幕") : getText("点触屏幕");   // "touch the bottom screen" / "touch the screen"
if (!aptIsHomeAllowed())
    helpText += getText("或按下Home键");                             // "or press HOME"
helpText += getText("呼出菜单");                                     // "to open the menu"
```

The HOME clause appears only when `aptIsHomeAllowed()` is false — which PicoDrive forces after the SVC hack ([PicoDrive Core](core-picodrive.md#the-svc-hack-and-dynarec)), so on that core HOME becomes a menu key rather than an exit.

Note the local `#define getText getTextFromMap` / `#undef getText` bracket around this block — see [i18n](i18n.md#the-two-function-trick).

`settings3DS.HideUnnecessaryBottomScrText` suppresses this line together with the FPS counter.

## What is absent

No thumbnails or boxart, no save-state preview images, no notifications/toasts, no animated parallax splash, no dialogs beyond the picker, no battery widget, no per-directory scroll memory, no file context menu. The second screen shows menu text and nothing else.
