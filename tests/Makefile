# tests/Makefile — host-side unit tests (no devkitARM required)
#
# Ported from snes9x_3ds/tests. Only code that is free of libctru types can
# live here; see CODING_STANDARD.md section 8. Today that is:
#
#   3dssoundsync.h  header-only position arithmetic for the CSND mixer
#   3dsgettext.cpp  the .mo catalogue loader (includes nothing from 3ds.h)
#   3dsgbk.cpp      the GBK glyph table loader (path is injectable)
#
# The gettext tests resolve "romfs:/locale/..." relative to the working
# directory, so the test binary MUST run from this directory - the `test`
# target below does that. "romfs:" is a legal POSIX directory name, which
# is what lets the production path string be exercised unmodified.

CXX      ?= c++
CXXFLAGS := -std=gnu++17 -g -O0 -Wall -Wextra -Werror -MMD -MP \
            -I. -Ivendor -I../src/3ds
BUILDDIR := build

# Production code must never rely on exceptions/RTTI (CODING_STANDARD.md
# section 9): CORE_SRCS objects are compiled with them disabled; the test
# files keep the framework defaults.
CORE_CXXFLAGS := $(CXXFLAGS) -fno-rtti -fno-exceptions

# test sources (add new test_*.cpp here)
TEST_SRCS := test_main.cpp test_sound_sync.cpp test_gettext.cpp test_gbk.cpp test_cheat_ids.cpp

# production sources compiled for host
CORE_SRCS := 3dsgettext.cpp 3dsgbk.cpp

OBJS := $(addprefix $(BUILDDIR)/,$(notdir $(TEST_SRCS:.cpp=.o) $(CORE_SRCS:.cpp=.o)))

VPATH := . ../src/3ds

.PHONY: test clean fixtures

# Fixtures are generated, not checked in: the repository ignores *.mo (they
# are build output everywhere else), and msgfmt is already a hard build
# dependency of the project.
test: fixtures $(BUILDDIR)/run_tests
	./$(BUILDDIR)/run_tests

$(BUILDDIR)/run_tests: $(OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $(OBJS)

# core objects: exceptions/RTTI disabled (see CORE_CXXFLAGS note above)
$(BUILDDIR)/3dsgettext.o: 3dsgettext.cpp | $(BUILDDIR)
	$(CXX) $(CORE_CXXFLAGS) -c -o $@ $<
$(BUILDDIR)/3dsgbk.o: 3dsgbk.cpp | $(BUILDDIR)
	$(CXX) $(CORE_CXXFLAGS) -c -o $@ $<

$(BUILDDIR)/%.o: %.cpp | $(BUILDDIR)
	$(CXX) $(CXXFLAGS) -c -o $@ $<

$(BUILDDIR):
	mkdir -p $(BUILDDIR)

# Build the .mo fixtures the gettext tests read. Requires GNU gettext.
#   en_US       a valid catalogue
#   bad_magic   opens, fails the magic check
#   truncated   passes magic and version, then runs out of file
# Phony rather than file-driven: a make target name cannot contain the
# colon in "romfs:". Regenerating is instant, so it just runs every time.
fixtures:
	@mkdir -p 'romfs:/locale/en_US' 'romfs:/locale/bad_magic' 'romfs:/locale/truncated'
	msgfmt -c --output-file='romfs:/locale/en_US/emus3ds.mo' fixtures/test_en_US.po
	@printf 'NOTAMOFILE\0\0\0\0\0\0' > 'romfs:/locale/bad_magic/emus3ds.mo'
	@head -c 12 'romfs:/locale/en_US/emus3ds.mo' > 'romfs:/locale/truncated/emus3ds.mo'

clean:
	rm -rf $(BUILDDIR) 'romfs:'

# auto-generated header dependencies (-MMD): a header edit rebuilds every
# object that includes it — without this, struct layout changes produce
# stale-object crashes that look like memory corruption
-include $(OBJS:.o=.d)
