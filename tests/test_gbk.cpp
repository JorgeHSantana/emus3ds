// Tests for the GBK glyph table loader (issue #13).
//
// The module had three defects in 33 lines: the 2 MB buffer was never
// freed, the malloc return was not checked before fread wrote into it, and
// the fread result was captured into an unused variable - so a short read
// left the table half-filled with uninitialised heap and nothing
// downstream could tell.
//
// gbk3dsLoadFrom() takes the path so the fixed console location
// (/emus3ds/gbk.bin, an absolute path) does not have to exist to test this.

#include "doctest.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <fcntl.h>

#include "../src/3ds/3dsgbk.h"

namespace {

constexpr char const *GOOD  = "build/gbk_good.bin";
constexpr char const *SHORT = "build/gbk_short.bin";
constexpr char const *LONG_ = "build/gbk_long.bin";
constexpr char const *EMPTY = "build/gbk_empty.bin";

// Writes `bytes` bytes of a recognisable pattern.
bool writeFile(char const *path, size_t bytes, uint8_t seed = 0)
{
    FILE *f = fopen(path, "wb");
    if (f == NULL) return false;

    std::vector<uint8_t> buf(bytes);
    for (size_t i = 0; i < bytes; i++)
        buf[i] = (uint8_t)((i + seed) & 0xFF);

    const bool ok = bytes == 0 || fwrite(buf.data(), 1, bytes, f) == bytes;
    return fclose(f) == 0 && ok;
}

int countOpenFds()
{
    int count = 0;
    for (int fd = 0; fd < 4096; fd++)
        if (fcntl(fd, F_GETFD) != -1) count++;
    return count;
}

// Every test starts from "nothing loaded".
struct Fixture
{
    Fixture()
    {
        gbk3dsFinalize();
        writeFile(GOOD,  (size_t)GBK_TABLE_BYTES);
        writeFile(SHORT, (size_t)GBK_TABLE_BYTES - 1);
        writeFile(LONG_, (size_t)GBK_TABLE_BYTES + 1);
        writeFile(EMPTY, 0);
    }
    ~Fixture() { gbk3dsFinalize(); }
};

} // namespace

TEST_CASE_FIXTURE(Fixture, "gbk: a correctly sized table loads")
{
    REQUIRE(fontGBK == NULL);

    CHECK(gbk3dsLoadFrom(GOOD));
    REQUIRE(fontGBK != NULL);

    // Contents must match the file exactly - a partial load is the bug.
    for (int i = 0; i < GBK_TABLE_BYTES; i += 4093)
        CHECK(fontGBK[i] == (uint8)(i & 0xFF));

    CHECK(fontGBK[GBK_TABLE_BYTES - 1] == (uint8)((GBK_TABLE_BYTES - 1) & 0xFF));
}

TEST_CASE_FIXTURE(Fixture, "gbk: finalize releases the table and can be repeated")
{
    REQUIRE(gbk3dsLoadFrom(GOOD));
    REQUIRE(fontGBK != NULL);

    gbk3dsFinalize();
    CHECK(fontGBK == NULL);

    // Idempotent: a second teardown must not double-free.
    gbk3dsFinalize();
    CHECK(fontGBK == NULL);
}

TEST_CASE_FIXTURE(Fixture, "gbk: finalize on a never-loaded table is safe")
{
    REQUIRE(fontGBK == NULL);
    gbk3dsFinalize();
    CHECK(fontGBK == NULL);
}

// ---------------------------------------------------------------------------
// Rejection paths. fontGBK must stay NULL - callers (ui3dsDrawGBK) treat
// NULL as "draw '?'", which is a supported state; a half-filled buffer is
// not.
// ---------------------------------------------------------------------------

TEST_CASE_FIXTURE(Fixture, "gbk: a missing file is rejected")
{
    CHECK_FALSE(gbk3dsLoadFrom("build/does_not_exist.bin"));
    CHECK(fontGBK == NULL);
}

TEST_CASE_FIXTURE(Fixture, "gbk: a null path is rejected")
{
    CHECK_FALSE(gbk3dsLoadFrom(NULL));
    CHECK(fontGBK == NULL);
}

TEST_CASE_FIXTURE(Fixture, "gbk: a table one byte short is rejected (issue #13)")
{
    CHECK_FALSE(gbk3dsLoadFrom(SHORT));
    CHECK(fontGBK == NULL);
}

TEST_CASE_FIXTURE(Fixture, "gbk: a table one byte long is rejected")
{
    CHECK_FALSE(gbk3dsLoadFrom(LONG_));
    CHECK(fontGBK == NULL);
}

TEST_CASE_FIXTURE(Fixture, "gbk: an empty file is rejected")
{
    CHECK_FALSE(gbk3dsLoadFrom(EMPTY));
    CHECK(fontGBK == NULL);
}

// ---------------------------------------------------------------------------
// Ownership.
// ---------------------------------------------------------------------------

TEST_CASE_FIXTURE(Fixture, "gbk: loading twice does not strand the first buffer (issue #13)")
{
    REQUIRE(gbk3dsLoadFrom(GOOD));
    uint8 *first = fontGBK;
    REQUIRE(first != NULL);

    // Reported as success; the already-loaded table is kept.
    CHECK(gbk3dsLoadFrom(GOOD));
    CHECK(fontGBK == first);
}

TEST_CASE_FIXTURE(Fixture, "gbk: a rejected load does not disturb a loaded table")
{
    REQUIRE(gbk3dsLoadFrom(GOOD));
    uint8 *first = fontGBK;

    CHECK(gbk3dsLoadFrom(SHORT));      // no-op: already loaded
    CHECK(fontGBK == first);

    gbk3dsFinalize();

    // Now with nothing loaded, the same bad file must fail.
    CHECK_FALSE(gbk3dsLoadFrom(SHORT));
    CHECK(fontGBK == NULL);
}

TEST_CASE_FIXTURE(Fixture, "gbk: rejected loads do not leak descriptors")
{
    const int before = countOpenFds();

    for (int i = 0; i < 200; i++)
    {
        gbk3dsLoadFrom(SHORT);
        gbk3dsLoadFrom(LONG_);
        gbk3dsLoadFrom(EMPTY);
        gbk3dsLoadFrom("build/does_not_exist.bin");
    }

    CHECK(countOpenFds() == before);
    CHECK(fontGBK == NULL);
}

TEST_CASE_FIXTURE(Fixture, "gbk: load/teardown cycles do not leak descriptors")
{
    const int before = countOpenFds();

    for (int i = 0; i < 200; i++)
    {
        REQUIRE(gbk3dsLoadFrom(GOOD));
        gbk3dsFinalize();
    }

    CHECK(countOpenFds() == before);
}

TEST_CASE("gbk: the expected table size matches the GBK grid this build draws")
{
    // rowCount x colCount x 16 x 16, i.e. 0xa1..0xf7 by 0xa1..0xfe.
    const int rows = 0xf7 - 0xa1 + 1;   // 87
    const int cols = 0xfe - 0xa1 + 1;   // 94
    CHECK(rows == 87);
    CHECK(cols == 94);
    CHECK(GBK_TABLE_BYTES == rows * cols * 16 * 16);
    CHECK(GBK_TABLE_BYTES == 2093568);
}

TEST_CASE("gbk: the table shipped with the project is exactly the expected size")
{
    // ../gbk.bin is what ends up at sdmc:/emus3ds/gbk.bin. If this ever
    // drifts, gbk3dsLoadFrom rejects it and the UI silently falls back to
    // drawing '?' for every Chinese glyph - so pin it here.
    FILE *f = fopen("../gbk.bin", "rb");
    REQUIRE_MESSAGE(f != NULL, "gbk.bin missing from the repository root");

    REQUIRE(fseek(f, 0, SEEK_END) == 0);
    const long size = ftell(f);
    fclose(f);

    CHECK(size == (long)GBK_TABLE_BYTES);
}
