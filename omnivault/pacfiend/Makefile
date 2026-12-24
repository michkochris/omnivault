# ==============================================================================
# PACFIEND & CRACKPKG — THE ARCH LINUX DEPENDENCY JUNKIE & PKGBUILD CRACKHOUSE
# Toxic Neon Cyberpunk Build System (Pure ANSI C89 Bedrock on Layer 0)
# Staged professionally in _install/ with vibrant colored compilation output
# ==============================================================================

CC     ?= gcc
CFLAGS ?= -std=c89 -Wall -Wextra -Werror -Wno-stringop-truncation -O2 -D_GNU_SOURCE -D_XOPEN_SOURCE=700 -I. -Ilayer0

# --- TOXIC NEON & ARCH JUNKIE COLOR DEFINITIONS ---
C_RESET   = \033[0m
C_BOLD    = \033[1m
C_TOXIC   = \033[1;32m
C_NEON    = \033[1;35m
C_CYAN    = \033[1;36m
C_YELLOW  = \033[1;33m
C_RED     = \033[1;31m
C_PURPLE  = \033[35m

# --- STAGING DIRECTORY (_install/) ---
INSTALL_DIR = _install
BIN_DIR     = $(INSTALL_DIR)/bin
LIB_DIR     = $(INSTALL_DIR)/lib
INC_DIR     = $(INSTALL_DIR)/include

LAYER0_SOURCES = $(filter-out layer0/utility_md5sums.c, $(wildcard layer0/*.c))
LAYER0_OBJS    = $(LAYER0_SOURCES:.c=.l0.o)

PACFIEND_SOURCES = pacfiend_cli.c pacfiend_config.c pacfiend_db.c pacfiend_fsm.c
PACFIEND_OBJS    = $(PACFIEND_SOURCES:.c=.pf.o)

CRACKPKG_SOURCES = crackpkg_cli.c crackpkg_builder.c crackpkg_pack.c
CRACKPKG_OBJS    = $(CRACKPKG_SOURCES:.c=.ck.o)

all: banner pacfiend crackpkg
	@mkdir -p $(BIN_DIR) $(LIB_DIR) $(INC_DIR)
	@cp -f pacfiend $(BIN_DIR)/pacfiend
	@cp -f crackpkg $(BIN_DIR)/crackpkg
	@if [ -f omnivault.h ]; then cp -f omnivault.h $(INC_DIR)/omnivault.h; fi
	@printf "$(C_TOXIC)$(C_BOLD)==> [Arch Junkie Status] Mainline complete. Pacfiend & Crackpkg staged in $(INSTALL_DIR)/!$(C_RESET)\n"

banner:
	@printf "$(C_NEON)$(C_BOLD)==============================================================================$(C_RESET)\n"
	@printf "$(C_TOXIC)$(C_BOLD)  PACFIEND & CRACKPKG — THE ARCH LINUX DEPENDENCY JUNKIE FORGE$(C_RESET)\n"
	@printf "$(C_NEON)  'Mainlining .pkg.tar.zst straight into the alternate root since 2026.'$(C_RESET)\n"
	@printf "$(C_NEON)$(C_BOLD)==============================================================================$(C_RESET)\n"

layer0/%.l0.o: layer0/%.c
	@printf "$(C_TOXIC)  CC  [PACF-L0]  $<$(C_RESET)\n"
	@$(CC) $(CFLAGS) -c $< -o $@

%.pf.o: %.c
	@printf "$(C_NEON)  CC  [PACF-CLI] $<$(C_RESET)\n"
	@$(CC) $(CFLAGS) -DPACFIEND_STANDALONE_BUILD -c $< -o $@

%.ck.o: %.c
	@printf "$(C_RED)  CC  [CRACK]    $<$(C_RESET)\n"
	@$(CC) $(CFLAGS) -DCRACKPKG_STANDALONE_BUILD -c $< -o $@

pacfiend: $(PACFIEND_OBJS) $(LAYER0_OBJS)
	@printf "$(C_CYAN)$(C_BOLD)==> [LINK] Linking pacfiend binary ($@)...$(C_RESET)\n"
	@$(CC) $(CFLAGS) $(PACFIEND_OBJS) $(LAYER0_OBJS) -pthread -o pacfiend
	@printf "$(C_TOXIC)  [FIXED] pacfiend loaded and craving packages!$(C_RESET)\n"

crackpkg: $(CRACKPKG_OBJS) $(LAYER0_OBJS)
	@printf "$(C_CYAN)$(C_BOLD)==> [LINK] Linking crackpkg binary ($@)...$(C_RESET)\n"
	@$(CC) $(CFLAGS) $(CRACKPKG_OBJS) $(LAYER0_OBJS) -pthread -o crackpkg
	@printf "$(C_TOXIC)  [READY] crackpkg cooked and ready for alternate-root synthesis!$(C_RESET)\n"

clean:
	@printf "$(C_YELLOW)==> Flushing the crackhouse: purging pacfiend & crackpkg build artifacts...$(C_RESET)\n"
	@rm -f pacfiend crackpkg *.o *.pf.o *.ck.o layer0/*.l0.o *.exe
	@printf "$(C_TOXIC)==> Forge flushed clean. Ready for the next fix.$(C_RESET)\n"

clean-all: clean
	@printf "$(C_RED)==> Deep cleaning pacfiend repo...$(C_RESET)\n"
	@rm -rf _install *.log

.PHONY: all banner clean clean-all
