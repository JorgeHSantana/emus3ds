#ifndef _3DSSOUNDSYNC_H_
#define _3DSSOUNDSYNC_H_

// Pure position arithmetic for the CSND mixing loop (issue #12), kept free
// of emulator and libctru types so the host test suite can exercise it.
//
// CSND cannot report its own play position, so snd3dsGetSamplePosition()
// derives it from the system tick counter. The mixer then has to decide,
// every pass, where in the one-second ring the next block of samples
// belongs relative to that derived play head.
//
// The decision has three outcomes, and getting the *signedness* right is
// what makes the first one reachable: when the play head has passed the
// write cursor (an underrun) the difference is negative, and computing it
// in unsigned arithmetic wraps it to ~2^64 instead - which reads as "far
// ahead of schedule" and makes the mixer wait forever for a lead that has
// already been lost.

#include <stdint.h>

enum class SoundSyncAction : uint8_t {
    Resync,   // underrun (or about to): snap the cursor forward to the play head
    Continue, // healthy lead: append where the previous block ended
    Wait,     // too far ahead: sleep briefly and re-evaluate
};

struct SoundSyncDecision {
    SoundSyncAction action;
    int64_t         generateAtSamplePosition;  // valid for Resync and Continue
    int64_t         blocksAhead;               // signed; negative means underrun
};

// nowSamplePosition   play head derived from the tick counter
// upToSamplePosition  end of the last block the mixer wrote
// samplesPerLoop      block size; must be > 0
// minLoopBuffer       blocks of lead below which we resync
// maxLoopBuffer       blocks of lead above which we wait
static inline SoundSyncDecision soundSyncDecide(
    int64_t nowSamplePosition,
    int64_t upToSamplePosition,
    int32_t samplesPerLoop,
    int32_t minLoopBuffer,
    int32_t maxLoopBuffer)
{
    SoundSyncDecision d;
    d.generateAtSamplePosition = 0;
    d.blocksAhead = 0;

    // Defensive: a zero or negative block size would divide by zero below.
    // Treat it as "resync at the play head" rather than trapping - the
    // mixer has no way to report an error from here.
    if (samplesPerLoop <= 0) {
        d.action = SoundSyncAction::Resync;
        d.generateAtSamplePosition = nowSamplePosition;
        return d;
    }

    // Signed throughout. This is the whole point: delta is negative when
    // the play head has overtaken the write cursor.
    const int64_t delta = upToSamplePosition - nowSamplePosition;

    // Truncating division rounds toward zero, so a partial block of debt
    // (delta in (-samplesPerLoop, 0)) would come out as 0 and read as a
    // small positive lead. Floor it so any debt at all is negative.
    int64_t blocksAhead = delta / samplesPerLoop;
    if (delta < 0 && (delta % samplesPerLoop) != 0) {
        blocksAhead -= 1;
    }
    d.blocksAhead = blocksAhead;

    if (blocksAhead < (int64_t)minLoopBuffer) {
        // Underrun, or close enough to it. Round the play head up to the
        // next block boundary and add the minimum lead, so the next write
        // lands ahead of where CSND will be reading.
        const int64_t blocks =
            (nowSamplePosition + samplesPerLoop - 1) / samplesPerLoop;
        d.action = SoundSyncAction::Resync;
        d.generateAtSamplePosition =
            blocks * samplesPerLoop + (int64_t)minLoopBuffer * samplesPerLoop;
        return d;
    }

    if (blocksAhead < (int64_t)maxLoopBuffer) {
        d.action = SoundSyncAction::Continue;
        d.generateAtSamplePosition = upToSamplePosition;
        return d;
    }

    d.action = SoundSyncAction::Wait;
    return d;
}

#endif
