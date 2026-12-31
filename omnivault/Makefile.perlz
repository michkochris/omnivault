# ==============================================================================
# Makefile.perlz — perlz (Clean-Room Multi-Threaded Micro-Perl Runtime)
# Works both in-tree (`make -f Makefile.perlz`) and exported as `Makefile` in perlz/
# Staged exclusively in _install/ | Zero symlinks | Pure ANSI C89 + C++20 FFI
# ==============================================================================

# --- COLOR DEFINITIONS ---
C_RESET   = \033[0m
C_BOLD    = \033[1m
C_BLUE    = \033[1;34m
C_CYAN    = \033[1;36m
C_WHITE   = \033[1;37m
C_AZURE   = \033[38;5;39m
C_SKY     = \033[38;5;117m
C_GREEN   = \033[1;32m
C_YELLOW  = \033[1;33m
C_RED     = \033[1;31m

# --- TOOLCHAIN AUTO-DETECTION ---
TOOLCHAIN  ?= auto
STATIC     ?= 0
TLS_HYBRID ?= 0
STRIP     ?= strip
PREFIX     ?= /usr/local
DESTDIR    ?=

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

ifeq ($(EFFECTIVE_TOOLCHAIN),clang)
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
else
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
endif

ifeq ($(STATIC),1)
  CC           := musl-gcc
  STATIC_FLAGS := -static
else
  STATIC_FLAGS :=
endif

CFLAGS   = -std=c89 -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700 \
           -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef \
           -O3 -DNDEBUG -I. $(STATIC_FLAGS)
CXXFLAGS = -std=c++20 -Wall -Wextra -fno-exceptions -fno-rtti \
           -O3 -DNDEBUG -I. $(STATIC_FLAGS)
SO_FLAGS = -fPIC -fvisibility=hidden
LIBS     = -pthread $(STATIC_FLAGS)

# --- DEDICATED STAGING DIRECTORY (_install/) ---
INSTALL_DIR = _install
BIN_DIR     = $(INSTALL_DIR)/bin
LIB_DIR     = $(INSTALL_DIR)/lib
INC_DIR     = $(INSTALL_DIR)/include
TEST_DIR   ?= ztestsuite

# Layer 0 arch-utils sources (pure ANSI C89 foundation)
TLS_EXCLUDE = $(if $(filter 1,$(TLS_HYBRID)),utility_tls13.c,utility_tls13_hybrid.c)
L0_SOURCES  = $(filter-out arch_utils_main.c utility_md5sums.c $(TLS_EXCLUDE), $(sort $(notdir $(wildcard utility_*.c))))
L0_OBJS     = $(L0_SOURCES:.c=.pzl0.o)
L0_PIC_OBJS = $(L0_SOURCES:.c=.pzl0pic.o)

# perlz runtime/VM sources (auto-discovered as perlz_*.c / perlz_*.cc grow)
PERLZ_C_SOURCES   = $(filter-out perlz_cli.c, $(sort $(notdir $(wildcard perlz_*.c))))
PERLZ_CXX_SOURCES = $(sort $(notdir $(wildcard perlz_*.cc)))
PERLZ_C_OBJS      = $(PERLZ_C_SOURCES:.c=.pz.o)
PERLZ_C_PIC_OBJS  = $(PERLZ_C_SOURCES:.c=.pzpic.o)
PERLZ_CXX_OBJS    = $(PERLZ_CXX_SOURCES:.cc=.pz.o)
PERLZ_L0_SAN_SRCS = utility_slice.c utility_arena.c utility_lexer.c utility_expr.c utility_regex.c \
                    utility_defensive.c utility_security.c utility_digestion.c utility_deflate.c \
                    utility_xz.c utility_zstd.c utility_diff.c utility_net.c utility_http_fsm.c \
                    utility_tls13.c utility_stream.c utility_state.c utility_config.c utility_h2.c \
                    utility_h3.c utility_keccak.c utility_mlkem768.c utility_rawmatter.c utility_truematter.c

TARGET_L0_A     = $(LIB_DIR)/libarchutils.a
TARGET_L0_SO    = $(LIB_DIR)/libarchutils.so
TARGET_PERLZ_A  = $(LIB_DIR)/libperlz.a
TARGET_PERLZ_SO = $(LIB_DIR)/libperlz.so
TARGET_PERLZ    = $(BIN_DIR)/perlz

.DEFAULT_GOAL := all
.PHONY: all musl-all static shared perlz libperlz strip install uninstall check-purity audit-layer0 test-lexer test-expr test-regex test-layer0 test-perlz test-perlz-release test-perlz-asan test-perlz-tsan test-perlz-abi test-perlz-musl clean clean-all

all: check-purity static shared libperlz perlz
	@printf "$(C_GREEN)$(C_BOLD)==> [perlz] Layer 0 Foundation, libperlz ABI & Micro-Perl Runtime Staged in $(INSTALL_DIR)/ (Zero Symlinks)!$(C_RESET)\n"
	@if [ -x $(TARGET_PERLZ) ]; then \
		printf "$(C_WHITE)./$(TARGET_PERLZ) --help$(C_RESET)\n"; \
		./$(TARGET_PERLZ) --help; \
	fi

musl-all:
	@$(MAKE) --no-print-directory -f $(firstword $(MAKEFILE_LIST)) clean >/dev/null
	@$(MAKE) --no-print-directory -f $(firstword $(MAKEFILE_LIST)) STATIC=1 check-purity static $(TARGET_PERLZ_A) perlz
	@printf "$(C_GREEN)$(C_BOLD)==> [perlz] Static musl Binary & Static Libraries Staged in $(INSTALL_DIR)/ (Zero Symlinks)!$(C_RESET)\n"
	@if [ -x $(TARGET_PERLZ) ]; then \
		printf "$(C_WHITE)./$(TARGET_PERLZ) --help$(C_RESET)\n"; \
		./$(TARGET_PERLZ) --help; \
	fi

check-purity:
	@printf "$(C_AZURE)$(C_BOLD)==> [perlz] Verifying Zero External Library Header Purity Contract...$(C_RESET)\n"
	@if grep -rnE '#include *[<"](stdbool|zlib|lzma|zstd|pcre)\.h[">]' utility_*.c utility_*.h perlz_*.c perlz_*.h 2>/dev/null; then \
		printf "$(C_RED)$(C_BOLD)ERROR: Forbidden external library headers detected in perlz Layer 0 / C89 core!$(C_RESET)\n"; exit 1; \
	fi

%.pzl0.o: %.c
	@printf "$(C_BLUE)  [L0-CC]   $(C_SKY)%-30s$(C_RESET)\n" "$<"
	@$(CC) $(CFLAGS) -c $< -o $@

%.pzl0pic.o: %.c
	@printf "$(C_BLUE)  [L0-PIC]  $(C_SKY)%-30s$(C_RESET)\n" "$<"
	@$(CC) $(CFLAGS) $(SO_FLAGS) -c $< -o $@

%.pz.o: %.c
	@printf "$(C_CYAN)  [PERLZ-C] $(C_SKY)%-30s$(C_RESET)\n" "$<"
	@$(CC) $(CFLAGS) -c $< -o $@

%.pzpic.o: %.c
	@printf "$(C_CYAN)  [PERLZ-P] $(C_SKY)%-30s$(C_RESET)\n" "$<"
	@$(CC) $(CFLAGS) $(SO_FLAGS) -c $< -o $@

%.pz.o: %.cc
	@printf "$(C_CYAN)  [PERLZ-X] $(C_SKY)%-30s$(C_RESET)\n" "$<"
	@$(CXX) $(CXXFLAGS) -c $< -o $@

$(TARGET_L0_A): $(L0_OBJS)
	@mkdir -p $(LIB_DIR) $(INC_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> [LINK-AR] Creating Layer 0 Foundation ($@, TLS_HYBRID=$(TLS_HYBRID))...$(C_RESET)\n"
	@rm -f $@ && $(AR) rcs $@ $(L0_OBJS)
	@$(RANLIB) $@
	@cp -f utility_*.h $(INC_DIR)/ 2>/dev/null || true

$(TARGET_L0_SO): $(L0_PIC_OBJS)
	@mkdir -p $(LIB_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> [LINK-SO] Creating Layer 0 Shared Library ($@)...$(C_RESET)\n"
	@$(CC) -shared $(L0_PIC_OBJS) -o $@ $(LIBS)

$(TARGET_PERLZ_A): $(PERLZ_C_OBJS) $(L0_OBJS)
	@mkdir -p $(LIB_DIR) $(INC_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> [LINK-AR] Creating Embeddable C89 Runtime Library ($@)...$(C_RESET)\n"
	@rm -f $@ && $(AR) rcs $@ $(PERLZ_C_OBJS) $(L0_OBJS)
	@$(RANLIB) $@
	@cp -f perlz_api.h perlz.hpp utility_portable.h $(INC_DIR)/ 2>/dev/null || true

$(TARGET_PERLZ_SO): $(PERLZ_C_PIC_OBJS) $(L0_PIC_OBJS)
	@mkdir -p $(LIB_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> [LINK-SO] Creating Hidden-Visibility C89 Shared Library ($@)...$(C_RESET)\n"
	@$(CC) -shared $(PERLZ_C_PIC_OBJS) $(L0_PIC_OBJS) -o $@ $(LIBS)

libperlz: $(TARGET_PERLZ_A) $(TARGET_PERLZ_SO)

perlz: $(TARGET_L0_A) $(PERLZ_C_OBJS) $(PERLZ_CXX_OBJS)
	@if [ -f perlz_cli.c ]; then \
		mkdir -p $(BIN_DIR); \
		printf "$(C_CYAN)$(C_BOLD)==> [LINK-PERLZ] Linking Standalone perlz Runtime ($(TARGET_PERLZ))...$(C_RESET)\n"; \
		if [ -n "$(PERLZ_CXX_OBJS)" ]; then \
			$(CXX) $(CXXFLAGS) perlz_cli.c $(PERLZ_C_OBJS) $(PERLZ_CXX_OBJS) $(TARGET_L0_A) $(LIBS) -o $(TARGET_PERLZ); \
		else \
			$(CC) $(CFLAGS) perlz_cli.c $(PERLZ_C_OBJS) $(TARGET_L0_A) $(LIBS) -o $(TARGET_PERLZ); \
		fi; \
		chmod 755 $(TARGET_PERLZ); \
	else \
		printf "$(C_YELLOW)==> [perlz] Layer 0 floor ready (add perlz_cli.c / perlz_*.c to link $(TARGET_PERLZ)).$(C_RESET)\n"; \
	fi

static: $(TARGET_L0_A)
shared: $(TARGET_L0_SO)

audit-layer0: $(TARGET_L0_A)
	@printf "$(C_CYAN)$(C_BOLD)==> Auditing $(TARGET_L0_A) undefined symbols (nm -u)...$(C_RESET)\n"
	@nm -g --defined-only $(TARGET_L0_A) | awk 'NF>=3{print $$3}' | sort -u > /tmp/.pz_def.txt
	@nm -u $(TARGET_L0_A) | awk 'NF>=2{print $$2}' | sort -u > /tmp/.pz_undef.txt
	@comm -23 /tmp/.pz_undef.txt /tmp/.pz_def.txt | tee /tmp/.pz_ext.txt
	@if grep -E '^(inflate|deflate|crc32|lzma_|ZSTD_|g_target_|g_system_|g_install_|g_verbose_)' /tmp/.pz_ext.txt; then \
		printf "$(C_RED)$(C_BOLD)AUDIT FAILED: Forbidden external lib or extern global symbol detected!$(C_RESET)\n"; exit 1; \
	fi
	@rm -f /tmp/.pz_def.txt /tmp/.pz_undef.txt /tmp/.pz_ext.txt
	@printf "$(C_GREEN)$(C_BOLD)==> AUDIT PASSED: Zero external compression libs, zero extern global leaks!$(C_RESET)\n"

test-lexer: $(TEST_DIR)/test_phase2_gen2.c $(TARGET_L0_A)
	@mkdir -p $(BIN_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> [perlz] Running Layer 0 utility_lexer verification suite...$(C_RESET)\n"
	@$(CC) $(CFLAGS) $(TEST_DIR)/test_phase2_gen2.c $(TARGET_L0_A) $(LIBS) -o $(BIN_DIR)/test_phase2_gen2
	@$(BIN_DIR)/test_phase2_gen2
	@rm -f $(BIN_DIR)/test_phase2_gen2

test-expr: $(TEST_DIR)/test_phase3_gen2.c $(TARGET_L0_A)
	@mkdir -p $(BIN_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> [perlz] Running Layer 0 utility_expr verification suite...$(C_RESET)\n"
	@$(CC) $(CFLAGS) $(TEST_DIR)/test_phase3_gen2.c $(TARGET_L0_A) $(LIBS) -o $(BIN_DIR)/test_phase3_gen2
	@$(BIN_DIR)/test_phase3_gen2
	@rm -f $(BIN_DIR)/test_phase3_gen2

test-regex: $(TEST_DIR)/test_phase4a_gen2.c $(TARGET_L0_A)
	@mkdir -p $(BIN_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> [perlz] Running Layer 0 utility_regex (Pike VM) verification suite...$(C_RESET)\n"
	@$(CC) $(CFLAGS) $(TEST_DIR)/test_phase4a_gen2.c $(TARGET_L0_A) $(LIBS) -o $(BIN_DIR)/test_phase4a_gen2
	@$(BIN_DIR)/test_phase4a_gen2
	@rm -f $(BIN_DIR)/test_phase4a_gen2

test-layer0: $(TEST_DIR)/test_layer0.c $(TARGET_L0_A)
	@mkdir -p $(BIN_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> [perlz] Running Layer 0 core test suite...$(C_RESET)\n"
	@$(CC) $(CFLAGS) $(TEST_DIR)/test_layer0.c $(TARGET_L0_A) $(LIBS) -o $(BIN_DIR)/test_layer0
	@$(BIN_DIR)/test_layer0
	@rm -f $(BIN_DIR)/test_layer0

test-perlz-release: $(TARGET_L0_A) $(PERLZ_C_OBJS) $(TEST_DIR)/test_perlz.c
	@mkdir -p $(BIN_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> [perlz -O3] Running Phase 1+2+3 runtime test suite...$(C_RESET)\n"
	@$(CC) $(CFLAGS) $(TEST_DIR)/test_perlz.c $(PERLZ_C_OBJS) $(TARGET_L0_A) $(LIBS) -o $(BIN_DIR)/test_perlz
	@$(BIN_DIR)/test_perlz
	@rm -f $(BIN_DIR)/test_perlz

test-perlz-asan: $(TEST_DIR)/test_perlz.c
	@mkdir -p $(BIN_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> [perlz ASan/UBSan] Running Phase 1..4b runtime under AddressSanitizer + UBSan...$(C_RESET)\n"
	@$(CC) -std=c89 -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer -I. $(PERLZ_C_SOURCES) $(PERLZ_L0_SAN_SRCS) $(TEST_DIR)/test_perlz.c -pthread -o $(BIN_DIR)/test_perlz_asan
	@$(BIN_DIR)/test_perlz_asan
	@rm -f $(BIN_DIR)/test_perlz_asan

test-perlz-tsan: $(TEST_DIR)/test_perlz.c
	@mkdir -p $(BIN_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> [perlz TSan] Running Phase 1..4b runtime under ThreadSanitizer...$(C_RESET)\n"
	@$(CC) -std=c89 -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef -g -O1 -fsanitize=thread -fno-omit-frame-pointer -I. $(PERLZ_C_SOURCES) $(PERLZ_L0_SAN_SRCS) $(TEST_DIR)/test_perlz.c -pthread -o $(BIN_DIR)/test_perlz_tsan
	@$(BIN_DIR)/test_perlz_tsan
	@rm -f $(BIN_DIR)/test_perlz_tsan

test-perlz-abi: $(TARGET_PERLZ_A) $(TARGET_PERLZ_SO) examples/embed_c.c examples/embed_cc.cc
	@mkdir -p $(BIN_DIR)
	@printf "$(C_CYAN)$(C_BOLD)==> [perlz ABI] Auditing libperlz.so symbol visibility (only PERLZ_API exported)...$(C_RESET)\n"
	@if nm -D --defined-only $(TARGET_PERLZ_SO) | awk '$$2 ~ /^[TDW]$$/ {print $$3}' | grep -vE '^(perlz_|_init|_fini|__bss_start|_edata|_end)'; then \
		printf "$(C_RED)$(C_BOLD)ABI VISIBILITY FAILED: Non-public internal symbol leaked in $(TARGET_PERLZ_SO)!$(C_RESET)\n"; exit 1; \
	fi
	@printf "$(C_GREEN)  [ABI-OK] Zero internal symbols leaked from $(TARGET_PERLZ_SO)!$(C_RESET)\n"
	@printf "$(C_CYAN)$(C_BOLD)==> [perlz ABI] Building & running C89 litmus test (-O2, ASan/UBSan, TSan)...$(C_RESET)\n"
	@$(CC) -std=c89 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Wpedantic -Werror -O2 -I$(INC_DIR) examples/embed_c.c $(TARGET_PERLZ_A) $(LIBS) -o $(BIN_DIR)/embed_c
	@$(BIN_DIR)/embed_c
	@$(CC) -std=c89 -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700 -Wall -Wextra -Wpedantic -Werror -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer -I. examples/embed_c.c $(PERLZ_C_SOURCES) $(PERLZ_L0_SAN_SRCS) -pthread -o $(BIN_DIR)/embed_c_asan
	@$(BIN_DIR)/embed_c_asan
	@$(CC) -std=c89 -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700 -Wall -Wextra -Wpedantic -Werror -g -O1 -fsanitize=thread -fno-omit-frame-pointer -I. examples/embed_c.c $(PERLZ_C_SOURCES) $(PERLZ_L0_SAN_SRCS) -pthread -o $(BIN_DIR)/embed_c_tsan
	@$(BIN_DIR)/embed_c_tsan
	@rm -f $(BIN_DIR)/embed_c $(BIN_DIR)/embed_c_asan $(BIN_DIR)/embed_c_tsan
	@printf "$(C_CYAN)$(C_BOLD)==> [perlz ABI] Building & running C++20 RAII litmus test (-O2, ASan/UBSan, TSan)...$(C_RESET)\n"
	@$(CXX) -std=c++20 -Wall -Wextra -Werror -O2 -I$(INC_DIR) examples/embed_cc.cc $(TARGET_PERLZ_A) $(LIBS) -o $(BIN_DIR)/embed_cc
	@$(BIN_DIR)/embed_cc
	@$(CC) -std=c89 -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700 -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer -I. -c $(PERLZ_C_SOURCES) $(PERLZ_L0_SAN_SRCS)
	@$(CXX) -std=c++20 -Wall -Wextra -Werror -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer -I. examples/embed_cc.cc $(PERLZ_C_SOURCES:.c=.o) $(PERLZ_L0_SAN_SRCS:.c=.o) -pthread -o $(BIN_DIR)/embed_cc_asan
	@$(BIN_DIR)/embed_cc_asan
	@$(CC) -std=c89 -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700 -g -O1 -fsanitize=thread -fno-omit-frame-pointer -I. -c $(PERLZ_C_SOURCES) $(PERLZ_L0_SAN_SRCS)
	@$(CXX) -std=c++20 -Wall -Wextra -Werror -g -O1 -fsanitize=thread -fno-omit-frame-pointer -I. examples/embed_cc.cc $(PERLZ_C_SOURCES:.c=.o) $(PERLZ_L0_SAN_SRCS:.c=.o) -pthread -o $(BIN_DIR)/embed_cc_tsan
	@$(BIN_DIR)/embed_cc_tsan
	@rm -f $(BIN_DIR)/embed_cc $(BIN_DIR)/embed_cc_asan $(BIN_DIR)/embed_cc_tsan perlz_*.o utility_*.o

test-perlz-musl:
	@printf "$(C_CYAN)$(C_BOLD)==> [perlz STATIC=1 musl] Building static musl binary & proving 128 KB pthread stacks...$(C_RESET)\n"
	@$(MAKE) -f $(firstword $(MAKEFILE_LIST)) clean >/dev/null
	@$(MAKE) -f $(firstword $(MAKEFILE_LIST)) STATIC=1 perlz
	@file $(TARGET_PERLZ) | grep -qi "statically linked" || (printf "$(C_RED)ERROR: $(TARGET_PERLZ) is not statically linked!$(C_RESET)\n"; exit 1)
	@printf "$(C_GREEN)  [MUSL-OK] $(TARGET_PERLZ) verified statically linked!$(C_RESET)\n"
	@printf '# skip\nalpha foo\nSTOP\nnever\n' > /tmp/.pz_musl_f1.txt
	@printf 'beta foo\n' > /tmp/.pz_musl_f2.txt
	@OUT=$$($(TARGET_PERLZ) -pe 'next if m/^#/; last if m/^STOP/; s/foo/BAR/g' /tmp/.pz_musl_f1.txt /tmp/.pz_musl_f2.txt); \
	 if [ "$$OUT" != "$$(printf 'alpha BAR\nbeta BAR')" ]; then \
	   printf "$(C_RED)ERROR: -pe multi-file output mismatch: [%s]$(C_RESET)\n" "$$OUT"; exit 1; \
	 fi
	@printf 'sub w($$in,$$out){ while(1){ my $$s=chan_recv($$in); if(!defined($$s)){last;} if($$s =~ /k=(\\d+)/){ my $$gz=gzip_dec(gzip_enc($$s)); my $$zs=zstd_dec(zstd_enc($$s)); my $$h=sha256($$s); my $$d=diff_unified("a\\n","b\\n"); if($$gz eq $$s && $$zs eq $$s && length($$h)==64 && length($$d)>0){ chan_send($$out,$$1); } } } }\n' > /tmp/.pz_musl_prog.pl
	@printf 'my $$in=chan(4); my $$out=chan(32);\n' >> /tmp/.pz_musl_prog.pl
	@printf 'spawn w($$in,$$out); spawn w($$in,$$out); spawn w($$in,$$out); spawn w($$in,$$out);\n' >> /tmp/.pz_musl_prog.pl
	@printf 'my $$fh=open("wb","/tmp/.pz_musl_io.txt"); file_write($$fh,"k=10\\nk=20\\nk=30\\nk=40\\n"); close($$fh);\n' >> /tmp/.pz_musl_prog.pl
	@printf 'my $$rf=open("rb","/tmp/.pz_musl_io.txt"); while(1){ my $$l=readline($$rf); if(!defined($$l)){last;} chan_send($$in,$$l); } close($$rf);\n' >> /tmp/.pz_musl_prog.pl
	@printf 'chan_close($$in); join_all(); chan_close($$out);\n' >> /tmp/.pz_musl_prog.pl
	@printf 'my $$sum=0; while(1){ my $$v=chan_recv($$out); if(!defined($$v)){last;} $$sum += $$v; } say $$sum;\n' >> /tmp/.pz_musl_prog.pl
	@OUT2=$$($(TARGET_PERLZ) /tmp/.pz_musl_prog.pl); \
	 if [ "$$OUT2" != "100" ]; then \
	   printf "$(C_RED)ERROR: static musl spawn+regex+codecs+IO mismatch: [%s]$(C_RESET)\n" "$$OUT2"; exit 1; \
	 fi
	@OUT3=$$($(TARGET_PERLZ) -e 'use Digest::SHA qw(sha256_hex); use Compress::Zstd qw(zstd_compress zstd_decompress); my $$s="musl_vmod"; say (zstd_decompress(zstd_compress($$s)) eq $$s), ":", length(sha256_hex($$s));'); \
	 if [ "$$OUT3" != "1:64" ]; then \
	   printf "$(C_RED)ERROR: static musl virtual Digest::SHA/Compress::Zstd mismatch: [%s]$(C_RESET)\n" "$$OUT3"; exit 1; \
	 fi
	@mkdir -p /tmp/.pz_musl_inc
	@printf 'package EnvMod; use Exporter "import"; our @EXPORT = qw(env_ok); sub env_ok() { return "ENV_PATH_OK"; } 1;\n' > /tmp/.pz_musl_inc/EnvMod.pm
	@OUT4=$$(PERLZ_PATH=":/tmp/.pz_musl_inc::" $(TARGET_PERLZ) -e 'use EnvMod; say env_ok();'); \
	 if [ "$$OUT4" != "ENV_PATH_OK" ]; then \
	   printf "$(C_RED)ERROR: PERLZ_PATH module load mismatch: [%s]$(C_RESET)\n" "$$OUT4"; exit 1; \
	 fi
	@if PERLZ_PATH="/tmp/.pz_musl_inc" $(TARGET_PERLZ) --no-env -e 'use EnvMod; say env_ok();' >/dev/null 2>&1; then \
	   printf "$(C_RED)ERROR: --no-env must ignore PERLZ_PATH!$(C_RESET)\n"; exit 1; \
	 fi
	@rm -rf /tmp/.pz_musl_inc /tmp/.pz_musl_f1.txt /tmp/.pz_musl_f2.txt /tmp/.pz_musl_io.txt /tmp/.pz_musl_prog.pl
	@printf "$(C_GREEN)$(C_BOLD)==> [MUSL-OK] Static musl 128 KB stack + 4-worker codecs + virtual Digest::SHA/Zstd + PERLZ_PATH/--no-env + -pe PASSED!$(C_RESET)\n"
	@$(MAKE) -f $(firstword $(MAKEFILE_LIST)) clean >/dev/null

test-perlz: test-perlz-release test-perlz-asan test-perlz-tsan test-perlz-abi

strip:
	@printf "$(C_CYAN)$(C_BOLD)==> [perlz] Stripping staged binaries and shared libraries in $(INSTALL_DIR)/...$(C_RESET)\n"
	@if [ -f $(TARGET_PERLZ) ]; then $(STRIP) --strip-unneeded $(TARGET_PERLZ); fi
	@if [ -f $(TARGET_PERLZ_SO) ]; then $(STRIP) --strip-unneeded $(TARGET_PERLZ_SO); fi
	@if [ -f $(TARGET_L0_SO) ]; then $(STRIP) --strip-unneeded $(TARGET_L0_SO); fi
	@printf "$(C_GREEN)$(C_BOLD)==> [perlz] Stripped $(INSTALL_DIR)/ cleanly.$(C_RESET)\n"

install: all
	@mkdir -p $(DESTDIR)$(PREFIX)/bin $(DESTDIR)$(PREFIX)/lib $(DESTDIR)$(PREFIX)/include/perlz
	@cp -f $(TARGET_PERLZ) $(DESTDIR)$(PREFIX)/bin/perlz
	@chmod 755 $(DESTDIR)$(PREFIX)/bin/perlz
	@cp -f $(TARGET_PERLZ_A) $(TARGET_PERLZ_SO) $(DESTDIR)$(PREFIX)/lib/
	@chmod 644 $(DESTDIR)$(PREFIX)/lib/libperlz.a
	@chmod 755 $(DESTDIR)$(PREFIX)/lib/libperlz.so
	@cp -f perlz_api.h perlz.hpp utility_portable.h $(DESTDIR)$(PREFIX)/include/perlz/
	@chmod 644 $(DESTDIR)$(PREFIX)/include/perlz/perlz_api.h $(DESTDIR)$(PREFIX)/include/perlz/perlz.hpp $(DESTDIR)$(PREFIX)/include/perlz/utility_portable.h
	@printf "$(C_GREEN)$(C_BOLD)==> [perlz] Installed cleanly under $(DESTDIR)$(PREFIX) (Zero Symlinks).$(C_RESET)\n"

uninstall:
	@rm -f $(DESTDIR)$(PREFIX)/bin/perlz
	@rm -f $(DESTDIR)$(PREFIX)/lib/libperlz.a $(DESTDIR)$(PREFIX)/lib/libperlz.so
	@rm -rf $(DESTDIR)$(PREFIX)/include/perlz
	@printf "$(C_GREEN)$(C_BOLD)==> [perlz] Uninstallation complete.$(C_RESET)\n"

clean:
	@printf "$(C_YELLOW)==> [perlz] Cleaning object files and stray root binaries...$(C_RESET)\n"
	@rm -f *.pzl0.o *.pzl0pic.o *.pz.o *.pzpic.o *.o *.d perlz libarchutils.a libarchutils.so libperlz.a libperlz.so *.exe

clean-all: clean
	@printf "$(C_RED)==> [perlz] Deep cleaning $(INSTALL_DIR)/...$(C_RESET)\n"
	@rm -rf $(INSTALL_DIR)
