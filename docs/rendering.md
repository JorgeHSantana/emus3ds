# Rendering Pipeline

[← Back to index](README.md)

Unlike snes9x_3ds, which has exactly one rendering strategy, this project runs **two** — and which one you get depends on the core. Both terminate in the same place: a texture drawn to the screen by `3dsgpu`.

```
VirtuaNES / PicoDrive              TemperPCE
─────────────────────              ─────────
core writes pixels into            core emits GPU geometry into
linear software buffer             vertex lists
       │                                  │
video3dsCopySoftwareBufferToTexture   gpu3dsSetRenderTargetToTexture
  (GX_DisplayTransfer, GPU swizzles)      + gpu3dsDrawVertexes()
       │                                  │
       └──────────► videoScreenTexture[i] ◄┘
                            │
              gpu3dsDrawTexture… → top screen
```

## `3dsvideo` — the shared plumbing

[`src/3ds/3dsvideo.cpp`](../src/3ds/3dsvideo.cpp) owns two double-buffered screen textures and, for the software path, two matching linear buffers.

```c
bool video3dsInitializeSoftwareRendering(int width, int height, GX_TRANSFER_FORMAT fmt);
bool video3dsInitializeHardwareRendering(int width, int height);
void *video3dsGetCurrentSoftwareBuffer();   // core renders into this
void video3dsCopySoftwareBufferToTexture(); // upload
void video3dsTransferFrameBufferToScreenAndSwap();
```

Both software cores initialise identically:

```c
video3dsInitializeSoftwareRendering(512, 256, GX_TRANSFER_FMT_RGB565)
// virtuanes/3ds/3dsimpl.cpp:407, picodrive/3ds/3dsimpl.cpp:474
```

512×256 is the PICA-friendly power-of-two envelope; the console's real resolution (256×240 NES, 320×224 Mega Drive) occupies a corner of it. Supported buffer formats are `RGBA8`, `RGB565` and `RGB5A1` only.

The upload ([`3dsvideo.cpp:194`](../src/3ds/3dsvideo.cpp#L194)) is a cache flush followed by a single `GX_DisplayTransfer` with `GX_TRANSFER_OUT_TILED(1) | GX_TRANSFER_FLIP_VERT(1)` — **the GPU does the Morton swizzle and the vertical flip**, so the CPU never touches tiled memory.

Double buffering is by `videoBufferIndex`, flipped per frame, with `video3dsGetPreviousScreenTexture()` available so the previous frame can still be displayed while the current one is being produced. This is what makes the `skipDrawingPreviousFrame` dance in the cores work.

## The software path (VirtuaNES, PicoDrive)

The core is handed a raw pointer and renders with its own CPU rasteriser:

```c
// virtuanes — the NES PPU writes RGB565 directly
nes->ppu->SetScreenRGBAPtr((WORD*) video3dsGetCurrentSoftwareBuffer(), linecolor);

// picodrive — notaz's ARM-assembly renderer, stride 1024 bytes = 512 px × 2 B
PicoDrawSetOutBuf(video3dsGetCurrentSoftwareBuffer(), 1024);
PicoFrame();
```

For PicoDrive this is deliberate: the upstream renderer (`pico/draw_arm.s`, `pico/draw2_arm.s`) is hand-written ARM assembly and already faster than anything a GPU port would buy back. The cost is that **no per-layer information survives** — the renderer composites planes A/B and sprites into one buffer. Anything that needs to know which plane a pixel came from (per-layer toggles, depth effects, stereoscopic 3D) would require modifying that assembly.

VirtuaNES's renderer is C, so the same constraint is far softer there.

## The hardware path (TemperPCE)

TemperPCE reproduces the PC-Engine VDC on the PICA200, in the same spirit as snes9x_3ds. Allocations at [`temperpce/3ds/3dsimpl.cpp:431`](../src/cores/temperpce/3ds/3dsimpl.cpp#L431):

| Resource | Size / format | Purpose |
|---|---|---|
| `emuTileCacheTexture` | 1024×1024 RGBA5551 (linear RAM) | decoded 8×8 tiles, CPU-written atlas |
| `emuMainScreenHWTarget` | 512×256 RGBA8 (VRAM) | render target |
| `emuMainScreenTarget[0..1]` | 512×256 RGBA8 (linear) | double-buffered readback targets |
| `emuDepthForScreens` | 512×256 (VRAM) | depth/stencil |

The tile cache ([`3dsimpl_tilecache.h`](../src/cores/temperpce/3ds/3dsimpl_tilecache.h)) hashes `(tileNumber, palette)` to a direct-mapped slot in the atlas, with the same **`pos ^ 1` alt-slot pairing** snes9x_3ds uses to survive a game rewriting tile bitmaps mid-frame. `cache3dsGetTexturePositionFast()` is an inline hot-path lookup; eviction clears the previous occupant's hash entry.

PicoDrive also ships `3dsimpl_tilecache.cpp`, inherited from the shared lineage, but its frame path does not use it.

## `3dsgpu` — the GPU wrapper

[`src/3ds/3dsgpu.cpp`](../src/3ds/3dsgpu.cpp) (32 KB) is a thin state-tracking layer over the libctru GPU API. Its core structures ([`3dsgpu.h`](../src/3ds/3dsgpu.h)):

* **`SGPUTexture`** — `Memory` (0 = linear, 1 = VRAM), `PixelFormat`, `Width`/`Height`, `PixelData`, plus a per-target `Projection[16]` and `TextureScale[4]`.
* **`SVertexList`** — double-buffered vertex buffers with an explicit `Flip`, `FirstIndex`/`Count` and the previous frame's `PrevList`/`PrevCount` retained so the GPU can still be reading frame N while the CPU writes N+1.
* **`SGPU3DS GPU3DS`** — frame/depth buffers, the two screen projections, `currentShader`, `currentAttributeBuffer`/`currentAttributeFormats`.

State helpers are direct and unbatched — `gpu3dsEnableDepthTest()`, `gpu3dsEnableStencilTest()`, `gpu3dsUseShader()`, `gpu3dsSetRenderTargetToTexture()`. **There is no packed render-state cache and no XOR diffing**; that optimisation is specific to snes9x_3ds v1.60 and was never brought here.

### `gpulib` — the legacy GPU shim

Every GPU call in this project goes through functions that libctru **deleted**. [`src/3ds/gpulib.h`](../src/3ds/gpulib.h) says so in its own header comment:

> *Deprecated GPU functions which should not be used in new code. These functions have been superseeded by direct GPU register writes, or external GPU libraries.*

It re-implements ~20 entry points — `GPU_SetFloatUniform`, `GPU_SetTexEnv`, `GPU_SetAlphaTest`, `GPU_SetAlphaBlending`, `GPU_SetDepthTestAndWriteMask`, `GPU_SetStencilTest`, `GPU_SetScissorTest`, `GPU_SetAttributeBuffers`, `GPU_DrawArray`, `GPU_DepthMap`, … — so the 2018 code compiles against a 2024 toolchain unchanged.

**Consequence worth internalising**: `-lcitro3d` is on the link line, but `src/3ds/` contains **zero `C3D_*` calls**. If you are porting code from snes9x_3ds (195 `C3D_*` call sites, custom patched citro3d), it will not drop in — the two projects are one full GPU-API generation apart.

## The 3D slider is a sharpness toggle, not stereo

There is **no stereoscopic rendering anywhere in this codebase**: no per-eye targets, no IOD, no second render pass.

What the slider does ([`3dsgpu.cpp:153`](../src/3ds/3dsgpu.cpp#L153)):

```c
void gpu3dsCheckSlider() {
    float sliderVal = *(float*)0x1FF81080;
    if (sliderVal != prevSliderVal) {
        gpu3dsSetParallaxBarrier(sliderVal >= 0.6);
        gfxScreenSwapBuffers(GFX_TOP, false);
    }
    prevSliderVal = sliderVal;
}

void gpu3dsSetParallaxBarrier(bool enable) {          // :141
    u32 reg_state = enable ? 0x00010001 : 0x0;
    GSPGPU_WriteHWRegs(0x202000, &reg_state, 4);
}
```

Both functions are annotated *"Taken from RetroArch"*. Pushing the slider past 0.6 enables the LCD's parallax barrier, changing the physical pixel arrangement of the top panel — a picture-quality trade, unrelated to depth. `settings3DS.Disable3DSlider` turns the whole check off, and it is skipped entirely when the game is on the bottom screen.

## Final composition

Each core's `3dsimpl_gpu.cpp` (2.7–2.8 KB in all three) draws the screen texture as a quad using the stretch mode from `settings3DS.ScreenStretch`/`StretchWidth`/`StretchHeight`/`CropPixels`, with `settings3DS.ScreenFilter` selecting nearest vs linear sampling (R-YaTian's linear-filter option, added September 2025). TemperPCE additionally draws black side borders for narrow PC-Engine modes ([`3dsimpl.cpp:825`](../src/cores/temperpce/3ds/3dsimpl.cpp#L825)).

The second screen is drawn entirely in software by `3dsui` — see [Menu and UI](menu-ui.md).
