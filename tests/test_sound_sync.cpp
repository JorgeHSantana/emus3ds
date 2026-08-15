// Tests for the CSND mixer's position arithmetic (issue #12).
//
// The bug being guarded against: the original code computed the lead as an
// UNSIGNED subtraction, so an underrun (play head past the write cursor)
// wrapped to ~2^64 and read as "enormously far ahead", which routed the
// mixer into the Wait branch forever. The recovery branch existed and was
// correct - it was simply unreachable.

#include "doctest.h"

#include "../src/3ds/3dssoundsync.h"

namespace {

// The values the three cores actually use.
constexpr int32_t SAMPLES_PER_LOOP = 735;   // 44100 / 60
constexpr int32_t MIN_LOOP_BUFFER  = 1;
constexpr int32_t MAX_LOOP_BUFFER  = 2;

SoundSyncDecision decide(int64_t now, int64_t upTo,
                         int32_t samplesPerLoop = SAMPLES_PER_LOOP)
{
    return soundSyncDecide(now, upTo, samplesPerLoop,
                           MIN_LOOP_BUFFER, MAX_LOOP_BUFFER);
}

} // namespace

TEST_CASE("soundSync: healthy lead continues where the last block ended")
{
    // exactly one block of lead -> blocksAhead == 1, which is >= min and
    // < max, so the mixer appends at upTo.
    SoundSyncDecision d = decide(/*now*/ 10000, /*upTo*/ 10000 + SAMPLES_PER_LOOP);

    CHECK(d.action == SoundSyncAction::Continue);
    CHECK(d.blocksAhead == 1);
    CHECK(d.generateAtSamplePosition == 10000 + SAMPLES_PER_LOOP);
}

TEST_CASE("soundSync: too much lead waits")
{
    // two full blocks -> blocksAhead == 2 == max, so we are ahead of
    // schedule and should sleep rather than run further ahead.
    SoundSyncDecision d = decide(10000, 10000 + 2 * SAMPLES_PER_LOOP);

    CHECK(d.action == SoundSyncAction::Wait);
    CHECK(d.blocksAhead == 2);
}

TEST_CASE("soundSync: no lead at all resyncs")
{
    // cursor exactly on the play head -> zero lead, below min.
    SoundSyncDecision d = decide(10000, 10000);

    CHECK(d.action == SoundSyncAction::Resync);
    CHECK(d.blocksAhead == 0);
}

// ---------------------------------------------------------------------------
// The regression this module exists for.
// ---------------------------------------------------------------------------

TEST_CASE("soundSync: underrun resyncs instead of waiting forever (issue #12)")
{
    // The play head has passed the write cursor by half a block. With the
    // old unsigned arithmetic this became ~2^64/735 and selected Wait; the
    // mixing thread then spun at 0.1 ms per turn and never recovered.
    const int64_t upTo = 100000;
    const int64_t now  = upTo + SAMPLES_PER_LOOP / 2;

    SoundSyncDecision d = decide(now, upTo);

    CHECK(d.action == SoundSyncAction::Resync);
    CHECK(d.action != SoundSyncAction::Wait);      // the actual bug
    CHECK(d.blocksAhead < 0);

    // The recovery must land strictly ahead of the play head, or the very
    // next pass underruns again.
    CHECK(d.generateAtSamplePosition > now);
}

TEST_CASE("soundSync: deep underrun still resyncs")
{
    // Starved for many blocks - e.g. a long SD write on the syscore.
    for (int blocks = 1; blocks <= 50; blocks++)
    {
        const int64_t upTo = 500000;
        const int64_t now  = upTo + (int64_t)blocks * SAMPLES_PER_LOOP;

        SoundSyncDecision d = decide(now, upTo);

        CAPTURE(blocks);
        CHECK(d.action == SoundSyncAction::Resync);
        CHECK(d.generateAtSamplePosition > now);
    }
}

TEST_CASE("soundSync: a partial block of debt counts as debt, not as lead")
{
    // Truncating division rounds toward zero, so -1..-734 would come out
    // as 0 blocks - a small positive lead - and skip the resync. The
    // implementation floors instead.
    for (int64_t behind = 1; behind < SAMPLES_PER_LOOP; behind += 73)
    {
        const int64_t upTo = 200000;
        SoundSyncDecision d = decide(upTo + behind, upTo);

        CAPTURE(behind);
        CHECK(d.blocksAhead == -1);
        CHECK(d.action == SoundSyncAction::Resync);
    }
}

TEST_CASE("soundSync: an exact block of debt is -1, not 0")
{
    const int64_t upTo = 200000;
    SoundSyncDecision d = decide(upTo + SAMPLES_PER_LOOP, upTo);

    CHECK(d.blocksAhead == -1);
    CHECK(d.action == SoundSyncAction::Resync);
}

// ---------------------------------------------------------------------------
// Boundaries and defensive input.
// ---------------------------------------------------------------------------

TEST_CASE("soundSync: boundaries between the three actions")
{
    const int64_t now = 50000;

    // one sample short of a full block of lead -> still 0 blocks -> Resync
    CHECK(decide(now, now + SAMPLES_PER_LOOP - 1).action == SoundSyncAction::Resync);
    // exactly one block -> Continue
    CHECK(decide(now, now + SAMPLES_PER_LOOP).action == SoundSyncAction::Continue);
    // one sample short of two blocks -> still Continue
    CHECK(decide(now, now + 2 * SAMPLES_PER_LOOP - 1).action == SoundSyncAction::Continue);
    // exactly two blocks -> Wait
    CHECK(decide(now, now + 2 * SAMPLES_PER_LOOP).action == SoundSyncAction::Wait);
}

TEST_CASE("soundSync: resync always lands on a block boundary plus the minimum lead")
{
    // Arbitrary play-head offsets, none of them block-aligned.
    const int64_t offsets[] = { 0, 1, 734, 735, 736, 99999, 123457 };

    for (int64_t now : offsets)
    {
        SoundSyncDecision d = decide(now, /*upTo*/ now);   // zero lead -> Resync
        CAPTURE(now);
        REQUIRE(d.action == SoundSyncAction::Resync);

        const int64_t target = d.generateAtSamplePosition;
        CHECK(target % SAMPLES_PER_LOOP == 0);
        CHECK(target >= now);
        CHECK(target - now <= (int64_t)MIN_LOOP_BUFFER * SAMPLES_PER_LOOP + SAMPLES_PER_LOOP);
    }
}

TEST_CASE("soundSync: a non-positive block size cannot divide by zero")
{
    for (int32_t bad : { 0, -1, -735 })
    {
        SoundSyncDecision d = decide(1234, 5678, bad);
        CAPTURE(bad);
        CHECK(d.action == SoundSyncAction::Resync);
        CHECK(d.generateAtSamplePosition == 1234);
    }
}

TEST_CASE("soundSync: large positions do not overflow")
{
    // One second of ring at 44.1 kHz, but the derived play position is a
    // free-running counter that never wraps in a session. Check we stay
    // sane well beyond any realistic runtime (~10^12 samples is ~2 years).
    const int64_t now  = 1000000000000LL;
    const int64_t upTo = now + SAMPLES_PER_LOOP;

    SoundSyncDecision d = decide(now, upTo);

    CHECK(d.action == SoundSyncAction::Continue);
    CHECK(d.blocksAhead == 1);
    CHECK(d.generateAtSamplePosition == upTo);
}

TEST_CASE("soundSync: the decision is a pure function of its inputs")
{
    // Same inputs twice must give the same answer - the mixer calls this
    // in a loop and relies on it converging.
    SoundSyncDecision a = decide(777, 777 + SAMPLES_PER_LOOP / 3);
    SoundSyncDecision b = decide(777, 777 + SAMPLES_PER_LOOP / 3);

    CHECK(a.action == b.action);
    CHECK(a.blocksAhead == b.blocksAhead);
    CHECK(a.generateAtSamplePosition == b.generateAtSamplePosition);
}
