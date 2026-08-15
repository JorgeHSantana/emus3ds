# Audio and Timing

[← Back to index](README.md)

## Audio pipeline (`3dssound.cpp`)

### Output backend: CSND

Audio goes out through **CSND**, not NDSP. Two hardware channels are started as independently looping buffers and hard-panned:

```c
#define LEFT_CHANNEL        10
#define RIGHT_CHANNEL       11
#define SAMPLEBUFFER_SIZE   44100          // exactly one second per channel

snd3dsPlaySound(LEFT_CHANNEL,  SOUND_REPEAT | SOUND_FORMAT_16BIT, rate, 1.0f, -1.0f, leftBuffer,  …);
snd3dsPlaySound(RIGHT_CHANNEL, SOUND_REPEAT | SOUND_FORMAT_16BIT, rate, 1.0f, +1.0f, rightBuffer, …);
```

One `linearAlloc` of `SAMPLEBUFFER_SIZE * 2 * 2` bytes is split into `leftBuffer` and `rightBuffer` ([`3dssound.cpp:348`](../src/3ds/3dssound.cpp#L348)). Each is a **one-second circular buffer** that CSND loops over forever; the mixer overwrites the region just ahead of the play head. Nothing is ever queued or stopped in normal operation.

`snd3dsPlaySound()` ([`:200`](../src/3ds/3dssound.cpp#L200)) is a hand-copied and modified version of libctru's `csndPlaySound`, needed because the stock version cannot start two channels sharing one timer configuration coherently.

### Where the play head is — the central hack

CSND cannot report its current sample position. The project derives it from the system tick counter:

```c
u64 snd3dsGetSamplePosition() {                                  // :70
    u64 delta = svcGetSystemTick() - snd3DS.startTick;
    return delta * snd3dsSampleRate / csndTicksPerSecond;
}
```

`csndTicksPerSecond` is **recalibrated from the actual CSND timer divisor** when playback starts ([`:229`](../src/3ds/3dssound.cpp#L229)):

```c
u32 timer = CSND_TIMER(sampleRate);
csndTicksPerSecond = (uint64)timer * 4 * sampleRate;
```

The source comment is explicit that this matters: *"computing it this way may cause skews in sound generation over time, so the `csndTicksPerSecond` has to be correct to minimize skewing."* Any change to sample rate or timer setup must keep these two in agreement or audio will drift against video over minutes of play.

### Threading

* One mixing thread, `svcCreateThread(..., priority 0x18, core 1)` — the syscore, unlocked by `APT_SetAppCpuTimeLimit(30)` ([`:405`](../src/3ds/3dssound.cpp#L405)). (snes9x_3ds uses 45; this project claims less CPU for the system core.)
* **The thread is created only when `emulator.isReal3DS`.** Under Citra/Azahar nothing pumps audio unless something calls `snd3dsMixSamples()` directly.
* Stack is a fixed 16 KB array inside `SSND3DS` (`mixingThreadStack[0x4000]`), not heap.

### The mixing loop

`snd3dsMixSamples()` ([`:88`](../src/3ds/3dssound.cpp#L88)) runs flat-out in a `while (!terminateMixingThread)` loop — there is no event, no wait object, no callback:

1. If playing and not silenced, `impl3dsGenerateSoundSamples(snd3dsSamplesPerLoop)` — the core produces one loop's worth.
2. **Position arbitration.** Compare `upToSamplePosition` against the derived play position and compute `blocksAhead`:
   * `blocksAhead < snd3dsMinLoopBuffer` → about to underrun; snap the write cursor forward to the next block boundary plus the minimum lead.
   * `blocksAhead < snd3dsMaxLoopBuffer` → healthy; continue where the previous block ended.
   * otherwise → too far ahead; `svcSleepThread(100000)` (0.1 ms) and retry. This is the loop's only throttle and, per the comment, is there to save battery.
3. `impl3dsOutputSoundSamples(n, &leftBuffer[p], &rightBuffer[p])` where `p = generateAtSamplePosition % snd3dsSampleRate` — the modulo is what makes the buffer circular. If the core produced nothing, zeros are written instead.
4. Every 8th block (`MIN_FORWARD_BLOCKS`), `CSND_FlushDataCache()` over the whole 176 KB allocation.

`snd3DS.generateSilence` is the mute flag used while paused; `snd3dsStopPlaying()`/`snd3dsStartPlaying()` bracket suspend/resume via the APT hooks.

There is **no fence** equivalent to snes9x_3ds's `snd3dsDrainMixing()`. Cross-thread safety between the mixing thread and ROM loading / state loading / reset relies on `generateSilence` and on `snd3dsStopPlaying()`, not on a lock. Treat any new teardown path as potentially racy.

### Sample rate negotiation

The core calls `snd3dsSetSampleRate()` from inside `impl3dsInitializeCore()` — and it **cannot be called later** ([`3dssound.h:64`](../src/3ds/3dssound.h#L64)), because `snd3dsInitialize()` sizes and starts everything from it.

```c
void snd3dsSetSampleRate(bool isStereo, int idealSampleRate, int loopsPerSecond,
                         bool spawnMixingThread, int minLoopBuffer = 1, int maxLoopBuffer = 2);
```

`idealSampleRate` is clamped to 44100. The two helpers `snd3dsComputeSampleRate()` and `snd3dsComputeSamplesPerLoop()` round the rate so that an exact whole number of samples fits in each frame — this is what keeps the tick-derived position honest.

Per core:

| Core | Call | Notes |
|---|---|---|
| TemperPCE | `snd3dsSetSampleRate(true, 44100, 60, true)` ([`:394`](../src/cores/temperpce/3ds/3dsimpl.cpp#L394)) | fixed |
| PicoDrive | [`:667`](../src/cores/picodrive/3ds/3dsimpl.cpp#L667) | 30 kHz on Old 3DS, 44.1 kHz on New 3DS (`APT_CheckNew3DS`), recomputed per ROM region |
| VirtuaNES | [`:524`](../src/cores/virtuanes/3ds/3dsimpl.cpp#L524) | — |

PicoDrive re-derives the rate on region change and calls `PsndRerate()`; see [PicoDrive Core](core-picodrive.md).

## Frame pacing

All of it lives inline in `emulatorLoop()` ([`3dsmain.cpp:994-1049`](../src/3ds/3dsmain.cpp#L994)) — there is no `paceFrame()` function and no LCD retuning.

A running skew accumulator compares ideal against actual:

```c
emuFrameTotalActualTicks   += svcGetSystemTick() - startFrameTick;
emuFrameTotalAccurateTicks += ticksPerFrame;
long skew = emuFrameTotalAccurateTicks - emuFrameTotalActualTicks;
```

* **`skew < 0` (running slow)** — if worse than 10 % of a frame *and* `emuFramesSkipped < settings3DS.MaxFrameSkips`, set `skipDrawingFrame = true` for the next frame. Emulation still runs; only drawing is skipped. When the skip budget is exhausted, accept the slowdown and reset the accumulator window.
* **`skew >= 0` (running fast)** — convert the skew to milliseconds and `svcSleepThread()` it, then zero the accumulators.

`settings3DS.TicksPerFrame` comes from `impl3dsGetROMFrameRate()` (50 or 60) via `TICKS_PER_SEC / rate`, overridable per game by `settings3DS.ForceFrameRate`. Fast-forward swaps in `TICKS_PER_FRAME_FASTFORWARD`, gated on the `ButtonHotkeyDisableFramelimit` chord.

### `waitBehavior` — the audio override

`emulator.waitBehavior` lets a core shorten or cancel the sleep when its audio queue is starving:

| Value | Effect on the computed sleep |
|---|---|
| `FPS_WAIT_FULL` | sleep the full skew (default) |
| `FPS_WAIT_HALF` | halve it |
| `FPS_WAIT_NONE` | force 1 ms — effectively don't wait |

```c
// picodrive/3ds/3dsimpl.cpp:982 — DAC queue about to run dry
emulator.waitBehavior = FPS_WAIT_FULL;
if (dacQueueGetLength(&dacQueue) <= soundSamplesPerGeneration * 2)
    emulator.waitBehavior = FPS_WAIT_NONE;
```

TemperPCE does the same against the CDDA ring when `config.cd_loaded` ([`:922`](../src/cores/temperpce/3ds/3dsimpl.cpp#L922)).

**The flag is reset to `FPS_WAIT_FULL` by the pacer every frame it is consumed**, so a core must re-assert it each frame — assigning it once at init does nothing.

### What is absent

Compared with snes9x_3ds, three timing mechanisms simply do not exist here:

* **No LCD refresh retuning.** The panel runs at its stock 59.831 Hz; the sleep-based pacer absorbs the difference against 60.0 / 50.0 Hz, so a duplicated or dropped frame is expected periodically.
* **No VBlank-sync option.** There is no `FrameSync` setting; sleeping is the only mode.
* **No audio-buffer-size setting.** The one-second ring with `minLoopBuffer`/`maxLoopBuffer` block lead is fixed at compile time per core.

## Profiling

`3dsopt` provides 100 named timing buckets via `t3dsStartTiming(id, "name")` / `t3dsEndTiming(id)`. Buckets in use include 1 `RunOneFrame`, 10 `EmulateFrame`, 11 `FlushDataCache`, 12 `DisplayTransfer`, 41 `Mix-Timing`, 42 `Mix-ApplyMstVol`, 43 `Mix-Flush`, 44 `Mix`. There is no in-game hotkey to display them — inspecting the numbers means adding your own output.
