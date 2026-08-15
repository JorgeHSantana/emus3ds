#include <cstdio>
#include <cstdlib>

#include <stdio.h>

#include "3dstypes.h"
#include "3dsgbk.h"

uint8 *fontGBK = NULL;

namespace {

// Layout of the table: the contiguous block of the GBK code space this
// build draws from, at fontGridSize x fontGridSize coverage bytes per
// glyph. ui3dsDrawGBK indexes with the same constants.
const int FONT_GRID_SIZE = 16;
const int GBK_ROW_START  = 0xa1;
const int GBK_ROW_END    = 0xf7;
const int GBK_COL_START  = 0xa1;
const int GBK_COL_END    = 0xfe;

const int ROW_COUNT = (GBK_ROW_END - GBK_ROW_START + 1);
const int COL_COUNT = (GBK_COL_END - GBK_COL_START + 1);

} // namespace

const int GBK_TABLE_BYTES = ROW_COUNT * COL_COUNT * (FONT_GRID_SIZE * FONT_GRID_SIZE);

bool gbk3dsLoadFrom(const char *path)
{
    if (path == NULL)
        return false;

    // Loading twice would strand the first allocation. Callers treat a
    // loaded table as immutable, so this is a success, not an error.
    if (fontGBK != NULL)
        return true;

    FILE *file = fopen(path, "rb");
    if (file == NULL)
        return false;

    if (fseek(file, 0, SEEK_END) != 0)
    {
        fclose(file);
        return false;
    }

    const long size = ftell(file);
    if (size != (long)GBK_TABLE_BYTES)
    {
        fclose(file);
        return false;
    }

    if (fseek(file, 0, SEEK_SET) != 0)
    {
        fclose(file);
        return false;
    }

    // Check before use: the fread below writes straight into this.
    uint8 *buffer = (uint8 *)malloc((size_t)GBK_TABLE_BYTES);
    if (buffer == NULL)
    {
        fclose(file);
        return false;
    }

    // A short read used to be discarded into an unused `bytesRead`, which
    // left the table half-filled with uninitialised heap. Nothing
    // downstream can detect that - ui3dsDrawGBK validates the code point
    // but trusts the contents - so the symptom was garbage glyphs rather
    // than an error. Fail cleanly instead: callers already handle NULL.
    const size_t read = fread(buffer, sizeof(uint8), (size_t)GBK_TABLE_BYTES, file);
    fclose(file);

    if (read != (size_t)GBK_TABLE_BYTES)
    {
        free(buffer);
        return false;
    }

    // Published only once it is known-complete.
    fontGBK = buffer;
    return true;
}

void gbk3dsLoadGBKImage()
{
    gbk3dsLoadFrom("/emus3ds/gbk.bin");
}

void gbk3dsFinalize()
{
    if (fontGBK != NULL)
    {
        free(fontGBK);
        fontGBK = NULL;
    }
}
