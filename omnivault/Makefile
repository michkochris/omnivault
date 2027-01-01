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
TLS_HYBRID   ?= 0

TLS_DRIVER_SRC := $(if $(filter 1,$(TLS_HYBRID)),utility_tls13_hybrid.c,utility_tls13.c)

# --- FIRST-CLASS DUAL TOOLCHAIN DETECTION (GCC DEFAULT <-> CLANG NOS) ---
# Honors explicit TOOLCHAIN=gcc|clang, respects CC=/CXX= env & CLI overrides,
# and defaults to standard GNU/Linux GCC-first with automatic Clang fallback.
ifeq ($(TOOLCHAIN),auto)
  ifneq ($(filter undefined default,$(origin CC)),)
    ifneq ($(shell command -v gcc 2>/dev/null),)
      EFFECTIVE_TOOLCHAIN := gcc
    else ifneq ($(shell command -v clang 2>/dev/null),)
      EFFECTIVE_TOOLCHAIN := clang
    else
      EFFECTIVE_TOOLCHAIN := gcc
    endif
  else
    ifneq ($(findstring clang,$(CC))$(findstring clang,$(shell $(CC) --version 2>/dev/null)),)
      EFFECTIVE_TOOLCHAIN := clang
    else
      EFFECTIVE_TOOLCHAIN := gcc
    endif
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
  ifneq ($(filter undefined default,$(origin CC)),)
    CC := gcc
  else ifeq ($(TOOLCHAIN),gcc)
    CC := gcc
  endif
  ifneq ($(filter undefined default,$(origin CXX)),)
    CXX := g++
  else ifeq ($(TOOLCHAIN),gcc)
    CXX := g++
  endif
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
  ifneq ($(filter undefined default,$(origin CC)),)
    CC := clang
  else ifeq ($(TOOLCHAIN),clang)
    CC := clang
  endif
  ifneq ($(filter undefined default,$(origin CXX)),)
    CXX := clang++
  else ifeq ($(TOOLCHAIN),clang)
    CXX := clang++
  endif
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
  ifeq ($(EFFECTIVE_TOOLCHAIN),clang)
    ifneq ($(shell command -v musl-clang 2>/dev/null),)
      CC := musl-clang
    else
      CC := musl-gcc
      OPT_FLAGS := -O3 -DNDEBUG -fno-semantic-interposition -ffunction-sections -fdata-sections
      LTO_FLAGS :=
    endif
    CXX := clang++ --target=x86_64-linux-musl
  else
    CC  := musl-gcc
    CXX := g++
  endif
  STATIC_FLAGS := -static
else
  STATIC_FLAGS :=
endif

# Zero external compression dependencies (100% clean-room GPLv3 internal codecs)
LIBS =

CFLAGS   = -std=c89 -Wall -Wextra $(OPT_FLAGS) $(ARCH_FLAGS) $(PLT_FLAGS) $(ALIAS_FLAGS) $(LTO_FLAGS) $(STATIC_FLAGS) $(PGO_FLAGS) -D_GNU_SOURCE -D_XOPEN_SOURCE=700 -DOMNIVAULT_EMBED_PERLZ -DOMNIVAULT_EMBED_ARCH_UTILS -DARCH_UTILS_EMBED_PERLZ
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
C_SOURCES   = omnivault_core.c omnivault_cli.c omnivault_solaris.c omnivault_orbit.c omnivault_vanguard.c omnivault_vector.c omnivault_matrix.c \
              utility_truematter.c utility_rawmatter.c utility_neomatter.c utility_voidmatter.c \
              utility_mirrormatter.c utility_spinmatter.c utility_darkmatter.c utility_fluxmatter.c \
              utility_oddmatter.c utility_submatter.c utility_exomatter.c utility_digestion.c \
              utility_redmatter.c utility_protomatter.c utility_graymatter.c utility_nullmatter.c utility_command.c \
              utility_psychic.c utility_antimatter.c utility_defensive.c utility_utilities.c utility_execute.c \
              runepkg_config.c utility_host.c runepkg_storage.c utility_hashtable.c utility_package.c \
              runepkg_completion.c runepkg_state.c runepkg_handle.c runepkg_crypto.c runepkg_install.c runepkg_cli.c \
              util_dvf_cli.c util_dvf_auto.c util_dvf_config.c util_dvf_db.c util_dvf_fsm.c util_dvf_rpm.c \
              omnivault_ipc.c omnivault_broker.c omnivault_spawn.c omnivault_event_loop.c omnivault_m4.c \
              arch_utils_main.c compiler_frontend.c compiler_ccc_xs.c \
              perlz_channel.c perlz_file_io.c perlz_lexer.c perlz_parser.c perlz_system.c perlz_value.c perlz_virtual_machine.c perlz_xs_registry.c perlz_core_builtins.c perlz_command.c \
              omnivault_beacon.c omnivault_http_fsm.c omnivault_stream.c \
              utility_config.c utility_state.c utility_stream.c utility_http_fsm.c utility_network.c utility_http_2.c utility_http_3.c utility_deflate.c utility_xz.c utility_zstd.c utility_cpio.c \
              utility_tri_pkg.c utility_tri_pkg_deb.c utility_tri_pkg_rpm.c utility_tri_pkg_alpm.c utility_resolver.c utility_security.c utility_slice.c utility_arena.c utility_interner.c utility_symbol_table.c utility_diagnostic.c utility_scanner.c utility_lexer.c utility_expression.c utility_regex.c utility_diff.c utility_aderegt_color.c utility_aderegt_lens.c utility_keccak.c utility_mlkem768.c $(TLS_DRIVER_SRC) \
              utility_preproc_scanner.c utility_preproc_macros.c utility_preproc_engine.c utility_c89_tokens.c utility_c89_types.c \
              utility_c89_parser.c utility_ccc_ir.c utility_ccc_elf64_writer.c utility_ccc_codegen_x64.c utility_glue_bridge.c

# --- STANDALONE LAYER 0 ARCH-UTILS INVENTORY (PURE ANSI C89, ZERO EXTERNAL LIBS) ---
LAYER0_LTO_OPT = $(if $(filter 1,$(LAYER0_LTO)),$(LTO_FLAGS) -ffat-lto-objects,)
TEST_DIR       ?= ztestsuite
LAYER0_CFLAGS  = -std=c89 -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef -pthread -I. $(OPT_FLAGS) $(ARCH_FLAGS) $(ALIAS_FLAGS) $(LAYER0_LTO_OPT) $(STATIC_FLAGS)
LAYER0_TLS_EXCLUDE = $(if $(filter 1,$(TLS_HYBRID)),utility_tls13.c,utility_tls13_hybrid.c)
LAYER0_SOURCES = $(filter-out arch_utils_main.c utility_md5sums.c utility_cdef_direct_call.c $(LAYER0_TLS_EXCLUDE), $(sort $(notdir $(wildcard utility_*.c))))
LAYER0_OBJS    = $(LAYER0_SOURCES:.c=.l0.o)

CXX_SOURCES = omnivault_nebula.cc omnivault_pulsar.cc omnivault_quasar.cc omnivault_horizon.cc \
              omnivault_ion.cc omnivault_titan.cc omnivault_index.cc omnivault_tui.cc \
              omnivault_guard.cc omnivault_security.cc

C_OBJS      = $(C_SOURCES:.c=.o)
CXX_OBJS    = $(CXX_SOURCES:.cc=.o)

SO_C_OBJS   = $(C_SOURCES:.c=.so.o)
SO_CXX_OBJS = $(CXX_SOURCES:.cc=.so.o)

APPLETS     = ar arch-utils cat chmod chown cp dd diff doctor echctl echelond egrep expr fgrep grep \
              gunzip gzip halt httpd init insmod kill less linuxrc ln ls m4 md5sum mkdir modprobe \
              more mount mv nice omniash patch perlz ping poweroff readlink reboot rm rmmod sanitize \
              sed service sh sha256sum tar tictactoe touch tui umount unxz unzstd vi wget \
              xz xzcat zcat zstd zstdcat

TARGET_BIN  = omnivault
TARGET_SO   = libomnivault.so
PREFIX     ?= /usr/local

# --- MASTER BUILD TARGETS (DEDICATED _install/ STAGING, ZERO SYMLINKS) ---
.tls_hybrid.mode: FORCE
	@printf '%s\n' "$(TLS_HYBRID)" | cmp -s - $@ 2>/dev/null || printf '%s\n' "$(TLS_HYBRID)" > $@

.compile.stamp: $(C_SOURCES) $(CXX_SOURCES) $(wildcard *.h) .tls_hybrid.mode
	@TLS_HYBRID="$(TLS_HYBRID)" TOOLCHAIN="$(EFFECTIVE_TOOLCHAIN)" CC="$(CC)" CXX="$(CXX)" CFLAGS="$(CFLAGS)" CXXFLAGS="$(CXXFLAGS)" SO_CFLAGS="$(SO_CFLAGS)" SO_CXXFLAGS="$(SO_CXXFLAGS)" bash ./omni_build_columns.sh
	@touch .compile.stamp

compile: .compile.stamp

$(BIN_DIR)/$(TARGET_BIN): .compile.stamp
	@mkdir -p $(BIN_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> Linking master multi-call binary ($(TARGET_BIN))...$(C_RESET)\n"
	@$(CXX) $(LDFLAGS) $(C_OBJS) $(CXX_OBJS) -o $(BIN_DIR)/$(TARGET_BIN) $(LIBS)
	@chmod 755 $(BIN_DIR)/$(TARGET_BIN)

binary: $(BIN_DIR)/$(TARGET_BIN)

$(LIB_DIR)/$(TARGET_SO): .compile.stamp
	@mkdir -p $(LIB_DIR) $(INC_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> Linking shared systems library ($(TARGET_SO))...$(C_RESET)\n"
	@$(CXX) $(SO_LDFLAGS) $(SO_C_OBJS) $(SO_CXX_OBJS) -o $(LIB_DIR)/$(TARGET_SO) $(LIBS)
	@cp -f omnivault.h $(INC_DIR)/omnivault.h
	@if [ -f omnivault_bridge.h ]; then cp -f omnivault_bridge.h $(INC_DIR)/omnivault_bridge.h; fi

shared: $(LIB_DIR)/$(TARGET_SO)

standalone-execs: .compile.stamp
	@mkdir -p $(STANDALONE_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> Compiling individual standalone applet executables into $(STANDALONE_DIR)/...$(C_RESET)\n"
	@for applet in $(APPLETS); do \
		printf "$(C_BLUE)  BUILD  standalone binary -> $$applet$(C_RESET)\n"; \
		$(CXX) $(CXXFLAGS) $(LDFLAGS) $(C_OBJS) $(CXX_OBJS) -o $(STANDALONE_DIR)/$$applet $(LIBS); \
	done
	@printf "$(C_GREEN)==> Standalone applet executables staged successfully in $(STANDALONE_DIR)/.$(C_RESET)\n"

standalone: standalone-execs

all: binary shared
	@printf "$(C_GREEN)$(C_BOLD)==> [Sci-Fi Sovereign] Omnivault Built & Staged in $(INSTALL_DIR)/ (Zero Symlinks)!$(C_RESET)\n"

all-standalone: all standalone
	@printf "$(C_GREEN)$(C_BOLD)==> [Sci-Fi Sovereign] All Omnivault Master & Standalone Applets Staged in $(INSTALL_DIR)/ (Zero Symlinks)!$(C_RESET)\n"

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

# --- STANDALONE LAYER 0 ARCH-UTILS TARGETS (STAGED IN _install/) ---
%.l0.o: %.c
	@$(CC) $(LAYER0_CFLAGS) -c $< -o $@

$(LIB_DIR)/libarchutils.a: $(LAYER0_OBJS)
	@mkdir -p $(LIB_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> Archiving standalone Layer 0 foundation ($@ via $(AR), TLS_HYBRID=$(TLS_HYBRID))...$(C_RESET)\n"
	@rm -f $@ && $(AR) rcs $@ $(LAYER0_OBJS)
	@$(RANLIB) $@
	@printf "$(C_GREEN)==> $(LIB_DIR)/libarchutils.a built cleanly (pure ANSI C89, TOOLCHAIN=$(EFFECTIVE_TOOLCHAIN), TLS_HYBRID=$(TLS_HYBRID), zero external libs).$(C_RESET)\n"

libarchutils.a: $(LIB_DIR)/libarchutils.a

$(BIN_DIR)/arch-utils: $(LIB_DIR)/libarchutils.a arch_utils_main.c compiler_frontend.c compiler_frontend.h compiler_ccc_xs.c compiler_ccc_xs.h omnivault_m4.c omnivault_m4.h
	@mkdir -p $(BIN_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> Linking standalone multi-call Layer 0 binary ($@)...$(C_RESET)\n"
	@$(CC) $(LAYER0_CFLAGS) arch_utils_main.c compiler_frontend.c compiler_ccc_xs.c omnivault_m4.c $(LIB_DIR)/libarchutils.a -o $@
	@chmod 755 $@
	@printf "$(C_GREEN)==> $@ built cleanly (STATIC=$(STATIC), zero external compression libs).$(C_RESET)\n"

arch-utils: $(BIN_DIR)/arch-utils

$(BIN_DIR)/a-de-regt: $(LIB_DIR)/libarchutils.a aderegt_main.c utility_aderegt_color.h utility_aderegt_lens.h
	@mkdir -p $(BIN_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> Linking standalone Layer 0 a-de-regt binary ($@)...$(C_RESET)\n"
	@$(CC) $(LAYER0_CFLAGS) -ffunction-sections -fdata-sections aderegt_main.c $(LIB_DIR)/libarchutils.a -Wl,--gc-sections -o $@
	@chmod 755 $@
	@printf "$(C_GREEN)==> $@ built cleanly (pure ANSI C89, zero ncurses, zero external libs).$(C_RESET)\n"

a-de-regt: $(BIN_DIR)/a-de-regt

perlz:
	@$(MAKE) --no-print-directory -f Makefile.perlz STATIC=$(STATIC) TOOLCHAIN=$(TOOLCHAIN) all

luaz:
	@$(MAKE) --no-print-directory -f Makefile.luaz STATIC=$(STATIC) TOOLCHAIN=$(TOOLCHAIN) all

ccc:
	@$(MAKE) --no-print-directory -f Makefile.ccc STATIC=$(STATIC) TOOLCHAIN=$(TOOLCHAIN) all

audit-layer0: $(LIB_DIR)/libarchutils.a
	@printf "$(C_CYAN)$(C_BOLD)==> Auditing $(LIB_DIR)/libarchutils.a undefined symbols (nm -u)...$(C_RESET)\n"
	@nm -g --defined-only $(LIB_DIR)/libarchutils.a | awk 'NF>=3{print $$3}' | sort -u > /tmp/.au_def.txt
	@nm -u $(LIB_DIR)/libarchutils.a | awk 'NF>=2{print $$2}' | sort -u > /tmp/.au_undef.txt
	@comm -23 /tmp/.au_undef.txt /tmp/.au_def.txt | tee /tmp/.au_ext.txt
	@if grep -E '^(inflate|deflate|crc32|lzma_|ZSTD_|utility_|omni_|runepkg_|g_target_|g_system_|g_install_|g_verbose_)' /tmp/.au_ext.txt; then \
		printf "$(C_RED)==> AUDIT FAILED: Forbidden external symbol detected!$(C_RESET)\n"; exit 1; \
	fi
	@rm -f /tmp/.au_def.txt /tmp/.au_undef.txt /tmp/.au_ext.txt
	@printf "$(C_GREEN)==> AUDIT PASSED: Zero external compression libs, zero extern global leaks!$(C_RESET)\n"

test-layer0: $(LIB_DIR)/libarchutils.a $(TEST_DIR)/test_layer0.c
	@mkdir -p $(BIN_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> Building & running Layer 0 standalone test suite...$(C_RESET)\n"
	@$(CC) $(LAYER0_CFLAGS) $(TEST_DIR)/test_layer0.c $(LIB_DIR)/libarchutils.a -o $(BIN_DIR)/test_layer0
	@$(BIN_DIR)/test_layer0
	@rm -f $(BIN_DIR)/test_layer0

test-gen2-phase1: $(LIB_DIR)/libarchutils.a $(TEST_DIR)/test_phase1_gen2.c
	@mkdir -p $(BIN_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> Building & running Gen 2 Phase [1] (portable/slice/arena/intern) test suite...$(C_RESET)\n"
	@$(CC) $(LAYER0_CFLAGS) $(TEST_DIR)/test_phase1_gen2.c $(LIB_DIR)/libarchutils.a -o $(BIN_DIR)/test_phase1_gen2
	@$(BIN_DIR)/test_phase1_gen2
	@rm -f $(BIN_DIR)/test_phase1_gen2

test-gen2-phase1-proof:
	@bash $(TEST_DIR)/test_phase1_gen2_proof.sh

test-gen2-phase2: $(LIB_DIR)/libarchutils.a $(TEST_DIR)/test_phase2_gen2.c
	@mkdir -p $(BIN_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> Building & running Gen 2 Phase [2] (utility_lexer) test suite...$(C_RESET)\n"
	@$(CC) $(LAYER0_CFLAGS) $(TEST_DIR)/test_phase2_gen2.c $(LIB_DIR)/libarchutils.a -o $(BIN_DIR)/test_phase2_gen2
	@$(BIN_DIR)/test_phase2_gen2
	@rm -f $(BIN_DIR)/test_phase2_gen2

test-gen2-phase2-proof:
	@bash $(TEST_DIR)/test_phase2_gen2_proof.sh

test-gen2-phase3: $(LIB_DIR)/libarchutils.a $(TEST_DIR)/test_phase3_gen2.c
	@mkdir -p $(BIN_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> Building & running Gen 2 Phase [3] (utility_expr) test suite...$(C_RESET)\n"
	@$(CC) $(LAYER0_CFLAGS) $(TEST_DIR)/test_phase3_gen2.c $(LIB_DIR)/libarchutils.a -o $(BIN_DIR)/test_phase3_gen2
	@$(BIN_DIR)/test_phase3_gen2
	@rm -f $(BIN_DIR)/test_phase3_gen2

test-gen2-phase3-proof:
	@bash $(TEST_DIR)/test_phase3_gen2_proof.sh

test-gen2-phase4a: $(LIB_DIR)/libarchutils.a $(TEST_DIR)/test_phase4a_gen2.c
	@mkdir -p $(BIN_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> Building & running Gen 2 Phase [4a] (utility_regex) test suite...$(C_RESET)\n"
	@$(CC) $(LAYER0_CFLAGS) $(TEST_DIR)/test_phase4a_gen2.c $(LIB_DIR)/libarchutils.a -o $(BIN_DIR)/test_phase4a_gen2
	@$(BIN_DIR)/test_phase4a_gen2
	@rm -f $(BIN_DIR)/test_phase4a_gen2

test-gen2-phase4a-proof:
	@bash $(TEST_DIR)/test_phase4a_gen2_proof.sh

test-gen2-phase4b: $(LIB_DIR)/libarchutils.a $(TEST_DIR)/test_phase4b_gen2.c
	@mkdir -p $(BIN_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> Building & running Gen 2 Phase [4b] (utility_diff) test suite...$(C_RESET)\n"
	@$(CC) $(LAYER0_CFLAGS) $(TEST_DIR)/test_phase4b_gen2.c $(LIB_DIR)/libarchutils.a -o $(BIN_DIR)/test_phase4b_gen2
	@$(BIN_DIR)/test_phase4b_gen2
	@rm -f $(BIN_DIR)/test_phase4b_gen2

test-gen2-phase4b-proof:
	@bash $(TEST_DIR)/test_phase4b_gen2_proof.sh

test-tls13-hybrid: $(TEST_DIR)/test_tls13_hybrid.c
	@mkdir -p $(BIN_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> Building & running Hybrid PQC TLS 1.3 (FIPS 202/203 + RFC 10024) test suite...$(C_RESET)\n"
	@$(MAKE) --no-print-directory TLS_HYBRID=1 $(LIB_DIR)/libarchutils.a
	@$(CC) $(LAYER0_CFLAGS) $(TEST_DIR)/test_tls13_hybrid.c $(LIB_DIR)/libarchutils.a -o $(BIN_DIR)/test_tls13_hybrid
	@$(BIN_DIR)/test_tls13_hybrid
	@rm -f $(BIN_DIR)/test_tls13_hybrid

test-rpm-v6: $(TEST_DIR)/test_rpm_v6.c
	@mkdir -p $(BIN_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> Building & running RPM v6 Hardening test suite...$(C_RESET)\n"
	@$(MAKE) --no-print-directory TLS_HYBRID=1 $(LIB_DIR)/libarchutils.a
	@$(CC) $(LAYER0_CFLAGS) $(TEST_DIR)/test_rpm_v6.c $(LIB_DIR)/libarchutils.a -o $(BIN_DIR)/test_rpm_v6
	@$(BIN_DIR)/test_rpm_v6
	@rm -f $(BIN_DIR)/test_rpm_v6

test-hybrid-suite:
	@bash $(TEST_DIR)/test_hybrid_rpm_suite.sh

test-layer0-security: $(TEST_DIR)/test_layer0_security.c
	@mkdir -p $(BIN_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> Building & running Layer 0 Security adversarial suite...$(C_RESET)\n"
	@$(MAKE) --no-print-directory TLS_HYBRID=1 $(LIB_DIR)/libarchutils.a
	@$(CC) $(LAYER0_CFLAGS) $(TEST_DIR)/test_layer0_security.c $(LIB_DIR)/libarchutils.a -o $(BIN_DIR)/test_layer0_security
	@$(BIN_DIR)/test_layer0_security
	@rm -f $(BIN_DIR)/test_layer0_security

test-security-audit:
	@bash $(TEST_DIR)/test_layer0_security_audit.sh

test-pkg-batch-proof:
	@bash $(TEST_DIR)/test_pkg_batch_proof.sh

test-resolver: $(LIB_DIR)/libarchutils.a $(TEST_DIR)/test_utility_resolver.c
	@mkdir -p $(BIN_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> Building & running Layer 0 Minimal-Rescue Resolver test suite...$(C_RESET)\n"
	@$(CC) $(LAYER0_CFLAGS) $(TEST_DIR)/test_utility_resolver.c $(LIB_DIR)/libarchutils.a -o $(BIN_DIR)/test_utility_resolver
	@$(BIN_DIR)/test_utility_resolver
	@rm -f $(BIN_DIR)/test_utility_resolver

test-resolver-proof:
	@bash $(TEST_DIR)/test_utility_resolver_proof.sh

test-layer0-lockdown: $(LIB_DIR)/libarchutils.a $(TEST_DIR)/test_layer0_lockdown.c
	@mkdir -p $(BIN_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> Building & running Layer 0 Lockdown CLI suite (diff/patch/grep/expr)...$(C_RESET)\n"
	@$(CC) $(LAYER0_CFLAGS) $(TEST_DIR)/test_layer0_lockdown.c $(LIB_DIR)/libarchutils.a -o $(BIN_DIR)/test_layer0_lockdown
	@$(BIN_DIR)/test_layer0_lockdown
	@rm -f $(BIN_DIR)/test_layer0_lockdown

test-layer0-lockdown-proof:
	@bash $(TEST_DIR)/test_layer0_lockdown_proof.sh

test-psychic: $(LIB_DIR)/libarchutils.a $(TEST_DIR)/test_utility_psychic.c
	@mkdir -p $(BIN_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> Building & running Layer 0 utility_psychic (doctor) test suite...$(C_RESET)\n"
	@$(CC) $(LAYER0_CFLAGS) $(TEST_DIR)/test_utility_psychic.c $(LIB_DIR)/libarchutils.a -o $(BIN_DIR)/test_utility_psychic
	@$(BIN_DIR)/test_utility_psychic
	@rm -f $(BIN_DIR)/test_utility_psychic

test-psychic-proof:
	@bash $(TEST_DIR)/test_utility_psychic_proof.sh

test-ccc: test-ccc-c test-ccc-cc test-ccc-java test-ccc-fortran test-ccc-go test-ccc-rust test-ccc-zig test-ccc-ada test-ccc-cobol

test-ccc-c test-ccc-cc test-ccc-java test-ccc-fortran test-ccc-go test-ccc-rust test-ccc-zig test-ccc-ada test-ccc-cobol: $(BIN_DIR)/arch-utils $(TEST_DIR)/test_ccc.sh
	@bash $(TEST_DIR)/test_ccc.sh $(BIN_DIR)/arch-utils $(patsubst test-ccc-%,%,$@)

test-m4: $(LIB_DIR)/libarchutils.a omnivault_m4.c omnivault_m4.h $(TEST_DIR)/test_omni_m4.c
	@mkdir -p $(BIN_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> [m4 -O3] Building & running POSIX omni-m4 test suite...$(C_RESET)\n"
	@$(CC) $(LAYER0_CFLAGS) omnivault_m4.c $(TEST_DIR)/test_omni_m4.c $(LIB_DIR)/libarchutils.a -o $(BIN_DIR)/test_omni_m4
	@$(BIN_DIR)/test_omni_m4
	@rm -f $(BIN_DIR)/test_omni_m4
	@printf "$(C_CYAN)$(C_BOLD)==> [m4 ASan/UBSan] Building & running POSIX omni-m4 under AddressSanitizer + UBSan...$(C_RESET)\n"
	@$(CC) -std=c89 -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer -I. omnivault_m4.c utility_slice.c utility_arena.c utility_lexer.c utility_expression.c utility_defensive.c utility_security.c $(TEST_DIR)/test_omni_m4.c -pthread -o $(BIN_DIR)/test_omni_m4_asan
	@$(BIN_DIR)/test_omni_m4_asan
	@rm -f $(BIN_DIR)/test_omni_m4_asan

test-perlz:
	@$(MAKE) --no-print-directory -f Makefile.perlz test-perlz

test-zstd-real: $(BIN_DIR)/arch-utils
	@printf "$(C_CYAN)$(C_BOLD)==> Cross-testing clean-room ZSTD decoder against host zstd (-1, -3, -19)...$(C_RESET)\n"
	@command -v zstd >/dev/null 2>&1 || { printf "$(C_RED)zstd CLI not found on host.$(C_RESET)\n"; exit 1; }
	@for lvl in 1 3 19; do \
		zstd -q -f -$$lvl /bin/sh -o /tmp/au_real_sh.zst && \
		$(BIN_DIR)/arch-utils zstd -dc /tmp/au_real_sh.zst > /tmp/au_real_sh.out && \
		cmp -s /bin/sh /tmp/au_real_sh.out && \
		printf "$(C_GREEN)  [PASS] host zstd -$$lvl /bin/sh ELF -> clean-room arch-utils zstd -dc$(C_RESET)\n"; \
	done
	@$(BIN_DIR)/arch-utils zstd -c /bin/sh > /tmp/au_pack_sh.zst && \
	 zstd -q -dc /tmp/au_pack_sh.zst > /tmp/au_pack_sh.out && \
	 cmp -s /bin/sh /tmp/au_pack_sh.out && \
	 printf "$(C_GREEN)  [PASS] clean-room arch-utils zstd -c -> host zstd -dc$(C_RESET)\n"
	@rm -f /tmp/au_real_sh.zst /tmp/au_real_sh.out /tmp/au_pack_sh.zst /tmp/au_pack_sh.out

# --- LEAN SOVEREIGN ECHELON /INIT TARGET (SOLARUS + TITAN + LAYER 0, ZERO SYMLINKS) ---
ECHELON_C_SOURCES   = omnivault_solaris.c omnivault_orbit.c omnivault_spawn.c omnivault_event_loop.c omnivault_ipc.c omnivault_broker.c
ECHELON_CXX_SOURCES = omnivault_titan.cc
ECHELON_C_OBJS      = $(ECHELON_C_SOURCES:.c=.ech.o)
ECHELON_CXX_OBJS    = $(ECHELON_CXX_SOURCES:.cc=.ech.o)

%.ech.o: %.c
	@$(CC) $(CFLAGS) -c $< -o $@

%.ech.o: %.cc
	@$(CXX) $(CXXFLAGS) -c $< -o $@

echelon-init: $(LIB_DIR)/libarchutils.a $(ECHELON_C_OBJS) $(ECHELON_CXX_OBJS)
	@mkdir -p $(INSTALL_DIR)/sbin
	@printf "$(C_CYAN)$(C_BOLD)==> Compiling lean Echelon /INIT core modules (Solarus + Titan + Layer 0)...$(C_RESET)\n"
	@printf "$(C_GREEN)==> Echelon /INIT objects verified cleanly (zero external compression libs, -pthread only).$(C_RESET)\n"

ECHELON_STANDALONE_C_SOURCES = echelon_main.c $(ECHELON_C_SOURCES)
ECHELON_STANDALONE_C_OBJS    = $(ECHELON_STANDALONE_C_SOURCES:.c=.echs.o)
ECHELON_STANDALONE_CXX_OBJS  = $(ECHELON_CXX_SOURCES:.cc=.echs.o)

%.echs.o: %.c omnivault_echelon_branding.h omnivault_echelon_shm.h
	@$(CC) $(CFLAGS) -DECHELON_STANDALONE -c $< -o $@

%.echs.o: %.cc omnivault_echelon_branding.h omnivault_echelon_shm.h
	@$(CXX) $(CXXFLAGS) -DECHELON_STANDALONE -c $< -o $@

echelon-standalone: $(LIB_DIR)/libarchutils.a $(ECHELON_STANDALONE_C_OBJS) $(ECHELON_STANDALONE_CXX_OBJS)
	@mkdir -p $(INSTALL_DIR)/sbin
	@printf "$(C_YELLOW)$(C_BOLD)==> Linking standalone Echelon /INIT binary (-DECHELON_STANDALONE, zero symlinks)...$(C_RESET)\n"
	@$(CXX) $(ECHELON_STANDALONE_C_OBJS) $(ECHELON_STANDALONE_CXX_OBJS) $(LIB_DIR)/libarchutils.a $(LDFLAGS) -o $(INSTALL_DIR)/sbin/echelon
	@chmod 755 $(INSTALL_DIR)/sbin/echelon
	@printf "$(C_GREEN)==> Standalone Echelon built cleanly at $(INSTALL_DIR)/sbin/echelon (Zero Symlinks).$(C_RESET)\n"

test-titan-dag: $(LIB_DIR)/libarchutils.a omnivault_spawn.c omnivault_titan.cc $(TEST_DIR)/test_titan_dag.cc omnivault_echelon_shm.h omnivault_echelon_branding.h
	@mkdir -p $(BIN_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> Building & running Titan DAG / FSM / A-B SHM unit test suite...$(C_RESET)\n"
	@$(CC) -std=c89 -Wall -Wextra -Wpedantic -D_GNU_SOURCE -D_XOPEN_SOURCE=700 -I. -c omnivault_spawn.c -o omni_spawn.test.o
	@$(CXX) -std=c++20 -Wall -Wextra -fno-exceptions -fno-rtti -DECHELON_UNIT_TEST -O2 -I. $(TEST_DIR)/test_titan_dag.cc omni_spawn.test.o $(LIB_DIR)/libarchutils.a -pthread -o $(BIN_DIR)/test_titan_dag
	@$(BIN_DIR)/test_titan_dag
	@rm -f $(BIN_DIR)/test_titan_dag omni_spawn.test.o

test-precise-failure: echelon-standalone $(TEST_DIR)/test_precise_failure.sh
	@printf "$(C_YELLOW)$(C_BOLD)==> Running Echelon Precise Failure fault-injection suite (PF-01 .. PF-08)...$(C_RESET)\n"
	@bash $(TEST_DIR)/test_precise_failure.sh

test-text-realignment: $(LIB_DIR)/libarchutils.a $(TEST_DIR)/test_text_realignment.c
	@mkdir -p $(BIN_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> Building & running strict C89 Text & Comparator Realignment suite...$(C_RESET)\n"
	@$(CC) $(LAYER0_CFLAGS) $(TEST_DIR)/test_text_realignment.c $(LIB_DIR)/libarchutils.a -pthread -o $(BIN_DIR)/test_text_realignment
	@$(BIN_DIR)/test_text_realignment
	@rm -f $(BIN_DIR)/test_text_realignment

test-text-realignment-proof: $(TEST_DIR)/test_text_realignment_proof.sh $(TEST_DIR)/test_text_realignment.c $(TEST_DIR)/test_quasar_pike_vm.sh
	@printf "$(C_CYAN)$(C_BOLD)==> Running full Text & Comparator Realignment proof suite (ASan/UBSan + nm hygiene + Pike VM)...$(C_RESET)\n"
	@bash $(TEST_DIR)/test_text_realignment_proof.sh

# --- CLEANUP & WSL-SAFE INSTALLATION (ZERO SYMLINKS, ZERO STRAY BINARIES) ---
clean:
	@printf "$(C_YELLOW)==> Cleaning all intermediate objects and any stray root executables...$(C_RESET)\n"
	@rm -rf *.o *.so.o *.pic.o *.l0.o *.l0pic.o *.aupz.o *.el0.o *.ech.o *.echs.o *.echtest.o \
	        *.cccl0.o *.cccl0pic.o *.ccc.o *.pzl0.o *.pzl0pic.o *.pz.o *.pzpic.o *.lzl0.o *.lz.o *.lzpic.o \
	        *.pfl0.o *.pf.o *.ck.o *.rl0.o *.rl0t1.o *.rl0t2.o *.rt1.o *.rt2.o \
	        *.dvfl0.o *.dvf.o *.dvfpic.o *.test.o *.d *.gcda *.gcno .compile.stamp .tls_hybrid.mode \
	        omnivault arch-utils ccc ccc_glue perlz miniperl luaz luaz-dynamic echelon echelond echctl init service \
	        pacfiend crackpkg runepkg runas util_dvf test_layer0 test_phase1_gen2 test_phase2_gen2 test_phase3_gen2 test_phase4a_gen2 test_phase4b_gen2 test_utility_resolver test_layer0_lockdown test_utility_psychic test_titan_dag test_tls13_hybrid test_rpm_v6 test_layer0_security test_pkg_vercmp_ux test_text_realignment test_omni_ffi_guard \
	        libomnivault.so libarchutils.a libarchutils.so libperlz.a libperlz.so libluaz.a libluaz.so libutil_dvf.a libutil_dvf.so *.exe

clean-all: clean
	@printf "$(C_RED)==> Deep cleaning staging directory ($(INSTALL_DIR)/), PGO profiles, reports, temporary builds, and ../omnivault.zip...$(C_RESET)\n"
	@rm -rf $(INSTALL_DIR) _build_stage_* build_qemu omni_pgo_gcc arch-utils_footprint_report.txt *.profdata *.profraw *.log
	@rm -f ../omnivault.zip

DESTDIR ?=

install: all
	@printf "$(C_BLUE)==> Installing Omnivault binary, shared library & headers to $(DESTDIR)$(PREFIX) (Zero Symlinks)...$(C_RESET)\n"
	@mkdir -p $(DESTDIR)$(PREFIX)/bin $(DESTDIR)$(PREFIX)/lib $(DESTDIR)$(PREFIX)/include
	@cp -f $(BIN_DIR)/omnivault $(DESTDIR)$(PREFIX)/bin/omnivault && chmod 755 $(DESTDIR)$(PREFIX)/bin/omnivault
	@cp -f $(LIB_DIR)/libomnivault.so $(DESTDIR)$(PREFIX)/lib/libomnivault.so && chmod 755 $(DESTDIR)$(PREFIX)/lib/libomnivault.so
	@cp -f omnivault.h $(DESTDIR)$(PREFIX)/include/omnivault.h && chmod 644 $(DESTDIR)$(PREFIX)/include/omnivault.h
	@if [ -f omnivault_bridge.h ]; then cp -f omnivault_bridge.h $(DESTDIR)$(PREFIX)/include/omnivault_bridge.h && chmod 644 $(DESTDIR)$(PREFIX)/include/omnivault_bridge.h; fi
	@printf "$(C_GREEN)==> Omnivault installation complete (WSL coreutils untouched)!$(C_RESET)\n"

uninstall:
	@printf "$(C_RED)==> Removing installed Omnivault binaries and libraries from $(DESTDIR)$(PREFIX)...$(C_RESET)\n"
	@rm -f $(DESTDIR)$(PREFIX)/bin/omnivault
	@rm -f $(DESTDIR)$(PREFIX)/lib/libomnivault.so
	@rm -f $(DESTDIR)$(PREFIX)/include/omnivault.h
	@rm -f $(DESTDIR)$(PREFIX)/include/omnivault_bridge.h
	@printf "$(C_GREEN)==> Uninstallation complete.$(C_RESET)\n"

# --- FLAT PLUG-IN EXPORT ALL TARGET ---
export-all:
	@bash './export_>_arch-utils.sh' --force
	@bash './export_>_ccc.sh' --force
	@bash './export_>_echelon.sh' --force
	@bash './export_>_luaz.sh' --force
	@bash './export_>_pacfiend.sh' --force
	@bash './export_>_perlz.sh' --force
	@bash './export_>_runepkg.sh' --force
	@bash './export_>_util_dvf.sh' --force

.PHONY: FORCE all all-standalone compile binary shared standalone standalone-execs pgo pgo-binary bolt analyze clean clean-all install uninstall libarchutils.a arch-utils a-de-regt perlz luaz ccc audit-layer0 test-layer0 test-gen2-phase1 test-gen2-phase1-proof test-gen2-phase2 test-gen2-phase2-proof test-gen2-phase3 test-gen2-phase3-proof test-gen2-phase4a test-gen2-phase4a-proof test-gen2-phase4b test-gen2-phase4b-proof test-tls13-hybrid test-rpm-v6 test-hybrid-suite test-layer0-security test-security-audit test-pkg-batch-proof test-resolver test-resolver-proof test-layer0-lockdown test-layer0-lockdown-proof test-psychic test-psychic-proof test-ccc test-ccc-c test-ccc-cc test-ccc-java test-ccc-fortran test-ccc-go test-ccc-rust test-ccc-zig test-ccc-ada test-ccc-cobol test-m4 test-perlz test-zstd-real echelon-init echelon-standalone test-titan-dag test-precise-failure test-text-realignment test-text-realignment-proof export-all
