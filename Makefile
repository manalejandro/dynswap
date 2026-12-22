# SPDX-License-Identifier: MIT
#
# dynswap build system.  It only needs a C11 compiler and make.

VERSION       ?= 0.1.0
CC            ?= cc
INSTALL       ?= install
PREFIX        ?= /usr/local
SBINDIR       ?= $(PREFIX)/sbin
LIBDIR        ?= $(PREFIX)/lib
SYSCONFDIR    ?= /etc
LOCALSTATEDIR ?= /var
RUNSTATEDIR   ?= /run
MANDIR        ?= $(PREFIX)/share/man
SYSTEMD_UNIT_DIR ?= $(LIBDIR)/systemd/system
INITDIR       ?= $(SYSCONFDIR)/init.d

BUILD_DIR := build
SRC_DIR   := src
TEST_DIR  := tests

CPPFLAGS += -D_GNU_SOURCE -D_FILE_OFFSET_BITS=64 \
            -DDYNSWAP_VERSION=\"$(VERSION)\" -I$(SRC_DIR)
CFLAGS   ?= -O2 -g
CFLAGS   += -std=c11 -Wall -Wextra -Wpedantic -Wshadow -Wformat=2 \
            -Wstrict-prototypes -Wmissing-prototypes -Wpointer-arith \
            -Wcast-qual -Wwrite-strings -Wundef
LDFLAGS  ?=
LDLIBS   += -lm

LIB_SOURCES := \
	$(SRC_DIR)/log.c \
	$(SRC_DIR)/util.c \
	$(SRC_DIR)/config.c \
	$(SRC_DIR)/proc.c \
	$(SRC_DIR)/monitor.c \
	$(SRC_DIR)/policy.c \
	$(SRC_DIR)/swapfile.c \
	$(SRC_DIR)/pool.c \
	$(SRC_DIR)/metrics.c \
	$(SRC_DIR)/notify.c \
	$(SRC_DIR)/runtime.c \
	$(SRC_DIR)/status.c \
	$(SRC_DIR)/daemon.c

APP_SOURCES := $(SRC_DIR)/main.c

LIB_OBJECTS := $(LIB_SOURCES:$(SRC_DIR)/%.c=$(BUILD_DIR)/%.o)
APP_OBJECTS := $(APP_SOURCES:$(SRC_DIR)/%.c=$(BUILD_DIR)/%.o)
TEST_SOURCES := $(wildcard $(TEST_DIR)/*.c)
TEST_OBJECTS := $(TEST_SOURCES:$(TEST_DIR)/%.c=$(BUILD_DIR)/tests/%.o)

LIBRARY := $(BUILD_DIR)/libdynswap.a
PROGRAM := $(BUILD_DIR)/dynswap
TEST_BINARY := $(BUILD_DIR)/tests/run_tests

.PHONY: all clean distclean test check install uninstall install-systemd \
        install-init install-man install-completion format dist deb deb-arm64 \
        help

all: $(PROGRAM)

$(BUILD_DIR):
	@mkdir -p $@

$(BUILD_DIR)/tests:
	@mkdir -p $@

$(BUILD_DIR)/%.o: $(SRC_DIR)/%.c | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(LIBRARY): $(LIB_OBJECTS)
	$(AR) rcs $@ $^

$(PROGRAM): $(APP_OBJECTS) $(LIBRARY)
	$(CC) $(LDFLAGS) -o $@ $(APP_OBJECTS) $(LIBRARY) $(LDLIBS)

$(BUILD_DIR)/tests/%.o: $(TEST_DIR)/%.c | $(BUILD_DIR)/tests
	$(CC) $(CPPFLAGS) $(CFLAGS) -I$(TEST_DIR) -c $< -o $@

$(TEST_BINARY): $(TEST_OBJECTS) $(LIBRARY)
	$(CC) $(LDFLAGS) -o $@ $(TEST_OBJECTS) $(LIBRARY) $(LDLIBS)

test: $(TEST_BINARY)
	$(TEST_BINARY)

check: test
	@if command -v cppcheck >/dev/null 2>&1; then \
		cppcheck --quiet --enable=warning,performance,portability \
			--suppress=normalCheckLevelMaxBranches \
			--error-exitcode=1 -I$(SRC_DIR) $(SRC_DIR) $(TEST_DIR); \
	else \
		echo "cppcheck not installed; skipping static analysis"; \
	fi

install: all
	$(INSTALL) -d $(DESTDIR)$(SBINDIR)
	$(INSTALL) -m 0755 $(PROGRAM) $(DESTDIR)$(SBINDIR)/dynswap
	$(INSTALL) -d $(DESTDIR)$(SYSCONFDIR)/dynswap
	$(INSTALL) -m 0644 packaging/config/dynswap.conf \
		$(DESTDIR)$(SYSCONFDIR)/dynswap/dynswap.conf.example
	@if [ ! -e "$(DESTDIR)$(SYSCONFDIR)/dynswap/dynswap.conf" ]; then \
		$(INSTALL) -m 0644 packaging/config/dynswap.conf \
			"$(DESTDIR)$(SYSCONFDIR)/dynswap/dynswap.conf"; \
	fi
	$(INSTALL) -d -m 0700 $(DESTDIR)$(LOCALSTATEDIR)/lib/dynswap
	$(INSTALL) -d -m 0755 $(DESTDIR)$(RUNSTATEDIR)/dynswap
	$(MAKE) install-systemd DESTDIR=$(DESTDIR)
	$(MAKE) install-man DESTDIR=$(DESTDIR)
	$(MAKE) install-completion DESTDIR=$(DESTDIR)

install-systemd:
	$(INSTALL) -d $(DESTDIR)$(SYSTEMD_UNIT_DIR)
	sed -e 's|@SBINDIR@|$(SBINDIR)|g' \
	    -e 's|@SYSCONFDIR@|$(SYSCONFDIR)|g' \
	    packaging/systemd/dynswap.service.in > $(BUILD_DIR)/dynswap.service
	$(INSTALL) -m 0644 $(BUILD_DIR)/dynswap.service \
		$(DESTDIR)$(SYSTEMD_UNIT_DIR)/dynswap.service

install-init:
	$(INSTALL) -d $(DESTDIR)$(INITDIR)
	sed -e 's|@SBINDIR@|$(SBINDIR)|g' \
	    -e 's|@SYSCONFDIR@|$(SYSCONFDIR)|g' \
	    packaging/init.d/dynswap.in > $(BUILD_DIR)/dynswap.init
	$(INSTALL) -m 0755 $(BUILD_DIR)/dynswap.init \
		$(DESTDIR)$(INITDIR)/dynswap

install-man:
	$(INSTALL) -d $(DESTDIR)$(MANDIR)/man8 $(DESTDIR)$(MANDIR)/man5
	$(INSTALL) -m 0644 docs/man/dynswap.8 \
		$(DESTDIR)$(MANDIR)/man8/dynswap.8
	$(INSTALL) -m 0644 docs/man/dynswap.conf.5 \
		$(DESTDIR)$(MANDIR)/man5/dynswap.conf.5

install-completion:
	$(INSTALL) -d $(DESTDIR)$(PREFIX)/share/bash-completion/completions
	$(INSTALL) -m 0644 completions/dynswap.bash \
		$(DESTDIR)$(PREFIX)/share/bash-completion/completions/dynswap
	$(INSTALL) -d $(DESTDIR)$(PREFIX)/share/zsh/site-functions
	$(INSTALL) -m 0644 completions/_dynswap \
		$(DESTDIR)$(PREFIX)/share/zsh/site-functions/_dynswap
	$(INSTALL) -d $(DESTDIR)$(PREFIX)/share/fish/vendor_completions.d
	$(INSTALL) -m 0644 completions/dynswap.fish \
		$(DESTDIR)$(PREFIX)/share/fish/vendor_completions.d/dynswap.fish

uninstall:
	rm -f $(DESTDIR)$(SBINDIR)/dynswap
	rm -f $(DESTDIR)$(SYSTEMD_UNIT_DIR)/dynswap.service
	rm -f $(DESTDIR)$(MANDIR)/man8/dynswap.8
	rm -f $(DESTDIR)$(MANDIR)/man5/dynswap.conf.5
	@echo "Configuration and state under $(SYSCONFDIR)/dynswap and $(LOCALSTATEDIR)/lib/dynswap were left untouched."

format:
	@if command -v clang-format >/dev/null 2>&1; then \
		clang-format -i $(LIB_SOURCES) $(APP_SOURCES) $(TEST_SOURCES); \
	else \
		echo "clang-format not installed"; \
	fi

dist:
	git archive --format=tar.gz --prefix=dynswap-$(VERSION)/ \
		-o dynswap-$(VERSION).tar.gz HEAD

deb:
	packaging/debian/build-in-docker.sh linux/amd64

deb-arm64:
	packaging/debian/build-in-docker.sh linux/arm64

clean:
	rm -rf $(BUILD_DIR) dynswap-*.tar.gz
	rm -rf debian/.debhelper debian/tmp debian/dynswap
	rm -f debian/files debian/*.substvars debian/*.debhelper \
		debian/debhelper-build-stamp

distclean: clean
	rm -rf dist

help:
	@echo "Targets:"
	@echo "  all       build $(PROGRAM)"
	@echo "  test      build and run unit tests"
	@echo "  check     run tests and cppcheck (if available)"
	@echo "  install   install binary, config and systemd unit"
	@echo "  deb       build an amd64 .deb with Docker"
	@echo "  deb-arm64 build an arm64 .deb with Docker (needs QEMU)"
	@echo "  clean     remove build artifacts"