
#define _3DSSOUND_CPP_
#include <stdio.h>

#include "3ds.h"
#include "3dsgpu.h"
#include "3dssound.h"
#include "3dssoundsync.h"
#include "3dsopt.h"
#include "3dsimpl.h"
#include "3dsinterface.h"
#include <string.h>

#define LEFT_CHANNEL        10
#define RIGHT_CHANNEL       11


SSND3DS snd3DS;

int debugSoundCounter = 0;

int csndTicksPerSecond = 267951600LL;           // use this for 44100 Khz
int snd3dsSampleRate = 44100;
int snd3dsSamplesPerLoop = 735;
bool snd3dsIsStereo = true;
bool snd3dsSpawnMixingThread = true;
int snd3dsMinLoopBuffer = 1;
int snd3dsMaxLoopBuffer = 2;


// Samples per channel: one second of ring at the maximum sample rate.
#define SAMPLEBUFFER_SIZE 44100

// Total bytes of the single allocation backing both channels:
// SAMPLEBUFFER_SIZE samples x 2 channels x 2 bytes per 16-bit sample.
// Named so the byte count is stated once instead of being respelled at
// each use - one of those spellings was wrapped in sizeof() and silently
// became 4.
#define SOUND_BUFFER_BYTES (SAMPLEBUFFER_SIZE * 2 * 2)


//---------------------------------------------------------
// Computes the truncated number of samples per loop by
// dividing the the ideal sample rate by the total
// number of loops to be executed per second.
//
// Usually loopsPerSecond is the frame rate. If you want
// to generate samples twice per frame, then this value
// will be the frame rate x 2.
//---------------------------------------------------------
int snd3dsComputeSamplesPerLoop(int idealSampleRate, int loopsPerSecond)
{
    return idealSampleRate / loopsPerSecond;
}


//---------------------------------------------------------
// Computes the final sample rate by taking the
// samples generate per loop multiplying by the
// number of loops in a second.
//---------------------------------------------------------
int snd3dsComputeSampleRate(int idealSampleRate, int loopsPerSecond)
{
	return (idealSampleRate / loopsPerSecond) * loopsPerSecond;
}

//---------------------------------------------------------
// Gets the current playing sample position.
//
// The problem is that the existing CSND library
// is unable to provide the actual playing sample
// position from the hardware. So we have to compute
// this manually.
//
// But computing it this way may cause skews in sound
// generation over time, so the csndTicksPerSecond
// has to be correct to minimize skewing.
//---------------------------------------------------------
u64 snd3dsGetSamplePosition() {
	u64 delta = (svcGetSystemTick() - snd3DS.startTick);
	u64 samplePosition = delta * snd3dsSampleRate / csndTicksPerSecond;

    snd3DS.samplePosition = samplePosition;
	return samplePosition;
}

int blockCount = 0;


//---------------------------------------------------------
// Mix the samples.
//
// This is usually called from within 3dssound.cpp.
// It should only be called externall from other
// files when running in Citra.
//---------------------------------------------------------
void snd3dsMixSamples()
{
    #define MIN_FORWARD_BLOCKS          8
    #define MAX_FORWARD_BLOCKS          16

    t3dsStartTiming(44, "Mix");
    bool generateSound = false;
    if (snd3DS.isPlaying && !snd3DS.generateSilence)
    {
        impl3dsGenerateSoundSamples(snd3dsSamplesPerLoop);
        generateSound = true;
    }
    t3dsEndTiming(44);

    t3dsStartTiming(41, "Mix-Timing");
    int64_t generateAtSamplePosition = 0;

    // Bounded: the Wait branch sleeps 0.1 ms per turn, so this can only
    // spin while we are genuinely ahead of schedule. The cap is a backstop
    // in case the tick-derived play position stops advancing at all -
    // previously this loop had no exit under those conditions and could
    // hang the mixing thread permanently (issue #12).
    const int SYNC_MAX_WAITS = 64;   // ~6.4 ms, far longer than one block

    for (int waits = 0; ; waits++)
    {
        SoundSyncDecision d = soundSyncDecide(
            (int64_t)snd3dsGetSamplePosition(),
            (int64_t)snd3DS.upToSamplePosition,
            snd3dsSamplesPerLoop,
            snd3dsMinLoopBuffer,
            snd3dsMaxLoopBuffer);

        if (d.action != SoundSyncAction::Wait)
        {
            generateAtSamplePosition = d.generateAtSamplePosition;
            break;
        }

        if (waits >= SYNC_MAX_WAITS || snd3DS.terminateMixingThread)
        {
            // Give up waiting for the lead to drain and write where we
            // left off. Also the only way a shutdown request can reach
            // this loop - terminateMixingThread is otherwise tested only
            // by the caller.
            generateAtSamplePosition = (int64_t)snd3DS.upToSamplePosition;
            break;
        }

        // We are too far ahead of the play head. Sleep 0.1 ms rather than
        // busy-wait; it also saves some battery.
        svcSleepThread(100000);
    }

    snd3DS.startSamplePosition = generateAtSamplePosition;
    snd3DS.upToSamplePosition = generateAtSamplePosition + snd3dsSamplesPerLoop;
    t3dsEndTiming(41);

    t3dsStartTiming(42, "Mix-ApplyMstVol");
    int p = generateAtSamplePosition % snd3dsSampleRate;

    if (snd3DS.audioType == AUDIO_TYPE_CSND)
    {
        if (generateSound)
        {
            impl3dsOutputSoundSamples(snd3dsSamplesPerLoop, &snd3DS.leftBuffer[p], &snd3DS.rightBuffer[p]);
        }
        else
        {
            for (int i = 0; i < snd3dsSamplesPerLoop; i++)
            {
                snd3DS.leftBuffer[p + i] = 0;
                snd3DS.rightBuffer[p + i] = 0;
            }
        }
    }
    t3dsEndTiming(42);

    // Now that we have the samples, we have to copy it back into our buffers
    // for the 3DS to playback
    //
    t3dsStartTiming(43, "Mix-Flush");
    blockCount++;
    if (blockCount % MIN_FORWARD_BLOCKS == 0)
        CSND_FlushDataCache(snd3DS.fullBuffers, SOUND_BUFFER_BYTES);
    t3dsEndTiming(43);
}


//---------------------------------------------------------
// This function is the entry point to the sound mixing
// thread.
//---------------------------------------------------------
void snd3dsMixingThread(void *p)
{
    snd3DS.upToSamplePosition = snd3dsGetSamplePosition();
    snd3DS.startSamplePosition = snd3DS.upToSamplePosition;
    //svcExitThread();
    //return;

    while (!snd3DS.terminateMixingThread)
    {
        if (!emulator.isReal3DS)
            svcSleepThread(1000000 * 1);

        snd3dsMixSamples();
    }
    snd3DS.terminateMixingThread = -1;
    svcExitThread();
}


//---------------------------------------------------------
// Triggers the CSND to play the sound from the
// buffers.
//---------------------------------------------------------
void snd3dsPlaySound(int chn, u32 flags, u32 sampleRate, float vol, float pan, void* data0, void* data1, u32 size)
{
	u32 paddr0 = 0, paddr1 = 0;

	int encoding = (flags >> 12) & 3;
	int loopMode = (flags >> 10) & 3;

	if (!loopMode) flags |= SOUND_ONE_SHOT;

	if (encoding != CSND_ENCODING_PSG)
	{
		if (data0) paddr0 = osConvertVirtToPhys(data0);
		if (data1) paddr1 = osConvertVirtToPhys(data1);

		if (data0 && encoding == CSND_ENCODING_ADPCM)
		{
			int adpcmSample = ((s16*)data0)[-2];
			int adpcmIndex = ((u8*)data0)[-2];
			CSND_SetAdpcmState(chn, 0, adpcmSample, adpcmIndex);
		}
	}

	u32 timer = CSND_TIMER(sampleRate);
	if (timer < 0x0042) timer = 0x0042;
	else if (timer > 0xFFFF) timer = 0xFFFF;
	flags &= ~0xFFFF001F;
	flags |= SOUND_ENABLE | SOUND_CHANNEL(chn) | (timer << 16);

    // compute the ticks per second.
    csndTicksPerSecond = (uint64)timer * 4 * sampleRate;

	u32 volumes = CSND_VOL(vol, pan);
	CSND_SetChnRegs(flags, paddr0, paddr1, size, volumes, volumes);

	if (loopMode == CSND_LOOPMODE_NORMAL && paddr1 > paddr0)
	{
		// Now that the first block is playing, configure the size of the subsequent blocks
		size -= paddr1 - paddr0;
		CSND_SetBlock(chn, 1, paddr1, size);
	}
    CSND_SetPlayState(chn, 1);
}


//---------------------------------------------------------
// Start playing the samples.
//---------------------------------------------------------
void snd3dsStartPlaying()
{
    if (!snd3DS.isPlaying)
    {
        // CSND
        // Fix: Copied libctru's csndPlaySound and modified it so that it will
        // not play immediately upon calling. This seems to solve the left
        // channel louder than right channel problem.
        //
        if (snd3dsIsStereo)
        {
            snd3dsPlaySound(LEFT_CHANNEL, SOUND_REPEAT | SOUND_FORMAT_16BIT, snd3dsSampleRate, 1.0f, -1.0f, (u32*)snd3DS.leftBuffer, (u32*)snd3DS.leftBuffer, snd3dsSampleRate * 2);
            snd3dsPlaySound(RIGHT_CHANNEL, SOUND_REPEAT | SOUND_FORMAT_16BIT, snd3dsSampleRate, 1.0f, 1.0f, (u32*)snd3DS.rightBuffer, (u32*)snd3DS.rightBuffer, snd3dsSampleRate * 2);
        }
        else
        {
            snd3dsPlaySound(LEFT_CHANNEL, SOUND_REPEAT | SOUND_FORMAT_16BIT, snd3dsSampleRate, 1.0f, 0, (u32*)snd3DS.leftBuffer, (u32*)snd3DS.leftBuffer, snd3dsSampleRate * 2);
        }

        // Flush CSND command buffers
        csndExecCmds(true);
        snd3DS.startTick = svcGetSystemTick();
        snd3DS.upToSamplePosition = 0;
        snd3DS.isPlaying = true;
        snd3DS.generateSilence = false;
    }
}


//---------------------------------------------------------
// Stop playing the samples.
//---------------------------------------------------------
void snd3dsStopPlaying()
{
    if (snd3DS.isPlaying)
    {
        CSND_SetPlayState(LEFT_CHANNEL, 0);
        CSND_SetPlayState(RIGHT_CHANNEL, 0);

        // Flush CSND command buffers
        csndExecCmds(true);
        snd3DS.isPlaying = false;
    }
}


//---------------------------------------------------------
// Set the sampling rate.
//
// This function should be called by the
// impl3dsInitializeCore function. It CANNOT be called
// after the snd3dsInitialize function is called.
//---------------------------------------------------------
void snd3dsSetSampleRate(
    bool isStereo,
    int idealSampleRate,
    int loopsPerSecond,
    bool spawnMixingThread,
    int minLoopBuffer,
    int maxLoopBuffer)
{
    snd3dsIsStereo = isStereo;
    if (idealSampleRate > 44100)
        idealSampleRate = 44100;
    snd3dsSampleRate = snd3dsComputeSampleRate(idealSampleRate, loopsPerSecond);
    snd3dsSamplesPerLoop = snd3dsComputeSamplesPerLoop(idealSampleRate, loopsPerSecond);
    snd3dsSpawnMixingThread = spawnMixingThread;
    snd3dsMinLoopBuffer = minLoopBuffer;
    snd3dsMaxLoopBuffer = maxLoopBuffer;
}


//---------------------------------------------------------
// Initialize the CSND library.
//---------------------------------------------------------
bool snd3dsInitialize()
{
    snd3DS.isPlaying = false;
    snd3DS.audioType = AUDIO_TYPE_NONE;
    Result ret = 0;
    ret = csndInit();

#ifndef EMU_RELEASE
    printf ("Trying to initialize CSND, ret = %x\n", ret);
#endif

	if (!R_FAILED(ret))
    {
        snd3DS.audioType = AUDIO_TYPE_CSND;
#ifndef EMU_RELEASE
        printf ("CSND Initialized\n");
#endif
    }
    else
    {
        printf ("Unable to initialize 3DS CSND service\n");
        return false;
    }

    // Initialize the sound buffers
    //
    // Check before use: the three lines below all dereference this, so the
    // guard has to come first - it used to sit after them and could never
    // have fired.
    snd3DS.fullBuffers = (short *)linearAlloc(SOUND_BUFFER_BYTES);

    if (!snd3DS.fullBuffers)
    {
        printf ("Unable to allocate sound buffers\n");
        snd3dsFinalize();
        return false;
    }

	snd3DS.leftBuffer = &snd3DS.fullBuffers[0];
	snd3DS.rightBuffer = &snd3DS.fullBuffers[SAMPLEBUFFER_SIZE];

    // A byte count, not sizeof() of the expression - sizeof(SAMPLEBUFFER_SIZE
    // * 2 * 2) is the size of an int, so this used to clear 4 bytes out of
    // 176400 and left the rest of the ring holding whatever linearAlloc
    // returned. CSND plays the buffer immediately, so that was audible.
    memset(snd3DS.fullBuffers, 0, SOUND_BUFFER_BYTES);

#ifndef EMU_RELEASE
    printf ("snd3dsInit - Allocate L/R buffers\n");
#endif

    snd3dsStartPlaying();
#ifndef EMU_RELEASE
    printf ("snd3dsInit - Start playing CSND buffers\n");
#endif

    // SNES DSP thread
    snd3DS.terminateMixingThread = false;

    if (emulator.isReal3DS)
    {
        APT_SetAppCpuTimeLimit(30); // enables syscore usage

        snd3DS.mixingThreadHandle = 0;

        if (snd3dsSpawnMixingThread)
        {
#ifndef EMU_RELEASE
            printf ("snd3dsInit - DSP Stack: %x\n", snd3DS.mixingThreadStack);
            printf ("snd3dsInit - DSP ThreadFunc: %x\n", &snd3dsMixingThread);
#endif
            ret = svcCreateThread(&snd3DS.mixingThreadHandle, snd3dsMixingThread, 0,
                (u32*)(snd3DS.mixingThreadStack+0x4000), 0x18, 1);
            if (ret)
            {
                printf("Unable to start DSP thread: %x\n", ret);
                snd3dsFinalize();
                DEBUG_WAIT_L_KEY
                return false;
            }
#ifndef EMU_RELEASE
            printf ("snd3dsInit - Create DSP thread %x\n", snd3DS.mixingThreadHandle);
#endif
        }
    }

#ifndef EMU_RELEASE
    printf ("snd3DSInit complete\n");
#endif

	return true;
}


//---------------------------------------------------------
// Finalize the CSND library.
//---------------------------------------------------------
void snd3dsFinalize()
{
    snd3DS.terminateMixingThread = true;

    if (snd3DS.mixingThreadHandle)
    {
        // Wait (at most 1 second) for the sound thread to finish,
#ifndef EMU_RELEASE
        printf ("Join mixingThreadHandle\n");
#endif
        svcWaitSynchronization(snd3DS.mixingThreadHandle, 1000 * 1000000);
        svcCloseHandle(snd3DS.mixingThreadHandle);
    }

    if (snd3DS.fullBuffers) linearFree(snd3DS.fullBuffers);

    if (snd3DS.audioType == AUDIO_TYPE_CSND)
    {
        snd3dsStopPlaying();
        csndExit();
    }
}
