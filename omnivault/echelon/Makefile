# ******************************************************************************
# * Filename:    Makefile
# * Author:      <michkochris@gmail.com>
# * Date:        2026-03-04
# * Description: 🪐 Echelon Init System — Solarus (ANSI C89 PID 1) & Titan (C++20 Supervisor)
# *              Zero Symlinks — Every tool in _install/bin/ is a Real Compiled Standalone Executable (Green)
# *              Staged in _install/
# * LICENSE:     GPLv3
# ******************************************************************************/

# --- ECHELON SOLAR FLARE & YELLOW PLANET COLOR DEFINITIONS ---
C_RESET   = \033[0m
C_BOLD    = \033[1m
C_YELLOW  = \033[1;33m
C_ORANGE  = \033[38;5;208m
C_RED     = \033[1;31m
C_GOLD    = \033[38;5;220m

# --- COMPILER & ARCHIVER AUTO-DETECTION ---
ifneq ($(shell command -v clang 2>/dev/null),)
  CC       ?= clang
  CXX      ?= clang++
  AR       ?= llvm-ar
else
  CC       ?= gcc
  CXX      ?= g++
  AR       ?= ar
endif
RANLIB   ?= ranlib
PREFIX   ?= /usr/local
DESTDIR  ?=

STATIC ?= 0
ifeq ($(STATIC),1)
  CC     = musl-gcc
  CXX    = g++ --target=x86_64-linux-musl
  STATIC_FLAGS = -static
else
  STATIC_FLAGS =
endif

CFLAGS   = -std=c89 -Wall -Wextra -O3 -ffunction-sections -fdata-sections -DNDEBUG -D_GNU_SOURCE -D_XOPEN_SOURCE=700 -DECHELON_STANDALONE_INIT -I. $(STATIC_FLAGS)
CXXFLAGS = -std=c++20 -Wall -Wextra -O3 -ffunction-sections -fdata-sections -DNDEBUG -fno-exceptions -fno-rtti -DECHELON_STANDALONE_INIT -I. $(STATIC_FLAGS)
SO_CFLAGS = $(CFLAGS) -fPIC -fvisibility=hidden -DOMNIVAULT_BUILD_SHARED
SO_CXXFLAGS = $(CXXFLAGS) -fPIC -fvisibility=hidden -DOMNIVAULT_BUILD_SHARED
LDFLAGS  = -Wl,--gc-sections $(STATIC_FLAGS)
SO_LDFLAGS = -shared $(LDFLAGS)
LIBS     = -pthread $(STATIC_FLAGS)

# --- STAGING DIRECTORY (_install/) ---
INSTALL_DIR = _install
SBIN_DIR    = $(INSTALL_DIR)/sbin
BIN_DIR     = $(INSTALL_DIR)/bin
LIB_DIR     = $(INSTALL_DIR)/lib
INC_DIR     = $(INSTALL_DIR)/include

# --- PURE INIT & LAYER 0 RESCUE APPLET INVENTORY ---
C_SOURCES   = omni_core.c omni_cli.c omni_solaris.c omni_orbit.c omni_vanguard.c omni_vector.c omni_matrix.c \
              utility_truematter.c utility_rawmatter.c utility_neomatter.c utility_voidmatter.c \
              utility_mirrormatter.c utility_spinmatter.c utility_darkmatter.c utility_fluxmatter.c \
              utility_oddmatter.c utility_submatter.c utility_exomatter.c utility_digestion.c \
              utility_redmatter.c utility_protomatter.c utility_graymatter.c utility_nullmatter.c \
              utility_psychic.c utility_antimatter.c utility_defensive.c utility_utilities.c utility_exec.c utility_host.c \
              utility_config.c utility_state.c utility_stream.c utility_http_fsm.c utility_net.c utility_h2.c utility_h3.c \
              utility_deflate.c utility_xz.c utility_zstd.c utility_cpio.c \
              utility_tri_pkg.c utility_tri_pkg_deb.c utility_tri_pkg_rpm.c utility_tri_pkg_alpm.c utility_tls13.c \
              omni_ipc.c omni_broker.c omni_spawn.c omni_event_loop.c

CXX_SOURCES = omni_nebula.cc omni_pulsar.cc omni_quasar.cc omni_horizon.cc \
              omni_ion.cc omni_titan.cc omni_index.cc omni_tui.cc

C_OBJS      = $(C_SOURCES:.c=.o)
CXX_OBJS    = $(CXX_SOURCES:.cc=.o)

C_PIC_OBJS   = $(C_SOURCES:.c=.pic.o)
CXX_PIC_OBJS = $(CXX_SOURCES:.cc=.pic.o)

TARGET_BIN  = init
LIB_STATIC  = libarchutils.a
LIB_SHARED  = libarchutils.so

# Every tool in bin/ will be a real compiled standalone executable (ZERO symlinks, NO redundant underscore)
STANDALONE_TOOLS = arch-utils deb-pkg rpm-pkg arch-pkg echelon_init service echctl

# --- MASTER TARGETS ---
.DEFAULT_GOAL := all
.PHONY: all banner echelon_init arch-utils libarchutils install-arch-utils install-libarchutils clean clean-all install uninstall FORCE

all:
	@printf "$(C_YELLOW)$(C_BOLD)==============================================================================$(C_RESET)\n"
	@printf "$(C_ORANGE)$(C_BOLD)  🪐 ECHELON — SOLARIS PID 1 & TITAN C++20 SUPERVISOR APEX$(C_RESET)\n"
	@printf "$(C_YELLOW)$(C_BOLD)==============================================================================$(C_RESET)\n"
	@$(MAKE) --no-print-directory $(SBIN_DIR)/$(TARGET_BIN) $(LIB_DIR)/$(LIB_STATIC) $(LIB_DIR)/$(LIB_SHARED)
	@for tool in $(STANDALONE_TOOLS); do \
		$(MAKE) --no-print-directory $(BIN_DIR)/$$tool; \
	done
	@printf "$(C_GOLD)$(C_BOLD)🪐 Echelon Solaris PID 1, Titan Supervisor, and All Standalone Executables staged successfully in _install/!$(C_RESET)\n"

banner:
	@printf "$(C_YELLOW)$(C_BOLD)==============================================================================$(C_RESET)\n"
	@printf "$(C_ORANGE)$(C_BOLD)  🪐 ECHELON — SOLARIS PID 1 & TITAN C++20 SUPERVISOR APEX$(C_RESET)\n"
	@printf "$(C_YELLOW)$(C_BOLD)==============================================================================$(C_RESET)\n"

%.o: %.c
	@printf "$(C_YELLOW)  CC  $<$(C_RESET)\n"
	@$(CC) $(CFLAGS) -c $< -o $@

%.o: %.cc
	@printf "$(C_ORANGE)  CXX $<$(C_RESET)\n"
	@$(CXX) $(CXXFLAGS) -c $< -o $@

%.pic.o: %.c
	@$(CC) $(SO_CFLAGS) -c $< -o $@

%.pic.o: %.cc
	@$(CXX) $(SO_CXXFLAGS) -c $< -o $@

$(SBIN_DIR)/$(TARGET_BIN): $(C_OBJS) $(CXX_OBJS)
	@mkdir -p $(SBIN_DIR) $(BIN_DIR) $(INC_DIR)
	@$(CXX) $(CXXFLAGS) $(LDFLAGS) $(C_OBJS) $(CXX_OBJS) $(LIBS) -o $@
	@if [ -f omnivault.h ]; then cp -f omnivault.h $(INC_DIR)/omnivault.h; fi

$(LIB_DIR)/$(LIB_STATIC): $(C_OBJS) $(CXX_OBJS)
	@mkdir -p $(LIB_DIR)
	@$(AR) rcs $@ $(C_OBJS) $(CXX_OBJS)
	@$(RANLIB) $@

$(LIB_DIR)/$(LIB_SHARED): $(C_PIC_OBJS) $(CXX_PIC_OBJS)
	@mkdir -p $(LIB_DIR)
	@$(CXX) $(SO_LDFLAGS) $(C_PIC_OBJS) $(CXX_PIC_OBJS) $(LIBS) -o $@

# Compile each standalone tool as a real independent compiled executable binary (GREEN)
$(BIN_DIR)/arch-utils $(BIN_DIR)/deb-pkg $(BIN_DIR)/rpm-pkg $(BIN_DIR)/arch-pkg: arch_utils_main.c $(LIB_DIR)/$(LIB_STATIC)
	@mkdir -p $(BIN_DIR)
	@printf "$(C_YELLOW)  LD  $@ (Standalone Executable)$(C_RESET)\n"
	@$(CC) $(CFLAGS) arch_utils_main.c $(LIB_DIR)/$(LIB_STATIC) $(LIBS) -o $@

$(BIN_DIR)/echelon_init $(BIN_DIR)/service $(BIN_DIR)/echctl: $(SBIN_DIR)/$(TARGET_BIN)
	@mkdir -p $(BIN_DIR)
	@cp -f $(SBIN_DIR)/init $@
	@chmod 755 $@

echelon_init: $(SBIN_DIR)/$(TARGET_BIN) $(LIB_DIR)/$(LIB_STATIC) $(LIB_DIR)/$(LIB_SHARED)

libarchutils: echelon_init
	@printf "$(C_GOLD)🪐 Layer 0/1 arch-utils static & shared libraries active under _install/lib/!$(C_RESET)\n"

install-libarchutils: libarchutils
	@mkdir -p $(DESTDIR)$(PREFIX)/lib $(DESTDIR)$(PREFIX)/include
	@cp -f $(LIB_DIR)/$(LIB_STATIC) $(DESTDIR)$(PREFIX)/lib/
	@cp -f $(LIB_DIR)/$(LIB_SHARED) $(DESTDIR)$(PREFIX)/lib/
	@if [ -f $(INC_DIR)/omnivault.h ]; then cp -f $(INC_DIR)/omnivault.h $(DESTDIR)$(PREFIX)/include/omnivault.h; fi
	@printf "$(C_GOLD)🪐 Master libarchutils library & omnivault.h installed under $(PREFIX).$(C_RESET)\n"

arch-utils: $(BIN_DIR)/arch-utils
	@printf "$(C_GOLD)🪐 Real Arch-Utils standalone executable active under _install/bin/arch-utils (GREEN)!$(C_RESET)\n"

install-arch-utils: install
	@mkdir -p $(DESTDIR)$(PREFIX)/bin
	@for tool in $(STANDALONE_TOOLS); do \
		cp -f $(BIN_DIR)/$$tool $(DESTDIR)$(PREFIX)/bin/$$tool; \
		chmod 755 $(DESTDIR)$(PREFIX)/bin/$$tool; \
	done
	@printf "$(C_GOLD)🪐 All standalone executables installed successfully!$(C_RESET)\n"

clean:
	@printf "$(C_RED)🪐 Purging Echelon solar core and Arch-Utils objects and libraries...$(C_RESET)\n"
	@rm -rf *.o *.pic.o *.d bin $(INSTALL_DIR)

clean-all: clean

install: all
	@mkdir -p $(DESTDIR)/sbin $(DESTDIR)$(PREFIX)/bin $(DESTDIR)$(PREFIX)/lib $(DESTDIR)$(PREFIX)/include
	@cp -f $(SBIN_DIR)/init $(DESTDIR)/sbin/init
	@cp -f $(SBIN_DIR)/init $(DESTDIR)/sbin/echelond
	@chmod 755 $(DESTDIR)/sbin/init $(DESTDIR)/sbin/echelond
	@for tool in $(STANDALONE_TOOLS); do \
		cp -f $(BIN_DIR)/$$tool $(DESTDIR)$(PREFIX)/bin/$$tool; \
		chmod 755 $(DESTDIR)$(PREFIX)/bin/$$tool; \
	done
	@cp -f $(LIB_DIR)/$(LIB_STATIC) $(DESTDIR)$(PREFIX)/lib/
	@cp -f $(LIB_DIR)/$(LIB_SHARED) $(DESTDIR)$(PREFIX)/lib/
	@if [ -f $(INC_DIR)/omnivault.h ]; then cp -f $(INC_DIR)/omnivault.h $(DESTDIR)$(PREFIX)/include/omnivault.h; fi
	@printf "$(C_GOLD)🪐 Echelon PID 1 & Standalone Executables master installation complete!$(C_RESET)\n"

uninstall:
	@rm -f $(DESTDIR)/sbin/init $(DESTDIR)/sbin/echelond
	@for tool in $(STANDALONE_TOOLS); do \
		rm -f $(DESTDIR)$(PREFIX)/bin/$$tool; \
	done
	@rm -f $(DESTDIR)$(PREFIX)/lib/$(LIB_STATIC) $(DESTDIR)$(PREFIX)/lib/$(LIB_SHARED) $(DESTDIR)$(PREFIX)/include/omnivault.h
	@printf "$(C_RED)Uninstallation complete.$(C_RESET)\n"
