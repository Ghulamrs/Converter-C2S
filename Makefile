# Converter-C2S - C89 <-> Shalimar source converter.
#
# ISO C++14, and the same warning discipline the two compilers this answers
# to are built under. -Werror is not decoration: a converter that emits a
# language it cannot itself be trusted to compile under is not worth having.
#
# -MMD -MP is not optional here either. Compiler-Si's CLAUDE.md puts it best:
# without header dependencies a stale object file is a heap corruptor, not a
# link error.

CXX      ?= c++
CXXFLAGS ?= -std=c++14 -O2 -g -Wall -Wextra -Werror -pedantic
DEPFLAGS := -MMD -MP

BINDIR ?= .
# Objects are built OUTSIDE the checkout, in a build directory beside the four
# projects: ../build/Converter-C2S/obj. Nothing intermediate is ever written next
# to the sources, so `tar` on this repository carries source and nothing else,
# and a clean is a directory removal that cannot reach a tracked file.
#
# Overridable, and `?=` on purpose: workspace.mk names one place for all four,
# and a command line beats both.
OBJDIR ?= ../build/Converter-C2S/obj
TARGET := $(BINDIR)/c2s.exe

# src/s/vendor is the Shalimar front end carried over from Compiler-Si. It is
# a copy, not a link - see CLAUDE.md - and it has to be compiled here like
# everything else, or every shalimar:: symbol goes missing at the link.
# **Names with a space in them are filtered out, and that is not fussiness.**
# macOS leaves "keep both" duplicates - `Ast 2.cpp` beside `Ast.cpp` - and a
# wildcard picks one up, make splits the name on the space, and the build tries
# to link a program called `Ast`. The error is `undefined symbol _main` in a
# file nobody wrote, which is a long way from the cause. They have appeared in
# src/s/vendor twice in one day, once after being deleted.
#
# No source in this repository has a space in its name, so nothing real is lost
# and the build stops depending on the directory being tidy.
# `$(filter src/%.cpp,...)` and not a test for a space: by the time $(wildcard)
# has run, `Ast 2.cpp` is already the two words `src/s/vendor/Ast` and `2.cpp`,
# so there is no space left to look for. Make cannot hold such a name at all.
# Requiring the src/ prefix AND the .cpp suffix drops both halves - the first
# has no suffix, the second has no prefix - and keeps every real source.
SRCS := $(filter src/%.cpp,$(wildcard src/*.cpp) \
        $(wildcard src/c/*.cpp) \
        $(wildcard src/s/*.cpp) \
        $(wildcard src/s/vendor/*.cpp) \
        $(wildcard src/convert/*.cpp))

OBJS := $(patsubst src/%.cpp,$(OBJDIR)/%.o,$(SRCS))
DEPS := $(OBJS:.o=.d)

# The two compilers are siblings of this tree and are used as oracles by the
# test suite. Nothing here compiles or links their sources - this converter is
# self-contained, and their repositories are not modified.
CC1 ?= ../../Compiler-C/cc1.exe
SHC ?= ../../newshalimar/shalimar.exe

# Where Shalimar's own sources are: GRIDE1's toolchain/Compilers/Compiler-Sn, or the newshalimar repository.
# Only the vendor rules below need them; everything else runs the compiler rather than reading it.
SHC_DIR ?= ../Compiler-Sn

# src/s/vendor is the compiler's front end, copied: what reads a program and checks it, and nothing that makes code.
# Two things in it are ours. Tools holds only the few functions on files that reading needs, and Diag.h gains one
# line that lets this converter report the messages its own way.
VENDOR := Ast.h Types.cpp Types.h Text.cpp Text.h Target.cpp Target.h Source.cpp Source.h Prelude.cpp Prelude.h \
          Lexer.cpp Parser.cpp Parser.h Include.cpp Include.h Token.h Sema.cpp Sema.h SemaExpr.cpp SemaStmt.cpp \
          Library.cpp Library.h Library.inc Libraries.cpp Libraries.h Declarations.cpp Declarations.h Diag.cpp Diag.h \
          Ast.cpp
MESSAGES := const std::vector<Message>& messages() const { return messages_; }   // for c2s, which reports them its own way

.PHONY: all clean test help rpkg vendor vendor-check

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $(OBJS)

$(OBJDIR)/%.o: src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) -c -o $@ $<

# C2S as well as the two oracles: $(TARGET) follows BINDIR, and a workspace
# build points BINDIR somewhere else entirely, so the suite cannot find the
# binary by looking beside itself.
test: $(TARGET) vendor-check
	C2S=$(abspath $(TARGET)) CC1=$(CC1) SHC=$(SHC) ./tests/run.sh

# Re-copy the front end. It says what Shalimar accepts; what this converter writes is in src/s/SPrinter,
# src/s/SCanon and src/convert, which no copy updates. After a refresh: rebuild, and run the suite.
vendor:
	@test -d $(SHC_DIR)/shalimar || { echo "vendor: no $(SHC_DIR)/shalimar"; exit 1; }
	@for f in $(VENDOR); do \
	    from=`find $(SHC_DIR)/shalimar -name $$f`; \
	    test -n "$$from" || { echo "vendor: no $$f in $(SHC_DIR)/shalimar"; exit 1; }; \
	    rm -f src/s/vendor/$$f; \
	    if [ $$f = Diag.h ]; then awk '{ print } /std::string text\(\) const;/ { print "    $(MESSAGES)" }' "$$from" > src/s/vendor/$$f; \
	    else cp "$$from" src/s/vendor/$$f; fi; \
	done
	@echo "vendor: src/s/vendor is now level with $(SHC_DIR)/shalimar - rebuild and run the suite"

# Named by `test`, so that a stale copy is reported. No sources beside this tree is not a failure, and is said.
vendor-check:
	@if [ ! -d $(SHC_DIR)/shalimar ]; then \
	    echo "vendor: $(SHC_DIR)/shalimar is not here - drift NOT checked"; \
	else \
	    drift=0; \
	    for f in $(VENDOR); do \
	        from=`find $(SHC_DIR)/shalimar -name $$f`; \
	        grep -v "for c2s, which reports" src/s/vendor/$$f | cmp -s - "$$from" || \
	            { echo "vendor: src/s/vendor/$$f differs from $$from"; drift=1; }; \
	    done; \
	    test $$drift = 0 || { echo "        'make vendor' refreshes them; then rebuild and retest."; exit 1; }; \
	    echo "vendor: the Shalimar front end is level with $(SHC_DIR)/shalimar"; \
	fi

# Assemble the RStudio package: the engine sources are copied under the
# package's src/core/ (main.cpp excluded - R owns the entry point), so
# R CMD INSTALL rstudio/c2sr builds the whole converter for R.
#
# rstudio/c2sr/src/Makevars names this target and will not build without it,
# so the two have to stay together. They did not: the target was written,
# the Makevars note pointing at it was committed, and the target itself
# never was - it survived only in a deploy archive, which is where this copy
# came back from.
rpkg:
	rm -rf rstudio/c2sr/src/core
	mkdir -p rstudio/c2sr/src/core/c rstudio/c2sr/src/core/s/vendor \
	         rstudio/c2sr/src/core/convert
	cp src/*.h rstudio/c2sr/src/core/
	cp $(filter-out src/main.cpp,$(wildcard src/*.cpp)) rstudio/c2sr/src/core/
	cp src/c/*.h src/c/*.cpp rstudio/c2sr/src/core/c/
	cp src/s/*.h src/s/*.cpp rstudio/c2sr/src/core/s/
	cp src/s/vendor/*.h src/s/vendor/*.cpp rstudio/c2sr/src/core/s/vendor/
	cp src/convert/*.h src/convert/*.cpp rstudio/c2sr/src/core/convert/
	@echo "rstudio/c2sr is ready: R CMD INSTALL rstudio/c2sr"

clean:
	rm -rf $(OBJDIR) $(TARGET) rstudio/c2sr/src/core tests/out

help:
	@echo "make          build $(TARGET)"
	@echo "make test     build, then run the differential suite"
	@echo "make vendor   re-copy the Shalimar front end from $(SHC_DIR)/src"
	@echo "make rpkg     copy the engine into rstudio/c2sr for R CMD INSTALL"
	@echo "make clean    remove $(OBJDIR), the binary and the copied engine"
	@echo ""
	@echo "CC1=$(CC1)"
	@echo "SHC=$(SHC)"

-include $(DEPS)
