# ==============================================================================
# OMNIVAULT / UPPER ECHELON — INDEPENDENT MASTER MAKEFILE
# Clang-Only LTO Pipeline | Side-by-Side Dashboard | Staged in _install/
# ==============================================================================

# --- COLOR DEFINITIONS ---
C_RESET   = \033[0m
C_BOLD    = \033[1m
C_CYAN    = \033[1;36m
C_GREEN   = \033[1;32m
C_YELLOW  = \033[1;33m
C_BLUE    = \033[1;34m
C_PURPLE  = \033[1;35m
C_RED     = \033[1;31m

# --- COMPILER & LINKER CONFIGURATION ---
CC      = gcc
CXX     = g++
LD      = gcc -fuse-ld=bfd

# --- INTELLIGENT CLANG-ONLY TOOLCHAIN ENFORCEMENT ---

# --- BUILD SWITCHES ---
STATIC ?= 0
DEBUG  ?= 0
PGO    ?= 0

ifeq ($(DEBUG),1)
  OPT_FLAGS = -g -O0 -DDEBUG
else
  OPT_FLAGS = -O3 -DNDEBUG -fno-semantic-interposition
endif

ifeq ($(STATIC),1)
  CC      = musl-gcc
  CXX     = g++ --target=x86_64-linux-musl
  STATIC_FLAGS = -static
else
  STATIC_FLAGS =
endif

# PGO profile flags
ifeq ($(PGO),generate)
  PGO_FLAGS = -fprofile-instr-generate
else ifeq ($(PGO),use)
  PGO_FLAGS = -fprofile-instr-use=omni.profdata
else
  PGO_FLAGS =
endif

# Compression libraries integration
LIBS = -lz -llzma -lzstd

CFLAGS  = -std=c89 -Wall -Wextra $(OPT_FLAGS) -flto $(STATIC_FLAGS) $(PGO_FLAGS) -DRUNEPKG_HAVE_ZLIB -DRUNEPKG_HAVE_LZMA -DRUNEPKG_HAVE_ZSTD  -D_GNU_SOURCE -D_XOPEN_SOURCE=700
CXXFLAGS= -std=c++20 -Wall -Wextra $(OPT_FLAGS) -fno-exceptions -fno-rtti -flto $(STATIC_FLAGS) $(PGO_FLAGS)
LDFLAGS = -flto $(STATIC_FLAGS) $(PGO_FLAGS) $(LIBS)

# Shared library build flags
SO_CFLAGS  = $(CFLAGS) -fPIC -fvisibility=hidden -DOMNIVAULT_BUILD_SHARED
SO_CXXFLAGS= $(CXXFLAGS) -fPIC -fvisibility=hidden -DOMNIVAULT_BUILD_SHARED
SO_LDFLAGS = $(LDFLAGS) -shared

# --- STAGING DIRECTORY (_install/) ---
INSTALL_DIR    = _install
BIN_DIR        = $(INSTALL_DIR)/bin
STANDALONE_DIR = $(INSTALL_DIR)/standalone
LIB_DIR        = $(INSTALL_DIR)/lib
INC_DIR        = $(INSTALL_DIR)/include

# --- SOURCE FILE INVENTORY (100% FLAT SCI-FI OUTER SPACE NAMING) ---
C_SOURCES   = omni_core.c omni_cli.c omni_solaris.c omni_orbit.c omni_vanguard.c omni_vector.c omni_matrix.c \
              utility_truematter.c utility_rawmatter.c utility_neomatter.c utility_voidmatter.c \
              utility_mirrormatter.c utility_spinmatter.c utility_darkmatter.c utility_fluxmatter.c \
              utility_oddmatter.c utility_submatter.c utility_exomatter.c utility_digestion.c \
              utility_redmatter.c utility_protomatter.c utility_graymatter.c utility_nullmatter.c \
              utility_psychic.c utility_antimatter.c utility_defensive.c utility_utilities.c \
              omni_config.c utility_host.c omni_storage.c utility_hashtable.c utility_package.c \
              omni_completion.c omni_state.c runepkg_handle.c runepkg_crypto.c runepkg_install.c runepkg_cli.c \
              util_dvf_cli.c util_dvf_auto.c util_dvf_config.c util_dvf_db.c util_dvf_fsm.c util_dvf_rpm.c \
              omni_ipc.c omni_broker.c omni_spawn.c omni_event_loop.c \
              omni_beacon.c omni_http_fsm.c omni_stream.c

CXX_SOURCES = omni_nebula.cc omni_pulsar.cc omni_quasar.cc omni_horizon.cc \
              omni_ion.cc omni_titan.cc omni_index.cc omni_tui.cc

C_OBJS      = $(C_SOURCES:.c=.o)
CXX_OBJS    = $(CXX_SOURCES:.cc=.o)

SO_C_OBJS   = $(C_SOURCES:.c=.so.o)
SO_CXX_OBJS = $(CXX_SOURCES:.cc=.so.o)

APPLETS     = init omnid mount umount insmod rmmod modprobe kill nice \
              cat cp mv rm mkdir touch ls dd sanitize ln chmod chown readlink \
              md5sum sha256sum tar ar gzip gunzip zcat xz unxz xzcat zstd unzstd zstdcat \
              sh omniash grep egrep fgrep sed vi less more ping wget httpd service tui tictactoe \
              runepkg util_dvf arch_utils

TARGET_BIN  = omnivault
TARGET_SO   = libomnivault.so
PREFIX     ?= /usr/local

# --- MASTER BUILD TARGETS ---
.compile.stamp: $(C_SOURCES) $(CXX_SOURCES) $(wildcard *.h)
	@CC="$(CC)" CXX="$(CXX)" CFLAGS="$(CFLAGS)" CXXFLAGS="$(CXXFLAGS)" SO_CFLAGS="$(SO_CFLAGS)" SO_CXXFLAGS="$(SO_CXXFLAGS)" bash ./omni_build_columns.sh
	@touch .compile.stamp

compile: .compile.stamp

$(BIN_DIR)/$(TARGET_BIN): .compile.stamp
	@mkdir -p $(BIN_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> Linking master multi-call binary ($(TARGET_BIN))...$(C_RESET)\n"
	@$(CXX) $(LDFLAGS) $(C_OBJS) $(CXX_OBJS) -o $(BIN_DIR)/$(TARGET_BIN) $(LIBS)

binary: $(BIN_DIR)/$(TARGET_BIN)

$(LIB_DIR)/$(TARGET_SO): .compile.stamp
	@mkdir -p $(LIB_DIR) $(INC_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> Linking shared systems library ($(TARGET_SO))...$(C_RESET)\n"
	@$(CXX) $(SO_LDFLAGS) $(SO_C_OBJS) $(SO_CXX_OBJS) -o $(LIB_DIR)/$(TARGET_SO) $(LIBS)
	@cp -f omnivault.h $(INC_DIR)/omnivault.h

shared: $(LIB_DIR)/$(TARGET_SO)

applets-links: $(BIN_DIR)/$(TARGET_BIN) $(LIB_DIR)/$(TARGET_SO)
	@mkdir -p $(BIN_DIR)
	@printf "$(C_YELLOW)==> Generating standalone applet symlinks inside $(BIN_DIR)/...$(C_RESET)\n"
	@cd $(BIN_DIR) && \
	 rm -f $(APPLETS) && \
	 for applet in $(APPLETS); do \
		ln -sf omnivault $$applet; \
	 done
	@printf "$(C_GREEN)==> Standalone applet symlinks created successfully in $(BIN_DIR)/.$(C_RESET)\n"

applets: applets-links

standalone-execs: .compile.stamp applets-links
	@mkdir -p $(STANDALONE_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> Compiling individual standalone applet executables into $(STANDALONE_DIR)/...$(C_RESET)\n"
	@for applet in $(APPLETS); do \
		printf "$(C_BLUE)  BUILD  standalone binary -> $$applet$(C_RESET)\n"; \
		$(CXX) $(CXXFLAGS) $(LDFLAGS) $(C_OBJS) $(CXX_OBJS) -o $(STANDALONE_DIR)/$$applet $(LIBS); \
	done
	@printf "$(C_GREEN)==> Standalone applet executables staged successfully in $(STANDALONE_DIR)/.$(C_RESET)\n"

standalone: standalone-execs

all: binary shared applets-links standalone-execs
	@printf "$(C_GREEN)$(C_BOLD)==> [Sci-Fi Sovereign] Full Omnivault Suite Built & Staged Successfully in $(INSTALL_DIR)/!$(C_RESET)\n"

# --- CLANG PGO (PROFILE-GUIDED OPTIMIZATION) TARGET ---
pgo:
	@printf "$(C_CYAN)$(C_BOLD)==> [PGO Stage 1] Building with instrumentation (-fprofile-instr-generate)...$(C_RESET)\n"
	@$(MAKE) --no-print-directory clean-all
	@$(MAKE) --no-print-directory PGO=generate all
	@printf "$(C_YELLOW)==> [PGO Stage 2] Running representative workloads to collect profile data...$(C_RESET)\n"
	@LLVM_PROFILE_FILE="$(BIN_DIR)/default.profraw" $(BIN_DIR)/omnivault --version || true
	@LLVM_PROFILE_FILE="$(BIN_DIR)/default.profraw" $(BIN_DIR)/omnivault service list || true
	@printf "$(C_CYAN)==> [PGO Stage 3] Merging raw profiles into omni.profdata...$(C_RESET)\n"
	@llvm-profdata merge -output=omni.profdata $(BIN_DIR)/default.profraw
	@rm -f $(BIN_DIR)/default.profraw
	@printf "$(C_CYAN)==> [PGO Stage 4] Rebuilding with PGO profile optimization (-fprofile-instr-use)...$(C_RESET)\n"
	@$(MAKE) --no-print-directory clean-all
	@$(MAKE) --no-print-directory PGO=use all
	@printf "$(C_GREEN)==> [Nitrous Oxide NOS] PGO Optimization Pipeline Complete!$(C_RESET)\n"

# --- LLVM BOLT BINARY REORDERING TARGET ---
bolt: $(BIN_DIR)/$(TARGET_BIN)
	@printf "$(C_CYAN)==> Running LLVM BOLT binary reordering analysis...$(C_RESET)\n"
	@if command -v llvm-bolt >/dev/null 2>&1; then \
		llvm-bolt $(BIN_DIR)/$(TARGET_BIN) -o $(BIN_DIR)/omnivault.bolt --reorder-blocks=cache --reorder-functions=hfsort; \
		printf "$(C_GREEN)==> LLVM BOLT optimization complete!$(C_RESET)\n"; \
	else \
		printf "$(C_YELLOW)==> llvm-bolt not found. Install llvm package for BOLT binary reordering.$(C_RESET)\n"; \
	fi

# --- CLANG STATIC ANALYSIS TARGET ---
analyze:
	@printf "$(C_CYAN)==> Running Clang Static Analysis (scan-build) across all modules...$(C_RESET)\n"
	scan-build --use-cc=clang --use-c++=clang++ $(MAKE) clean-all all
	@printf "$(C_GREEN)==> Static analysis inspection complete!$(C_RESET)\n"

# --- OBJECT COMPILATION RULES ---
%.o: %.c
	@# Handled by omni_build_columns.sh dashboard

%.o: %.cc
	@# Handled by omni_build_columns.sh dashboard

%.so.o: %.c
	@# Handled by omni_build_columns.sh dashboard

%.so.o: %.cc
	@# Handled by omni_build_columns.sh dashboard

# --- CLEANUP & UNINSTALL TARGETS ---
clean:
	@printf "$(C_YELLOW)==> Cleaning intermediate object files (*.o, *.so.o, *.d, build_qemu/)...$(C_RESET)\n"
	@rm -rf *.o *.so.o *.a *.d .compile.stamp build_qemu

clean-all:
	@printf "$(C_RED)==> Deep cleaning all intermediates, build_qemu/, and staging directory ($(INSTALL_DIR)/)...$(C_RESET)\n"
	@rm -rf $(INSTALL_DIR) build_qemu *.o *.so.o *.a *.d *.profdata .compile.stamp omnivault libomnivault.so omni.profdata $(BIN_DIR)/default.profraw

PREFIX ?= /usr

install: all
	@printf "$(C_BLUE)==> Installing Omnivault binaries and libraries to $(PREFIX)...$(C_RESET)\n"
	@mkdir -p $(PREFIX)/bin $(PREFIX)/lib $(PREFIX)/include
	@if [ -f $(BIN_DIR)/omnivault ]; then cp -f $(BIN_DIR)/omnivault $(PREFIX)/bin/omnivault && chmod 755 $(PREFIX)/bin/omnivault; fi
	@if [ -f $(LIB_DIR)/libomnivault.so ]; then cp -f $(LIB_DIR)/libomnivault.so $(PREFIX)/lib/libomnivault.so && chmod 755 $(PREFIX)/lib/libomnivault.so; fi
	@if [ -f omni_bridge.h ]; then cp -f omni_bridge.h $(PREFIX)/include/omni_bridge.h && chmod 644 $(PREFIX)/include/omni_bridge.h; fi
	@printf "$(C_GREEN)==> Omnivault installation complete!$(C_RESET)\n"

uninstall:
	@printf "$(C_RED)==> Removing installed Omnivault binaries and libraries from $(PREFIX)...$(C_RESET)\n"
	@rm -f $(PREFIX)/bin/omnivault
	@rm -f $(PREFIX)/lib/libomnivault.so
	@rm -f $(PREFIX)/include/omni_bridge.h
	@printf "$(C_GREEN)==> Uninstallation complete.$(C_RESET)\n"

.PHONY: all compile binary shared applets applets-links standalone standalone-execs pgo bolt analyze clean clean-all install uninstall
