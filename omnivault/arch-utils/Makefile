# ==============================================================================
# Arch-Utils Master Makefile — Zero-Dependency C89 Primitives & Package Helpers
# Staged cleanly: _install/bin/arch-utils, _install/lib/libarchutils.[a|so],
# _install/include/omnivault.h (Zero symlink shadowing)
# ==============================================================================

# --- COLOR DEFINITIONS (Light-Themed / Vibrant Sci-Fi Palette) ---
C_RESET   = \033[0m
C_BOLD    = \033[1m
C_BLUE    = \033[1;34m
C_CYAN    = \033[1;36m
C_AZURE   = \033[38;5;39m
C_SKY     = \033[38;5;117m
C_GREEN   = \033[1;32m
C_RED     = \033[1;31m
C_WHITE   = \033[1;37m

CC       ?= gcc
CXX      ?= g++
AR       = llvm-ar
PREFIX   ?= /usr/local
DESTDIR  ?=

STATIC ?= 0
ifeq ($(STATIC),1)
  CC = musl-gcc
  STATIC_FLAGS = -static
else
  STATIC_FLAGS =
endif

CFLAGS   = -std=c89 -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef -O3 -DNDEBUG -I. $(STATIC_FLAGS)
CXXFLAGS = -std=c++17 -Wall -Wextra -O3 -DNDEBUG -I. $(STATIC_FLAGS)
SO_FLAGS = -fPIC -fvisibility=hidden
LIBS     = -pthread $(STATIC_FLAGS)

INSTALL_DIR = _build_stage_4
BIN_DIR     = $(INSTALL_DIR)/bin
LIB_DIR     = $(INSTALL_DIR)/lib
INC_DIR     = $(INSTALL_DIR)/include

# Pure ANSI C89 Layer 0 canonical source inventory (auto-discovered utility modules)
C_SOURCES = $(filter-out arch_utils_main.c test_layer0.c utility_md5sums.c, $(notdir $(wildcard utility_*.c)))

LIB_OBJS  = $(C_SOURCES:.c=.pic.o)
STD_OBJS  = $(C_SOURCES:.c=.o)

.DEFAULT_GOAL := all
.PHONY: all shared static check-purity audit-layer0 test-layer0 test-zstd-real clean clean-all install uninstall

all: check-purity shared static $(BIN_DIR)/arch-utils arch-utils
	@printf "$(C_GREEN)$(C_BOLD)==> [Arch-Utils] Pure C89 Suite Built & Staged in $(INSTALL_DIR)/!$(C_RESET)\n"

check-purity:
	@printf "$(C_AZURE)$(C_BOLD)==> [Arch-Utils] Verifying Zero External Library Header Purity Contract...$(C_RESET)\n"
	@if grep -rnE '#include *[<"](stdbool|zlib|lzma|zstd)\.h[">]' *.c *.h 2>/dev/null | grep -v 'Makefile'; then \
		printf "$(C_RED)$(C_BOLD)ERROR: Forbidden external library headers detected in arch-utils!$(C_RESET)\n"; exit 1; \
	fi

%.pic.o: %.c
	@printf "$(C_BLUE)  [CC-PIC] $(C_SKY)%-30s$(C_RESET)\n" "$<"
	@$(CC) $(CFLAGS) $(SO_FLAGS) -c $< -o $@

%.o: %.c
	@printf "$(C_BLUE)  [CC]     $(C_SKY)%-30s$(C_RESET)\n" "$<"
	@$(CC) $(CFLAGS) -c $< -o $@

$(LIB_DIR)/libarchutils.a: $(STD_OBJS)
	@mkdir -p $(LIB_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> [LINK-AR] Creating Static Library ($@)...$(C_RESET)\n"
	@$(AR) rcs $@ $(STD_OBJS)

libarchutils.a: $(LIB_DIR)/libarchutils.a

$(LIB_DIR)/libarchutils.so: $(LIB_OBJS)
	@mkdir -p $(LIB_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> [LINK-SO] Creating Shared Library ($@)...$(C_RESET)\n"
	@$(CC) -shared -Wl,-soname,libarchutils.so.1 $(LIB_OBJS) -o $@ $(LIBS)

static: $(LIB_DIR)/libarchutils.a
shared: $(LIB_DIR)/libarchutils.so

arch-utils: arch_utils_main.c $(LIB_DIR)/libarchutils.a
	@printf "$(C_CYAN)$(C_BOLD)==> [LINK-BIN] Linking Standalone arch-utils Rescue Executable ($@)...$(C_RESET)\n"
	@$(CC) $(CFLAGS) arch_utils_main.c $(LIB_DIR)/libarchutils.a $(LIBS) -o $@

$(BIN_DIR)/arch-utils: arch-utils
	@mkdir -p $(BIN_DIR) $(INC_DIR)
	@/bin/cp arch-utils $(BIN_DIR)/arch-utils
	@if [ -f omnivault.h ]; then /bin/cp omnivault.h $(INC_DIR)/omnivault.h; fi
	@printf "$(C_AZURE)==> Staged clean arch-utils standalone executable and master header in $(INSTALL_DIR)/...$(C_RESET)\n"

audit-layer0: $(LIB_DIR)/libarchutils.a
	@printf "$(C_CYAN)$(C_BOLD)==> Auditing libarchutils.a undefined symbols (nm -u)...$(C_RESET)\n"
	@nm -g --defined-only $(LIB_DIR)/libarchutils.a | awk 'NF>=3{print $$3}' | sort -u > /tmp/.au_def.txt
	@nm -u $(LIB_DIR)/libarchutils.a | awk 'NF>=2{print $$2}' | sort -u > /tmp/.au_undef.txt
	@comm -23 /tmp/.au_undef.txt /tmp/.au_def.txt | tee /tmp/.au_ext.txt
	@if grep -E '^(inflate|deflate|crc32|lzma_|ZSTD_|g_target_|g_system_|g_install_|g_verbose_)' /tmp/.au_ext.txt; then \
		printf "$(C_RED)$(C_BOLD)AUDIT FAILED: Forbidden external lib or extern global symbol detected!$(C_RESET)\n"; exit 1; \
	fi
	@rm -f /tmp/.au_def.txt /tmp/.au_undef.txt /tmp/.au_ext.txt
	@printf "$(C_GREEN)$(C_BOLD)==> AUDIT PASSED: Zero external compression libs, zero extern global leaks!$(C_RESET)\n"

test-layer0: arch_utils_main.c $(LIB_DIR)/libarchutils.a
	@printf "$(C_CYAN)$(C_BOLD)==> Building & running Layer 0 standalone test suite (test_layer0)...$(C_RESET)\n"
	@$(CC) $(CFLAGS) test_layer0.c $(LIB_DIR)/libarchutils.a $(LIBS) -o test_layer0
	@./test_layer0
	@printf "$(C_GREEN)$(C_BOLD)ALL LAYER 0 ARCH-UTILS TESTS PASSED!$(C_RESET)\n"

test-zstd-real: arch-utils
	@printf "$(C_CYAN)$(C_BOLD)==> Cross-testing clean-room ZSTD decoder against host zstd (-1, -3, -19)...$(C_RESET)\n"
	@zstd -1 -f /bin/sh -o /tmp/sh_1.zst 2>/dev/null
	@zstd -3 -f /bin/sh -o /tmp/sh_3.zst 2>/dev/null
	@zstd -19 -f /bin/sh -o /tmp/sh_19.zst 2>/dev/null
	@./arch-utils zstd -dc /tmp/sh_1.zst | cmp - /bin/sh && printf "  $(C_GREEN)[PASS] host zstd -1 /bin/sh ELF -> clean-room arch-utils zstd -dc$(C_RESET)\n"
	@./arch-utils zstd -dc /tmp/sh_3.zst | cmp - /bin/sh && printf "  $(C_GREEN)[PASS] host zstd -3 /bin/sh ELF -> clean-room arch-utils zstd -dc$(C_RESET)\n"
	@./arch-utils zstd -dc /tmp/sh_19.zst | cmp - /bin/sh && printf "  $(C_GREEN)[PASS] host zstd -19 /bin/sh ELF -> clean-room arch-utils zstd -dc$(C_RESET)\n"
	@./arch-utils zstd -c /bin/sh > /tmp/sh_our.zst
	@zstd -dc /tmp/sh_our.zst | cmp - /bin/sh && printf "  $(C_GREEN)[PASS] clean-room arch-utils zstd -c -> host zstd -dc$(C_RESET)\n"
	@rm -f /tmp/sh_1.zst /tmp/sh_3.zst /tmp/sh_19.zst /tmp/sh_our.zst

clean:
	@printf "$(C_BLUE)==> Purging Arch-Utils Object Files and Staging Directories...$(C_RESET)\n"
	@rm -rf *.o *.pic.o *.d test_layer0 arch-utils $(INSTALL_DIR) _install

clean-all: clean

install: all
	@mkdir -p $(DESTDIR)$(PREFIX)/bin $(DESTDIR)$(PREFIX)/lib $(DESTDIR)$(PREFIX)/include/archutils $(DESTDIR)/etc/arch-utils
	@/bin/cp $(BIN_DIR)/arch-utils $(DESTDIR)$(PREFIX)/bin/arch-utils
	@chmod 755 $(DESTDIR)$(PREFIX)/bin/arch-utils
	@/bin/cp $(LIB_DIR)/libarchutils.a $(LIB_DIR)/libarchutils.so $(DESTDIR)$(PREFIX)/lib/
	@ln -sf libarchutils.so $(DESTDIR)$(PREFIX)/lib/libarchutils.so.1
	@/bin/cp utility_*.h $(DESTDIR)$(PREFIX)/include/archutils/ 2>/dev/null || true
	@rm -f $(DESTDIR)/etc/arch-utils/arch-utils-config $(DESTDIR)/etc/arch-utils-config
	@if [ -f arch-utils-config ]; then \
		/bin/cp arch-utils-config $(DESTDIR)$(PREFIX)/etc/arch-utils/arch-utils-config 2>/dev/null || /bin/cp arch-utils-config $(DESTDIR)/etc/arch-utils/arch-utils-config; \
		printf "$(C_AZURE)==> Config forcefully removed and replaced at $(DESTDIR)/etc/arch-utils/arch-utils-config for testing.$(C_RESET)\n"; \
	fi
	@printf "$(C_GREEN)==> Installation complete under $(PREFIX).$(C_RESET)\n"

uninstall:
	@rm -f $(DESTDIR)$(PREFIX)/bin/arch-utils
	@rm -f $(DESTDIR)$(PREFIX)/lib/libarchutils.a $(DESTDIR)$(PREFIX)/lib/libarchutils.so $(DESTDIR)$(PREFIX)/lib/libarchutils.so.1
	@rm -rf $(DESTDIR)$(PREFIX)/include/archutils
	@rm -f $(DESTDIR)/etc/arch-utils/arch-utils-config
	@rmdir $(DESTDIR)/etc/arch-utils 2>/dev/null || true
	@printf "$(C_GREEN)==> Uninstallation complete.$(C_RESET)\n"
