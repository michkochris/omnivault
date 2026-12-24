# ******************************************************************************
# * Filename:    Makefile
# * Author:      <michkochris@gmail.com>
# * Date:        2026-03-04
# * Description: Vamped Dandified Yum (util_dvf) — C89 Low-Level RPM Package Engine
# *              Staged with Layer 0 arch-utils bedrock under layer0/
# * LICENSE:     GPLv3
# ******************************************************************************/

# --- VAMPIRIC NIGHT COLOR DEFINITIONS ---
C_RESET   = \033[0m
C_BOLD    = \033[1m
C_BLOOD   = \033[1;31m
C_CRIMSON = \033[38;5;160m
C_GOTHIC  = \033[1;35m
C_SHADOW  = \033[1;30m
C_GOLD    = \033[1;33m
C_BONE    = \033[1;37m
C_GREEN   = \033[1;32m

# --- COMPILER & FLAGS ---
CC       ?= gcc
AR       = llvm-ar
PREFIX   ?= /usr/local
DESTDIR  ?=
ETCDIR   ?= /etc

SQLITE3_AVAILABLE := $(shell pkg-config --exists sqlite3 2>/dev/null && echo 1 || (echo "int main(){}" | $(CC) -x c - -lsqlite3 -o /dev/null >/dev/null 2>&1 && echo 1 || echo 0))

BASE_CFLAGS = -std=c89 -Wall -Wextra -Wpedantic -Werror -Wno-stringop-truncation -O2 -DNDEBUG -fno-semantic-interposition \
              -D_GNU_SOURCE -D_XOPEN_SOURCE=700 -DUTIL_DVF_STANDALONE_BUILD -I. -Ilayer0

LIBS = -pthread
ifeq ($(SQLITE3_AVAILABLE),1)
  BASE_CFLAGS += -DUTIL_DVF_HAVE_SQLITE3
  LIBS        += -lsqlite3
endif

CFLAGS   := $(BASE_CFLAGS) $(CFLAGS)
SO_FLAGS  = -fPIC -fvisibility=hidden

# --- STAGING DIRECTORY (_install/) ---
INSTALL_DIR = _install
BIN_DIR     = $(INSTALL_DIR)/bin
LIB_DIR     = $(INSTALL_DIR)/lib
INC_DIR     = $(INSTALL_DIR)/include

# --- SOURCES & OBJECTS ---
LAYER0_SOURCES = $(filter-out layer0/utility_md5sums.c, $(wildcard layer0/*.c))
LAYER0_OBJS    = $(LAYER0_SOURCES:.c=.l0.o)

DVF_SOURCES    = util_dvf_cli.c util_dvf_config.c util_dvf_auto.c util_dvf_fsm.c util_dvf_db.c util_dvf_rpm.c
DVF_STD_OBJS   = $(DVF_SOURCES:.c=.o)
DVF_PIC_OBJS   = $(DVF_SOURCES:.c=.pic.o)

ALL_STD_OBJS   = $(DVF_STD_OBJS) $(LAYER0_OBJS)
ALL_PIC_OBJS   = $(DVF_PIC_OBJS) $(LAYER0_OBJS)

APPLETS        = dvf vamp yum dnf rpm

# --- MASTER VAMPIRIC TARGETS ---
.DEFAULT_GOAL := all
.PHONY: all compile binary shared static libutil_dvf util_dvf util-dvf applets clean clean-all install uninstall FORCE

all: shared static util_dvf applets
	@printf "$(C_BLOOD)$(C_BOLD)==> 🦇 [Vamped Dandified Yum] All RPM engine components, libraries & symlinks staged in $(INSTALL_DIR)/!$(C_RESET)\n"

layer0/%.l0.o: layer0/%.c
	@printf "$(C_SHADOW)  CC  [VAMP-L0]  $<$(C_RESET)\n"
	@$(CC) $(CFLAGS) $(SO_FLAGS) -c $< -o $@

%.pic.o: %.c
	@$(CC) $(CFLAGS) $(SO_FLAGS) -c $< -o $@

%.o: %.c
	@printf "$(C_GOTHIC)  CC  [VAMP-STD] $<$(C_RESET)\n"
	@$(CC) $(CFLAGS) -c $< -o $@

$(LIB_DIR)/libutil_dvf.a: $(ALL_STD_OBJS)
	@mkdir -p $(LIB_DIR)
	@printf "$(C_BLOOD)$(C_BOLD)==> [Vampire Forge] Creating static RPM engine library ($@)...$(C_RESET)\n"
	@$(AR) rcs $@ $(ALL_STD_OBJS)

$(LIB_DIR)/libutil_dvf.so: $(ALL_PIC_OBJS)
	@mkdir -p $(LIB_DIR)
	@printf "$(C_BLOOD)$(C_BOLD)==> [Vampire Forge] Linking shared C89 RPM engine library ($@)...$(C_RESET)\n"
	@$(CC) -shared -Wl,-soname,libutil_dvf.so.1 $(ALL_PIC_OBJS) -o $@ $(LIBS)

static: $(LIB_DIR)/libutil_dvf.a
shared: $(LIB_DIR)/libutil_dvf.so
libutil_dvf: static shared
util-dvf: util_dvf

$(BIN_DIR)/util_dvf: $(DVF_STD_OBJS) $(LIB_DIR)/libutil_dvf.a
	@mkdir -p $(BIN_DIR) $(INC_DIR)
	@printf "$(C_BLOOD)$(C_BOLD)==> [Vampire Forge] Linking standalone util_dvf CLI binary ($@)...$(C_RESET)\n"
	@$(CC) $(CFLAGS) $(DVF_STD_OBJS) $(LIB_DIR)/libutil_dvf.a $(LIBS) -o $@
	@cp -f util_dvf_*.h $(INC_DIR)/ 2>/dev/null || true

util_dvf: $(BIN_DIR)/util_dvf

applets: $(BIN_DIR)/util_dvf
	@mkdir -p $(BIN_DIR)
	@printf "$(C_GOLD)==> [Vampire Night] Staging applet symlinks (dvf, vamp, yum, dnf, rpm) inside $(BIN_DIR)/...$(C_RESET)\n"
	@cd $(BIN_DIR) && for applet in $(APPLETS); do ln -sf util_dvf $$applet; done
	@printf "$(C_GREEN)==> Vampiric DVF applet symlinks created successfully in $(BIN_DIR)/.$(C_RESET)\n"

clean:
	@printf "$(C_BLOOD)==> Purging vampiric object files, libraries, and staged artifacts in $(INSTALL_DIR)/...$(C_RESET)\n"
	@rm -rf *.o *.pic.o layer0/*.l0.o *.d libutil_dvf.a libutil_dvf.so util_dvf bin $(INSTALL_DIR)

clean-all: clean

install: all
	@mkdir -p $(DESTDIR)$(PREFIX)/bin $(DESTDIR)$(PREFIX)/lib $(DESTDIR)$(PREFIX)/include/util_dvf $(DESTDIR)$(ETCDIR)/dvf
	@cp -f $(BIN_DIR)/util_dvf $(DESTDIR)$(PREFIX)/bin/util_dvf
	@chmod 755 $(DESTDIR)$(PREFIX)/bin/util_dvf
	@cd $(DESTDIR)$(PREFIX)/bin && for applet in $(APPLETS); do ln -sf util_dvf $$applet; done
	@cp -f $(LIB_DIR)/libutil_dvf.a $(LIB_DIR)/libutil_dvf.so $(DESTDIR)$(PREFIX)/lib/
	@ln -sf libutil_dvf.so $(DESTDIR)$(PREFIX)/lib/libutil_dvf.so.1
	@cp -f util_dvf_*.h $(DESTDIR)$(PREFIX)/include/util_dvf/ 2>/dev/null || true
	@if [ -f dvfconfig ]; then cp -f dvfconfig $(DESTDIR)$(ETCDIR)/dvf/dvfconfig; fi
	@printf "$(C_GREEN)==> Vampiric DVF installation complete under $(PREFIX).$(C_RESET)\n"

uninstall:
	@rm -f $(DESTDIR)$(PREFIX)/bin/util_dvf
	@cd $(DESTDIR)$(PREFIX)/bin && rm -f $(APPLETS)
	@rm -f $(DESTDIR)$(PREFIX)/lib/libutil_dvf.a $(DESTDIR)$(PREFIX)/lib/libutil_dvf.so $(DESTDIR)$(PREFIX)/lib/libutil_dvf.so.1
	@rm -rf $(DESTDIR)$(PREFIX)/include/util_dvf
	@rm -rf $(DESTDIR)$(ETCDIR)/dvf
	@printf "$(C_GREEN)==> Uninstallation complete.$(C_RESET)\n"
