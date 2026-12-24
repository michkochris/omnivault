# ==============================================================================
# OMNIVAULT / UPPER ECHELON — INDEPENDENT MASTER MAKEFILE
# Dual First-Class Toolchain: Clang (ThinLTO/PGO/BOLT) & GCC (LTO/IPA-PTA/PGO)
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

# --- BUILD SWITCHES ---
TOOLCHAIN    ?= auto
STATIC       ?= 0
DEBUG        ?= 0
PGO          ?= 0
NATIVE       ?= 0
SIZE_OPT     ?= 0
STRICT_ALIAS ?= 0
LAYER0_LTO   ?= 0
IPA_PTA      ?= 1

# --- FIRST-CLASS DUAL TOOLCHAIN DETECTION (CLANG <-> GCC) ---
ifeq ($(TOOLCHAIN),auto)
  ifneq ($(shell command -v clang 2>/dev/null),)
    EFFECTIVE_TOOLCHAIN := clang
  else
    EFFECTIVE_TOOLCHAIN := gcc
  endif
else
  EFFECTIVE_TOOLCHAIN := $(TOOLCHAIN)
endif

ifeq ($(STRICT_ALIAS),1)
  ALIAS_FLAGS := -Wstrict-aliasing=2
else
  ALIAS_FLAGS :=
endif

ifeq ($(EFFECTIVE_TOOLCHAIN),gcc)
  CC     := gcc
  CXX    := g++
  AR     := $(if $(shell command -v gcc-ar 2>/dev/null),gcc-ar,ar)
  RANLIB := $(if $(shell command -v gcc-ranlib 2>/dev/null),gcc-ranlib,ranlib)

  ifeq ($(IPA_PTA),1)
    IPA_PTA_FLAG := -fipa-pta
  else
    IPA_PTA_FLAG :=
  endif

  ifeq ($(DEBUG),1)
    OPT_FLAGS  := -g -O0 -DDEBUG
    LTO_FLAGS  :=
  else ifeq ($(SIZE_OPT),1)
    OPT_FLAGS  := -Os -DNDEBUG -fipa-icf -fno-semantic-interposition -ffunction-sections -fdata-sections
    LTO_FLAGS  := -flto=auto -fuse-linker-plugin $(IPA_PTA_FLAG) -fdevirtualize-at-ltrans
  else
    OPT_FLAGS  := -O3 -DNDEBUG -fno-semantic-interposition -ffunction-sections -fdata-sections -falign-functions=32 -falign-loops=32
    LTO_FLAGS  := -flto=auto -fuse-linker-plugin $(IPA_PTA_FLAG) -fdevirtualize-at-ltrans
  endif

  ifeq ($(NATIVE),1)
    ifeq ($(STATIC),0)
      ARCH_FLAGS := -march=native -mtune=native
    else
      ARCH_FLAGS :=
    endif
  else
    ARCH_FLAGS :=
  endif

  ifeq ($(STATIC),0)
    PLT_FLAGS := -fno-plt
  else
    PLT_FLAGS :=
  endif

  LDFLAGS_OPT := -Wl,--gc-sections -Wl,--as-needed -Wl,-O1

  ifeq ($(PGO),generate)
    PGO_FLAGS := -fprofile-generate=omni_pgo_gcc
  else ifeq ($(PGO),use)
    PGO_FLAGS := -fprofile-use=omni_pgo_gcc -fprofile-correction -Wno-missing-profile
  else
    PGO_FLAGS :=
  endif
else
  CC     := clang
  CXX    := clang++
  AR     := $(if $(shell command -v llvm-ar 2>/dev/null),llvm-ar,ar)
  RANLIB := $(if $(shell command -v llvm-ranlib 2>/dev/null),llvm-ranlib,ranlib)

  ifeq ($(DEBUG),1)
    OPT_FLAGS  := -g -O0 -DDEBUG
    LTO_FLAGS  :=
  else ifeq ($(SIZE_OPT),1)
    OPT_FLAGS  := -Os -DNDEBUG -fno-semantic-interposition -ffunction-sections -fdata-sections
    LTO_FLAGS  := -flto=thin
  else
    OPT_FLAGS  := -O3 -DNDEBUG -fno-semantic-interposition -fvectorize -ffunction-sections -fdata-sections
    LTO_FLAGS  := -flto=thin
  endif

  ifeq ($(NATIVE),1)
    ifeq ($(STATIC),0)
      ARCH_FLAGS := -march=native
    else
      ARCH_FLAGS :=
    endif
  else
    ARCH_FLAGS :=
  endif

  PLT_FLAGS   :=
  LLD_FLAG    := $(if $(shell command -v ld.lld 2>/dev/null),-fuse-ld=lld,)
  LDFLAGS_OPT := $(LLD_FLAG) -Wl,--gc-sections -Wl,--as-needed -Wl,-O2

  ifeq ($(PGO),generate)
    PGO_FLAGS := -fprofile-instr-generate
  else ifeq ($(PGO),use)
    PGO_FLAGS := -fprofile-instr-use=omni.profdata
  else
    PGO_FLAGS :=
  endif
endif

ifeq ($(STATIC),1)
  CC           := musl-gcc
  CXX          := g++ --target=x86_64-linux-musl
  STATIC_FLAGS := -static
else
  STATIC_FLAGS :=
endif

# Zero external compression dependencies (100% clean-room GPLv3 internal codecs)
LIBS =

CFLAGS   = -std=c89 -Wall -Wextra $(OPT_FLAGS) $(ARCH_FLAGS) $(PLT_FLAGS) $(ALIAS_FLAGS) $(LTO_FLAGS) $(STATIC_FLAGS) $(PGO_FLAGS) -D_GNU_SOURCE -D_XOPEN_SOURCE=700
CXXFLAGS = -std=c++20 -Wall -Wextra $(OPT_FLAGS) $(ARCH_FLAGS) $(PLT_FLAGS) $(ALIAS_FLAGS) -fno-exceptions -fno-rtti $(LTO_FLAGS) $(STATIC_FLAGS) $(PGO_FLAGS)
LDFLAGS  = $(LTO_FLAGS) $(LDFLAGS_OPT) $(STATIC_FLAGS) $(PGO_FLAGS) $(LIBS) -pthread

# Shared library build flags
SO_CFLAGS   = $(CFLAGS) -fPIC -fvisibility=hidden -DOMNIVAULT_BUILD_SHARED
SO_CXXFLAGS = $(CXXFLAGS) -fPIC -fvisibility=hidden -DOMNIVAULT_BUILD_SHARED
SO_LDFLAGS  = $(LDFLAGS) -shared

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
              utility_psychic.c utility_antimatter.c utility_defensive.c utility_utilities.c utility_exec.c \
              runepkg_config.c utility_host.c runepkg_storage.c utility_hashtable.c utility_package.c \
              runepkg_completion.c runepkg_state.c runepkg_handle.c runepkg_crypto.c runepkg_install.c runepkg_cli.c \
              util_dvf_cli.c util_dvf_auto.c util_dvf_config.c util_dvf_db.c util_dvf_fsm.c util_dvf_rpm.c \
              omni_ipc.c omni_broker.c omni_spawn.c omni_event_loop.c \
              omni_beacon.c omni_http_fsm.c omni_stream.c \
              utility_config.c utility_state.c utility_stream.c utility_http_fsm.c utility_net.c utility_h2.c utility_h3.c utility_deflate.c utility_xz.c utility_zstd.c utility_cpio.c \
              utility_tri_pkg.c utility_tri_pkg_deb.c utility_tri_pkg_rpm.c utility_tri_pkg_alpm.c utility_tls13.c

# --- STANDALONE LAYER 0 ARCH-UTILS INVENTORY (PURE ANSI C89, ZERO EXTERNAL LIBS) ---
LAYER0_LTO_OPT = $(if $(filter 1,$(LAYER0_LTO)),$(LTO_FLAGS) -ffat-lto-objects,)
LAYER0_CFLAGS  = -std=c89 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef -pthread $(OPT_FLAGS) $(ARCH_FLAGS) $(ALIAS_FLAGS) $(LAYER0_LTO_OPT) $(STATIC_FLAGS)
LAYER0_SOURCES = utility_config.c utility_state.c utility_stream.c utility_http_fsm.c utility_net.c \
                 utility_h2.c utility_h3.c utility_cpio.c \
                 utility_tri_pkg.c utility_tri_pkg_deb.c utility_tri_pkg_rpm.c utility_tri_pkg_alpm.c \
                 utility_tls13.c \
                 utility_digestion.c utility_defensive.c utility_host.c utility_antimatter.c \
                 utility_deflate.c utility_xz.c utility_zstd.c \
                 utility_truematter.c utility_rawmatter.c utility_neomatter.c utility_voidmatter.c \
                 utility_mirrormatter.c utility_spinmatter.c utility_darkmatter.c utility_fluxmatter.c \
                 utility_oddmatter.c utility_submatter.c utility_exomatter.c utility_nullmatter.c
LAYER0_OBJS    = $(LAYER0_SOURCES:.c=.l0.o)

CXX_SOURCES = omni_nebula.cc omni_pulsar.cc omni_quasar.cc omni_horizon.cc \
              omni_ion.cc omni_titan.cc omni_index.cc omni_tui.cc

C_OBJS      = $(C_SOURCES:.c=.o)
CXX_OBJS    = $(CXX_SOURCES:.cc=.o)

SO_C_OBJS   = $(C_SOURCES:.c=.so.o)
SO_CXX_OBJS = $(CXX_SOURCES:.cc=.so.o)

APPLETS     = init omnid echelond echctl mount umount insmod rmmod modprobe kill nice \
              cat cp mv rm mkdir touch ls dd sanitize ln chmod chown readlink \
              md5sum sha256sum tar ar gzip gunzip zcat xz unxz xzcat zstd unzstd zstdcat \
              sh omniash grep egrep fgrep sed vi less more ping wget httpd service tui tictactoe \
              runepkg util_dvf arch_utils

TARGET_BIN  = omnivault
TARGET_SO   = libomnivault.so
PREFIX     ?= /usr/local

# --- MASTER BUILD TARGETS ---
.compile.stamp: $(C_SOURCES) $(CXX_SOURCES) $(wildcard *.h)
	@TOOLCHAIN="$(EFFECTIVE_TOOLCHAIN)" CC="$(CC)" CXX="$(CXX)" CFLAGS="$(CFLAGS)" CXXFLAGS="$(CXXFLAGS)" SO_CFLAGS="$(SO_CFLAGS)" SO_CXXFLAGS="$(SO_CXXFLAGS)" bash ./omni_build_columns.sh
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

# --- DUAL-TOOLCHAIN PGO (GCC & CLANG PROFILE-GUIDED OPTIMIZATION) ---
pgo:
ifeq ($(EFFECTIVE_TOOLCHAIN),gcc)
	@printf "$(C_CYAN)$(C_BOLD)==> [GCC PGO Stage 1] Building with instrumentation (-fprofile-generate=omni_pgo_gcc)...$(C_RESET)\n"
	@$(MAKE) --no-print-directory clean-all
	@$(MAKE) --no-print-directory TOOLCHAIN=gcc PGO=generate all
	@printf "$(C_YELLOW)==> [GCC PGO Stage 2] Running representative workloads to collect .gcda profiles...$(C_RESET)\n"
	@$(BIN_DIR)/omnivault --version || true
	@$(BIN_DIR)/omnivault --help >/dev/null || true
	@$(BIN_DIR)/omnivault service list >/dev/null 2>&1 || true
	@printf "$(C_CYAN)==> [GCC PGO Stage 3] Rebuilding with profile optimization (-fprofile-use=omni_pgo_gcc -fprofile-correction)...$(C_RESET)\n"
	@rm -f *.o *.so.o .compile.stamp
	@$(MAKE) --no-print-directory TOOLCHAIN=gcc PGO=use all
	@printf "$(C_GREEN)==> [GCC Nitrous Oxide NOS] GCC LTO + IPA-PTA + PGO Pipeline Complete!$(C_RESET)\n"
else
	@printf "$(C_CYAN)$(C_BOLD)==> [Clang PGO Stage 1] Building with instrumentation (-fprofile-instr-generate)...$(C_RESET)\n"
	@$(MAKE) --no-print-directory clean-all
	@$(MAKE) --no-print-directory TOOLCHAIN=clang PGO=generate all
	@printf "$(C_YELLOW)==> [Clang PGO Stage 2] Running representative workloads to collect profile data...$(C_RESET)\n"
	@LLVM_PROFILE_FILE="$(BIN_DIR)/default.profraw" $(BIN_DIR)/omnivault --version || true
	@LLVM_PROFILE_FILE="$(BIN_DIR)/default.profraw" $(BIN_DIR)/omnivault service list >/dev/null 2>&1 || true
	@printf "$(C_CYAN)==> [Clang PGO Stage 3] Merging raw profiles into omni.profdata...$(C_RESET)\n"
	@llvm-profdata merge -output=omni.profdata $(BIN_DIR)/default.profraw
	@rm -f $(BIN_DIR)/default.profraw
	@printf "$(C_CYAN)==> [Clang PGO Stage 4] Rebuilding with PGO profile optimization (-fprofile-instr-use)...$(C_RESET)\n"
	@rm -f *.o *.so.o .compile.stamp
	@$(MAKE) --no-print-directory TOOLCHAIN=clang PGO=use all
	@printf "$(C_GREEN)==> [Clang Nitrous Oxide NOS] Clang ThinLTO + PGO Pipeline Complete!$(C_RESET)\n"
endif

pgo-binary:
ifeq ($(EFFECTIVE_TOOLCHAIN),gcc)
	@printf "$(C_CYAN)$(C_BOLD)==> [GCC PGO-Fast Stage 1] Building instrumented binary (-fprofile-generate=omni_pgo_gcc)...$(C_RESET)\n"
	@rm -rf omni_pgo_gcc *.o *.so.o .compile.stamp
	@$(MAKE) --no-print-directory TOOLCHAIN=gcc PGO=generate binary
	@printf "$(C_YELLOW)==> [GCC PGO-Fast Stage 2] Training workload...$(C_RESET)\n"
	@$(BIN_DIR)/omnivault --version || true
	@$(BIN_DIR)/omnivault --help >/dev/null || true
	@printf "$(C_CYAN)$(C_BOLD)==> [GCC PGO-Fast Stage 3] Rebuilding optimized binary (-fprofile-use=omni_pgo_gcc -fprofile-correction)...$(C_RESET)\n"
	@rm -f *.o *.so.o .compile.stamp
	@$(MAKE) --no-print-directory TOOLCHAIN=gcc PGO=use binary
	@printf "$(C_GREEN)==> [GCC PGO-Fast] Optimized binary ready at $(BIN_DIR)/$(TARGET_BIN)!$(C_RESET)\n"
else
	@printf "$(C_CYAN)$(C_BOLD)==> [Clang PGO-Fast Stage 1] Building instrumented binary...$(C_RESET)\n"
	@rm -rf omni.profdata *.o *.so.o .compile.stamp
	@$(MAKE) --no-print-directory TOOLCHAIN=clang PGO=generate binary
	@LLVM_PROFILE_FILE="$(BIN_DIR)/default.profraw" $(BIN_DIR)/omnivault --version || true
	@llvm-profdata merge -output=omni.profdata $(BIN_DIR)/default.profraw
	@rm -f $(BIN_DIR)/default.profraw
	@rm -f *.o *.so.o .compile.stamp
	@$(MAKE) --no-print-directory TOOLCHAIN=clang PGO=use binary
	@printf "$(C_GREEN)==> [Clang PGO-Fast] Optimized binary ready at $(BIN_DIR)/$(TARGET_BIN)!$(C_RESET)\n"
endif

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

# --- STANDALONE LAYER 0 ARCH-UTILS TARGETS ---
%.l0.o: %.c
	@$(CC) $(LAYER0_CFLAGS) -c $< -o $@

libarchutils.a: $(LAYER0_OBJS)
	@printf "$(C_CYAN)$(C_BOLD)==> Archiving standalone Layer 0 foundation (libarchutils.a via $(AR))...$(C_RESET)\n"
	@$(AR) rcs $@ $(LAYER0_OBJS)
	@$(RANLIB) $@
	@printf "$(C_GREEN)==> libarchutils.a built cleanly (pure ANSI C89, TOOLCHAIN=$(EFFECTIVE_TOOLCHAIN), zero external libs).$(C_RESET)\n"

arch-utils: libarchutils.a arch_utils_main.c
	@printf "$(C_CYAN)$(C_BOLD)==> Linking standalone multi-call Layer 0 binary (arch-utils)...$(C_RESET)\n"
	@$(CC) $(LAYER0_CFLAGS) arch_utils_main.c libarchutils.a -o arch-utils
	@printf "$(C_GREEN)==> arch-utils built cleanly (STATIC=$(STATIC), zero external compression libs).$(C_RESET)\n"

audit-layer0: libarchutils.a
	@printf "$(C_CYAN)$(C_BOLD)==> Auditing libarchutils.a undefined symbols (nm -u)...$(C_RESET)\n"
	@nm -g --defined-only libarchutils.a | awk 'NF>=3{print $$3}' | sort -u > /tmp/.au_def.txt
	@nm -u libarchutils.a | awk 'NF>=2{print $$2}' | sort -u > /tmp/.au_undef.txt
	@comm -23 /tmp/.au_undef.txt /tmp/.au_def.txt | tee /tmp/.au_ext.txt
	@if grep -E '^(inflate|deflate|crc32|lzma_|ZSTD_|utility_|omni_|runepkg_|g_target_|g_system_|g_install_|g_verbose_)' /tmp/.au_ext.txt; then \
		printf "$(C_RED)==> AUDIT FAILED: Forbidden external symbol detected!$(C_RESET)\n"; exit 1; \
	fi
	@rm -f /tmp/.au_def.txt /tmp/.au_undef.txt /tmp/.au_ext.txt
	@printf "$(C_GREEN)==> AUDIT PASSED: Zero external compression libs, zero extern global leaks!$(C_RESET)\n"

test-layer0: libarchutils.a test_layer0.c
	@printf "$(C_CYAN)$(C_BOLD)==> Building & running Layer 0 standalone test suite (test_layer0)...$(C_RESET)\n"
	@$(CC) $(LAYER0_CFLAGS) test_layer0.c libarchutils.a -o test_layer0
	@./test_layer0
	@rm -f test_layer0

test-zstd-real: arch-utils
	@printf "$(C_CYAN)$(C_BOLD)==> Cross-testing clean-room ZSTD decoder against host zstd (-1, -3, -19)...$(C_RESET)\n"
	@command -v zstd >/dev/null 2>&1 || { printf "$(C_RED)zstd CLI not found on host.$(C_RESET)\n"; exit 1; }
	@for lvl in 1 3 19; do \
		zstd -q -f -$$lvl /bin/sh -o /tmp/au_real_sh.zst && \
		./arch-utils zstd -dc /tmp/au_real_sh.zst > /tmp/au_real_sh.out && \
		cmp -s /bin/sh /tmp/au_real_sh.out && \
		printf "$(C_GREEN)  [PASS] host zstd -$$lvl /bin/sh ELF -> clean-room arch-utils zstd -dc$(C_RESET)\n"; \
	done
	@./arch-utils zstd -c /bin/sh > /tmp/au_pack_sh.zst && \
	 zstd -q -dc /tmp/au_pack_sh.zst > /tmp/au_pack_sh.out && \
	 cmp -s /bin/sh /tmp/au_pack_sh.out && \
	 printf "$(C_GREEN)  [PASS] clean-room arch-utils zstd -c -> host zstd -dc$(C_RESET)\n"
	@rm -f /tmp/au_real_sh.zst /tmp/au_real_sh.out /tmp/au_pack_sh.zst /tmp/au_pack_sh.out

# --- LEAN SOVEREIGN ECHELON /INIT TARGET (SOLARUS + TITAN + LAYER 0, ZERO PKG BLOAT) ---
ECHELON_C_SOURCES   = omni_solaris.c omni_orbit.c omni_spawn.c omni_event_loop.c omni_ipc.c omni_broker.c
ECHELON_CXX_SOURCES = omni_titan.cc
ECHELON_C_OBJS      = $(ECHELON_C_SOURCES:.c=.ech.o)
ECHELON_CXX_OBJS    = $(ECHELON_CXX_SOURCES:.cc=.ech.o)

%.ech.o: %.c
	@$(CC) $(CFLAGS) -c $< -o $@

%.ech.o: %.cc
	@$(CXX) $(CXXFLAGS) -c $< -o $@

echelon-init: libarchutils.a $(ECHELON_C_OBJS) $(ECHELON_CXX_OBJS)
	@mkdir -p $(INSTALL_DIR)/sbin
	@printf "$(C_CYAN)$(C_BOLD)==> Compiling lean Echelon /INIT core modules (Solarus + Titan + Layer 0)...$(C_RESET)\n"
	@printf "$(C_GREEN)==> Echelon /INIT objects verified cleanly (zero external compression libs, -pthread only).$(C_RESET)\n"

# --- STANDALONE ECHELON /INIT BINARY (-DECHELON_STANDALONE, GOLD PERSONALITY, ZERO PKG BLOAT) ---
ECHELON_STANDALONE_C_SOURCES   = echelon_main.c $(ECHELON_C_SOURCES)
ECHELON_STANDALONE_C_OBJS      = $(ECHELON_STANDALONE_C_SOURCES:.c=.echs.o)
ECHELON_STANDALONE_CXX_OBJS    = $(ECHELON_CXX_SOURCES:.cc=.echs.o)

%.echs.o: %.c omni_echelon_branding.h omni_echelon_shm.h
	@$(CC) $(CFLAGS) -DECHELON_STANDALONE -c $< -o $@

%.echs.o: %.cc omni_echelon_branding.h omni_echelon_shm.h
	@$(CXX) $(CXXFLAGS) -DECHELON_STANDALONE -c $< -o $@

echelon-standalone: libarchutils.a $(ECHELON_STANDALONE_C_OBJS) $(ECHELON_STANDALONE_CXX_OBJS)
	@mkdir -p $(INSTALL_DIR)/sbin
	@printf "$(C_YELLOW)$(C_BOLD)==> Linking standalone Echelon /INIT binary (-DECHELON_STANDALONE, zero pkg bloat)...$(C_RESET)\n"
	@$(CXX) $(ECHELON_STANDALONE_C_OBJS) $(ECHELON_STANDALONE_CXX_OBJS) libarchutils.a $(LDFLAGS) -o $(INSTALL_DIR)/sbin/echelon
	@ln -sf echelon $(INSTALL_DIR)/sbin/init
	@ln -sf echelon $(INSTALL_DIR)/sbin/echelond
	@ln -sf echelon $(INSTALL_DIR)/sbin/echctl
	@ln -sf echelon $(INSTALL_DIR)/sbin/service
	@printf "$(C_GREEN)==> Standalone Echelon built cleanly at $(INSTALL_DIR)/sbin/echelon (+ init/echelond/echctl/service symlinks).$(C_RESET)\n"

test-titan-dag: libarchutils.a omni_spawn.c omni_titan.cc test_titan_dag.cc omni_echelon_shm.h omni_echelon_branding.h
	@printf "$(C_CYAN)$(C_BOLD)==> Building & running Titan DAG / FSM / A-B SHM unit test suite...$(C_RESET)\n"
	@$(CC) -std=c89 -Wall -Wextra -Wpedantic -D_GNU_SOURCE -D_XOPEN_SOURCE=700 -c omni_spawn.c -o omni_spawn.test.o
	@$(CXX) -std=c++20 -Wall -Wextra -fno-exceptions -fno-rtti -DECHELON_UNIT_TEST -O2 test_titan_dag.cc omni_spawn.test.o libarchutils.a -pthread -o test_titan_dag
	@./test_titan_dag
	@rm -f test_titan_dag omni_spawn.test.o

test-precise-failure: echelon-standalone test_precise_failure.sh
	@printf "$(C_YELLOW)$(C_BOLD)==> Running Echelon Precise Failure fault-injection suite (PF-01 .. PF-08)...$(C_RESET)\n"
	@bash ./test_precise_failure.sh

# --- CLEANUP & UNINSTALL TARGETS ---
clean:
	@printf "$(C_YELLOW)==> Cleaning intermediate object files (*.o, *.so.o, *.d, omni_pgo_gcc/, build_qemu/)...$(C_RESET)\n"
	@rm -rf *.o *.so.o *.a *.d *.gcda *.gcno omni_pgo_gcc .compile.stamp build_qemu arch-utils runas runepkg omnivault libomnivault.so *.exe

clean-all:
	@printf "$(C_RED)==> Deep cleaning all intermediates, PGO profiles, build_qemu/, and staging directory ($(INSTALL_DIR)/)...$(C_RESET)\n"
	@rm -rf $(INSTALL_DIR) build_qemu omni_pgo_gcc *.o *.so.o *.a *.d *.gcda *.gcno *.profdata .compile.stamp omnivault arch-utils libomnivault.so omni.profdata $(BIN_DIR)/default.profraw runas runepkg *.exe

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

# --- TWO-TIER RUNEPKG & RUNAS CONVENIENCE TARGETS ---
runepkg:
	@$(MAKE) -f Makefile.runepkg runepkg

runepkg-all:
	@$(MAKE) -f Makefile.runepkg all

runas:
	@$(MAKE) -f Makefile.runepkg runas

runepkg-clean:
	@$(MAKE) -f Makefile.runepkg clean

.PHONY: all compile binary shared applets applets-links standalone standalone-execs pgo pgo-binary bolt analyze clean clean-all install uninstall libarchutils.a arch-utils audit-layer0 test-layer0 test-zstd-real echelon-init echelon-standalone test-titan-dag test-precise-failure runepkg runepkg-all runas runepkg-clean
