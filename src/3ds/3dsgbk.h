#ifndef _3DSGBK_H_
#define _3DSGBK_H_

// The GBK glyph table used to draw Chinese text (see 3dsui.cpp). Depends on
// 3dstypes.h rather than <3ds.h> so the loader compiles for the host test
// suite - it is plain file I/O and has no business needing libctru.
#include "3dstypes.h"

// NULL until a table has been loaded successfully. ui3dsDrawGBK checks this
// and falls back to drawing '?', so leaving it NULL is a supported state.
extern uint8 *fontGBK;

// Expected size of the table: every cell of the GBK grid this build draws
// from, one byte of coverage per pixel.
extern const int GBK_TABLE_BYTES;

// Loads the table from the given file. Returns false and leaves fontGBK
// untouched if the file is missing, the wrong size, or short-reads.
// Loading twice is a no-op rather than a leak.
bool gbk3dsLoadFrom(const char *path);

// Loads from the fixed on-console location, sdmc:/emus3ds/gbk.bin.
void gbk3dsLoadGBKImage();

// Releases the table. Safe to call when nothing was loaded.
void gbk3dsFinalize();

#endif
