#ifndef _3DSCHEAT_H_
#define _3DSCHEAT_H_

#define MAX_CHEATS      100

//----------------------------------------------------------
// Menu-item IDs for the cheat checkboxes.
//
// These used to start at 50000, and the frontend claimed the whole
// 50000..51000 span as "cheats" before the per-core handler ever ran. The
// cores also use 50000..50003 for their "apply to all games" checkboxes,
// so those settings were unreachable: toggling one silently flipped a
// cheat's enabled flag instead. TemperPCE lost four settings that way,
// PicoDrive and VirtuaNES one each.
//
// The base is now well clear of the per-core option IDs, which live below
// 30000. Both the producer (cheat3dsAddCheatToMenu) and the consumer
// (menuSelectedChanged) derive from these, so the two cannot drift again.
//----------------------------------------------------------
#define CHEAT_MENU_ID_BASE  100000
#define CHEAT_MENU_ID_LAST  (CHEAT_MENU_ID_BASE + MAX_CHEATS - 1)

// True if a menu ID belongs to a cheat checkbox.
static inline bool cheat3dsIsCheatMenuId(int id)
{
    return id >= CHEAT_MENU_ID_BASE && id <= CHEAT_MENU_ID_LAST;
}

// Cheat index for a menu ID, or -1 when the ID is not a cheat's.
static inline int cheat3dsCheatIndexForMenuId(int id)
{
    return cheat3dsIsCheatMenuId(id) ? (id - CHEAT_MENU_ID_BASE) : -1;
}

// Menu ID for a cheat index, or -1 when the index is out of range.
static inline int cheat3dsMenuIdForCheatIndex(int index)
{
    return (index >= 0 && index < MAX_CHEATS) ? (CHEAT_MENU_ID_BASE + index) : -1;
}

//----------------------------------------------------------
// This implements a generic text file format (.CHX)
// instead of the emulator's default cheat file formats.
//----------------------------------------------------------
bool cheat3dsLoadCheatTextFile (const char *filename);


//----------------------------------------------------------
// This saves the cheats back into the file, retaining
// the enabled/disabled states of each cheat.
//----------------------------------------------------------
bool cheat3dsSaveCheatTextFile (const char *filename);


//----------------------------------------------------------
// Sets the enabled flag of the cheat.
//----------------------------------------------------------
void cheat3dsSetCheatEnabledFlag(int cheatIndex, bool enabled);

#endif