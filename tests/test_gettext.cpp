// Tests for the gettext catalogue loader (issues #4 and #6).
//
// 3dsgettext.cpp includes nothing from libctru, so it compiles for the host
// unmodified. The only platform coupling is the hardcoded "romfs:/locale/..."
// path - and "romfs:" is a legal POSIX directory name, so the fixture lives
// at tests/romfs:/locale/en_US/emus3ds.mo and the production code runs as-is.
// These tests therefore exercise the real parser, not a stand-in.
//
// Run from the tests/ directory (the Makefile's `test` target does).

#include "doctest.h"

#include <cstdio>
#include <string>

#include <fcntl.h>

#include "../src/3ds/3dsgettext.h"

namespace {

// Present in tests/romfs:/locale/en_US/emus3ds.mo
constexpr char const *MSGID_AUDIO      = "音频";
constexpr char const *MSGSTR_AUDIO     = "Audio";
constexpr char const *MSGID_LANGUAGE   = "  语言";
constexpr char const *MSGSTR_LANGUAGE  = "  Language";
constexpr char const *MSGID_UNKNOWN    = "这条不在目录里";   // deliberately absent

bool fixturePresent()
{
    FILE *f = fopen("romfs:/locale/en_US/emus3ds.mo", "rb");
    if (f == NULL) return false;
    fclose(f);
    return true;
}

// Number of descriptors currently open in this process.
//
// Counting beats probing: a host soft limit is often ~1e6 descriptors, so
// "can we still open a file?" stays true no matter how many we leak, and a
// probe-based test silently passes on leaking code. POSIX hands out the
// LOWEST free descriptor, so leaks pile up from the bottom and a scan of
// the first SCAN_LIMIT slots sees them.
constexpr int FD_SCAN_LIMIT = 4096;

int countOpenFds()
{
    int count = 0;
    for (int fd = 0; fd < FD_SCAN_LIMIT; fd++)
    {
        if (fcntl(fd, F_GETFD) != -1)
            count++;
    }
    return count;
}

} // namespace

TEST_CASE("gettext: the fixture catalogue is where the tests expect it")
{
    REQUIRE_MESSAGE(fixturePresent(),
        "run make test from tests/ - the .mo fixture is resolved relative to the cwd");
}

TEST_CASE("gettext: getText is always the identity")
{
    // getText is only an extraction marker for xgettext; it must never
    // translate, because the menu tables that call it are initialised
    // before main() runs, when no catalogue is loaded.
    setLanguage("en_US");
    CHECK(std::string(getText(MSGID_AUDIO)) == MSGID_AUDIO);

    setLanguage("zh_Hans");
    CHECK(std::string(getText(MSGID_AUDIO)) == MSGID_AUDIO);
}

TEST_CASE("gettext: en_US resolves entries from the catalogue")
{
    setLanguage("en_US");

    CHECK(std::string(getTextFromMap(MSGID_AUDIO)) == MSGSTR_AUDIO);
    CHECK(std::string(getTextFromMap(MSGID_LANGUAGE)) == MSGSTR_LANGUAGE);
}

TEST_CASE("gettext: an absent msgid falls back to the source string")
{
    setLanguage("en_US");
    CHECK(std::string(getTextFromMap(MSGID_UNKNOWN)) == MSGID_UNKNOWN);
}

// ---------------------------------------------------------------------------
// Issue #4 - setLanguage compared pointers, so this switch silently failed.
// ---------------------------------------------------------------------------

TEST_CASE("gettext: switching back to zh_Hans clears the catalogue (issue #4)")
{
    setLanguage("en_US");
    REQUIRE(std::string(getTextFromMap(MSGID_AUDIO)) == MSGSTR_AUDIO);

    setLanguage("zh_Hans");

    // Chinese is the source language: no catalogue means the raw literal.
    CHECK(std::string(getTextFromMap(MSGID_AUDIO)) == MSGID_AUDIO);
    CHECK(std::string(getTextFromMap(MSGID_LANGUAGE)) == MSGID_LANGUAGE);
}

TEST_CASE("gettext: zh_Hans is matched by content, not by pointer identity (issue #4)")
{
    // The case above is NOT sufficient on its own: passing the literal
    // "zh_Hans" can make a pointer comparison succeed by accident, because
    // toolchains are free to merge identical .rodata constants across
    // translation units - clang at -O0 does exactly that, so the buggy
    // version still passed the previous test.
    //
    // A stack array has the same CONTENT and a guaranteed different
    // ADDRESS, so this pins the contract regardless of literal merging:
    // setLanguage must compare strings.
    char zh[] = "zh_Hans";
    char en[] = "en_US";

    setLanguage(en);
    REQUIRE(std::string(getTextFromMap(MSGID_AUDIO)) == MSGSTR_AUDIO);

    setLanguage(zh);
    CHECK(std::string(getTextFromMap(MSGID_AUDIO)) == MSGID_AUDIO);

    // And back, to show the switch is not one-way.
    setLanguage(en);
    CHECK(std::string(getTextFromMap(MSGID_AUDIO)) == MSGSTR_AUDIO);
}

TEST_CASE("gettext: language switching round-trips repeatedly")
{
    for (int i = 0; i < 5; i++)
    {
        setLanguage("en_US");
        CHECK(std::string(getTextFromMap(MSGID_AUDIO)) == MSGSTR_AUDIO);

        setLanguage("zh_Hans");
        CHECK(std::string(getTextFromMap(MSGID_AUDIO)) == MSGID_AUDIO);
    }
}

TEST_CASE("gettext: a missing catalogue leaves the previous one intact")
{
    setLanguage("en_US");
    REQUIRE(std::string(getTextFromMap(MSGID_AUDIO)) == MSGSTR_AUDIO);

    // No such locale directory exists.
    setLanguage("xx_YY");

    // std::swap only runs on a fully parsed catalogue, so the previous
    // one survives rather than the UI dropping to raw source strings.
    CHECK(std::string(getTextFromMap(MSGID_AUDIO)) == MSGSTR_AUDIO);
}

TEST_CASE("gettext: a null language is ignored rather than crashing")
{
    setLanguage("en_US");
    REQUIRE(std::string(getTextFromMap(MSGID_AUDIO)) == MSGSTR_AUDIO);

    setLanguage(NULL);

    // Ignored: the catalogue that was loaded stays loaded.
    CHECK(std::string(getTextFromMap(MSGID_AUDIO)) == MSGSTR_AUDIO);
}

TEST_CASE("gettext: a null lookup returns null instead of constructing a string from it")
{
    // std::string(nullptr) is undefined behaviour, and getTextFromMap used
    // to hand its argument straight to std::map::find. Every pointer
    // parameter is null-checked at entry (CODING_STANDARD.md section 3).
    setLanguage("en_US");

    // Bound to locals first: doctest cannot decompose an expression whose
    // operand is a `char const *const` rvalue.
    char const *identity = getText(NULL);
    char const *looked_up = getTextFromMap(NULL);

    CHECK(identity == nullptr);
    CHECK(looked_up == nullptr);
}

// ---------------------------------------------------------------------------
// Issue #6 - loadTranslations had eleven returns and no fclose on any of
// them, including the success path.
// ---------------------------------------------------------------------------

TEST_CASE("gettext: repeated loads do not leak file descriptors (issue #6)")
{
    setLanguage("en_US");                 // settle any first-call allocation
    const int before = countOpenFds();

    // Each of these parses the catalogue end to end - the success path,
    // which leaked one descriptor per call before the fix. We assert on the
    // COUNT rather than on exhaustion: this host allows ~1e6 open files, so
    // 400 leaks would never make an open fail. On the 3DS the FS handle
    // table is far smaller and the same leak takes the whole filesystem
    // down with it - save states, SRAM, config.
    for (int i = 0; i < 400; i++)
        setLanguage("en_US");

    const int after = countOpenFds();

    CHECK(after == before);
    CHECK(std::string(getTextFromMap(MSGID_AUDIO)) == MSGSTR_AUDIO);
}

TEST_CASE("gettext: loads that open and then fail to parse do not leak (issue #6)")
{
    // "xx_YY" fails at fopen, so there is no handle to leak. The paths
    // that mattered are the ones where the file OPENS and parsing then
    // bails out - each of those was a bare `return` past an open handle.
    //
    //   bad_magic  16 bytes, magic is neither 0x950412DE nor 0xDE120495
    //   truncated  first 12 bytes of a real .mo: magic and version pass,
    //              then the header reads run out of file
    setLanguage("bad_magic");             // settle
    const int before = countOpenFds();

    for (int i = 0; i < 400; i++)
    {
        setLanguage("bad_magic");
        setLanguage("truncated");
        setLanguage("xx_YY");
    }

    CHECK(countOpenFds() == before);
}

TEST_CASE("gettext: a malformed catalogue does not disturb the loaded one")
{
    setLanguage("en_US");
    REQUIRE(std::string(getTextFromMap(MSGID_AUDIO)) == MSGSTR_AUDIO);

    setLanguage("bad_magic");
    CHECK(std::string(getTextFromMap(MSGID_AUDIO)) == MSGSTR_AUDIO);

    setLanguage("truncated");
    CHECK(std::string(getTextFromMap(MSGID_AUDIO)) == MSGSTR_AUDIO);
}
