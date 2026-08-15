// Tests for cheat menu-item ID allocation (issue #10).
//
// The frontend intercepted every ID in 50000..51000 as a cheat toggle and
// returned before the per-core handler ran. The cores use 50000..50003 for
// their "apply to all games" checkboxes, so those settings were dead:
// toggling one flipped a cheat's enabled flag instead of the setting.
//
//   TemperPCE  50000 UseGlobalButtonMappings
//              50001 UseGlobalTurbo
//              50002 UseGlobalVolume
//              50003 UseGlobalEmuControlKeys
//   PicoDrive  50002 UseGlobalVolume
//   VirtuaNES  50003 UseGlobalEmuControlKeys
//
// Producer and consumer now derive from the same constants, so the range
// cannot drift apart again.

#include "doctest.h"

#include "../src/3ds/3dscheat.h"

namespace {

// Every ID at or above 50000 that a core menu actually uses today.
constexpr int CORE_SETTING_IDS[] = { 50000, 50001, 50002, 50003 };

} // namespace

TEST_CASE("cheat ids: index and id round-trip")
{
    for (int i = 0; i < MAX_CHEATS; i++)
    {
        const int id = cheat3dsMenuIdForCheatIndex(i);
        CAPTURE(i);
        REQUIRE(id >= 0);
        CHECK(cheat3dsIsCheatMenuId(id));
        CHECK(cheat3dsCheatIndexForMenuId(id) == i);
    }
}

TEST_CASE("cheat ids: the range is exactly MAX_CHEATS wide")
{
    CHECK(cheat3dsMenuIdForCheatIndex(0) == CHEAT_MENU_ID_BASE);
    CHECK(cheat3dsMenuIdForCheatIndex(MAX_CHEATS - 1) == CHEAT_MENU_ID_LAST);

    CHECK(cheat3dsIsCheatMenuId(CHEAT_MENU_ID_BASE));
    CHECK(cheat3dsIsCheatMenuId(CHEAT_MENU_ID_LAST));

    CHECK_FALSE(cheat3dsIsCheatMenuId(CHEAT_MENU_ID_BASE - 1));
    CHECK_FALSE(cheat3dsIsCheatMenuId(CHEAT_MENU_ID_LAST + 1));
}

TEST_CASE("cheat ids: out-of-range indices are refused")
{
    CHECK(cheat3dsMenuIdForCheatIndex(-1) == -1);
    CHECK(cheat3dsMenuIdForCheatIndex(MAX_CHEATS) == -1);
    CHECK(cheat3dsMenuIdForCheatIndex(MAX_CHEATS + 1) == -1);
}

TEST_CASE("cheat ids: non-cheat ids map to index -1")
{
    CHECK(cheat3dsCheatIndexForMenuId(0) == -1);
    CHECK(cheat3dsCheatIndexForMenuId(-1) == -1);
    CHECK(cheat3dsCheatIndexForMenuId(11000) == -1);   // screen stretch
    CHECK(cheat3dsCheatIndexForMenuId(13010) == -1);   // button mapping
    CHECK(cheat3dsCheatIndexForMenuId(24000) == -1);   // language
}

// ---------------------------------------------------------------------------
// The regression.
// ---------------------------------------------------------------------------

TEST_CASE("cheat ids: core setting checkboxes are not swallowed as cheats (issue #10)")
{
    for (int id : CORE_SETTING_IDS)
    {
        CAPTURE(id);
        CHECK_FALSE(cheat3dsIsCheatMenuId(id));
        CHECK(cheat3dsCheatIndexForMenuId(id) == -1);
    }
}

TEST_CASE("cheat ids: the whole old 50000..51000 span is free for the cores")
{
    // The frontend used to claim this entire span. Nothing in it may be
    // read as a cheat any more, or a core is free to use it and lose the
    // setting silently.
    for (int id = 50000; id <= 51000; id++)
    {
        CAPTURE(id);
        REQUIRE_FALSE(cheat3dsIsCheatMenuId(id));
    }
}

TEST_CASE("cheat ids: the cheat range clears every per-core option id")
{
    // Per-core option IDs observed across the three cores top out in the
    // 25000s; the largest reserved band is the 13000s for controls. Keep a
    // wide margin so a new option cannot collide by accident.
    CHECK(CHEAT_MENU_ID_BASE > 30000);
}
