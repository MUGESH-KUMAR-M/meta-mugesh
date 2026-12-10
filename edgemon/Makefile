# edgemon - build, test and install.
#
# Toolchain variables (CC, CFLAGS, CPPFLAGS, LDFLAGS) are taken from the
# environment, so the same Makefile works for a native build, Debian
# (dpkg-buildflags hardening flags) and the Yocto cross toolchain.

VERSION   := 1.0.0

CC        ?= cc
CFLAGS    ?= -O2 -g
PREFIX    ?= /usr
BINDIR    ?= $(PREFIX)/bin
MANDIR    ?= $(PREFIX)/share/man
UNITDIR   ?= $(PREFIX)/lib/systemd/system
TESTDIR   ?= $(PREFIX)/lib/edgemon/ptest
INSTALL   ?= install

override CPPFLAGS += -DEDGEMON_VERSION=\"$(VERSION)\" -Isrc
override CFLAGS   += -std=c11 -Wall -Wextra -Wformat=2 -Wshadow -Wpointer-arith \
                     -Wstrict-prototypes -Wmissing-prototypes -Wundef

SRCS      := src/edgemon.c src/procstat.c src/notify.c
HDRS      := src/procstat.h src/notify.h

all: edgemon tests/test_procstat

edgemon: $(SRCS) $(HDRS)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $(SRCS)

tests/test_procstat: tests/test_procstat.c src/procstat.c src/procstat.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ tests/test_procstat.c src/procstat.c -lm

# Unit tests + integration tests against the built binary.
check test: edgemon tests/test_procstat
	cd tests && EDGEMON=$(CURDIR)/edgemon ./run-tests.sh

install: edgemon
	$(INSTALL) -d $(DESTDIR)$(BINDIR) $(DESTDIR)$(MANDIR)/man1
	$(INSTALL) -m 0755 edgemon $(DESTDIR)$(BINDIR)/edgemon
	$(INSTALL) -m 0644 edgemon.1 $(DESTDIR)$(MANDIR)/man1/edgemon.1

install-unit:
	$(INSTALL) -d $(DESTDIR)$(UNITDIR)
	$(INSTALL) -m 0644 edgemon.service $(DESTDIR)$(UNITDIR)/edgemon.service

# Test suite for on-target runs (Yocto ptest).
install-tests: tests/test_procstat
	$(INSTALL) -d $(DESTDIR)$(TESTDIR)/tests
	$(INSTALL) -m 0755 tests/test_procstat tests/run-tests.sh $(DESTDIR)$(TESTDIR)/tests/
	cp -R tests/fixtures $(DESTDIR)$(TESTDIR)/tests/

clean:
	rm -f edgemon tests/test_procstat

.PHONY: all check test install install-unit install-tests clean
