# `omni-m4` Implementation Plan (POSIX Macro Processor on Layer 0 `arch-utils`)

## 1. Architectural Placement: Should `m4` Go Inside `arch-utils`?

**Short answer:** Keep **`libarchutils.a` locked** as the pure Layer 0 primitive library, and wire `m4` (`omni_m4.h` / `omni_m4.c`) as a **shared pure ANSI C89 applet** linked into **both** `omnivault m4` and `arch-utils m4` (the exact same pattern we just used for `ccc_frontend.c`).

| Layer | What Lives There | Why |
| :--- | :--- | :--- |
| **Layer 0 Library (`libarchutils.a`)** | **Locked** (`utility_lexer`, `utility_expr`, `utility_arena`, `utility_slice`, `utility_hashtable`, `utility_security`, ...) | Stays a pure, zero-I/O primitive floor with zero bloat for downstream consumers (`echelon`, `pacfiend`, `runepkg`, `util_dvf`, `perlz`, `ccc`). |
| **`omni_m4.h` / `omni_m4.c`** | Pure ANSI C89 POSIX `m4` engine (links `libarchutils.a`) | Directly rehearses `ccc_pp` (pushback stack, macro arg collection, recursion caps, diversions) and feeds real stress-testing back into `utility_lexer` & `utility_expr`. |
| **CLI Surfaces** | Wired into `arch_utils_main.c` (`arch-utils m4`) **and** `omni_cli.c` (`omnivault m4`) | Available in bare-metal rescue / `autoconf` / CLFS bootstrap (`arch-utils m4`) AND the unified userland (`omnivault m4`). |

**Decision Check:** Confirm if you want `m4` wired into **both** `arch-utils m4` and `omnivault m4` (recommended), or strictly `omnivault m4` only.

---

## 2. Layer 0 `arch-utils` Primitives Already Ready for `m4`

Layer 0 was already engineered with `m4` in mind—zero duplicate engines needed:

* **`utility_lexer_cfg_m4()`** (`utility_lexer.c`): Pre-configured with `` lquote=` ``, `rquote='`, `comment_start=#`, `EMIT_WS`, `EMIT_NEWLINE`, `EMIT_COMMENTS`, and `NESTED_QUOTES`.
* **`utility_lexer_set_quotes()` & `utility_lexer_set_comments()`**: Direct runtime backing for `changequote(l, r)` and `changecom(s, e)`.
* **`utility_expr_eval(..., UTILITY_EXPR_WRAP32)`** (`utility_expr.h`): 32-bit signed two's-complement wraparound arithmetic built specifically for POSIX `m4 eval()`.
* **`utility_arena_t` & `utility_intern_t`**: Deterministic macro-table and expansion-frame allocation with hard `UTILITY_ERR_SEC_BOMB_CAP` ceilings.
* **`utility_security`**: Path confinement and recursion/expansion depth bomb caps (preventing infinite macro loops like `define(a, a)a`).

---

## 3. Proposed Design (`omni_m4.h` + `omni_m4.c`)

All code strictly pure ANSI C89 (`-std=c89 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef`), zero external libs.

### Core Engine Components
1. **Bounded Pushback Input Stack (`m4_input_stack_t`)**
   * Stack of input frames (files, `-D` pre-defs, and re-scanned macro expansions).
   * Hard nesting depth cap (`M4_MAX_EXPANSION_DEPTH = 256`) and total output byte cap (`M4_MAX_OUTPUT_BYTES = 64 MiB`) to fail closed on macro bombs.
2. **Macro Symbol Table (`m4_symtab_t`)**
   * Supports `pushdef` / `popdef` definition stacks per macro name (not just flat `define`/`undefine`), plus built-in dispatch pointers.
   * Positional parameter substitution (`$0`, `$1..$9`, `$#`, `$*`, `$@`).
3. **Argument Collector**
   * Triggered when an expanded macro name is immediately followed by `(`.
   * Tracks balanced parentheses and nested quotes (skipping leading whitespace per POSIX `m4`), collecting arguments into a scratch `utility_arena_t` mark and rewinding on return.
4. **Output Diversions (`divert(0..9)` / `undivert` / `divnum`)**
   * Diversion `0` streams to `stdout`; diversions `1..9` buffer in arena-backed growable buffers; negative diversion (`-1`) discards output.
   * `undivert` flushes numbered diversions (or all `1..9` at EOF).

### Built-In Macro Inventory (POSIX Core)
* **Definitions:** `define`, `undefine`, `defn`, `pushdef`, `popdef`, `ifdef`, `ifelse`
* **Lexing & Input Control:** `dnl` (handled as a macro keyword, never a raw comment prefix so `dnl_foo` stays an identifier!), `changequote`, `changecom`, `include`, `sinclude`
* **Arithmetic & Strings:** `eval` (via `utility_expr` `UTILITY_EXPR_WRAP32` + radix/min-width formatting), `incr`, `decr`, `len`, `index`, `substr`, `translit`
* **Diversions & Control:** `divert`, `undivert`, `divnum`, `m4exit`, `m4wrap`, `errprint`, `shift`, `dumpdef`
* **CLI Flags:** `-D name[=val]`, `-U name`, `-I dir`, `-s` (sync lines), `-h` / `--help`, `-` / stdin, and multiple input files.

---

## 4. Proposed File Changes

| Action | File | Purpose |
| :--- | :--- | :--- |
| **[NEW]** | `omnivault/omnivault/omni_m4.h` | Public C89 API (`omni_m4_run_stream`, `omni_m4_main`) |
| **[NEW]** | `omnivault/omnivault/omni_m4.c` | Pure ANSI C89 POSIX `m4` engine built on Layer 0 `arch-utils` |
| **[NEW]** | `omnivault/omnivault/ztestsuite/test_omni_m4.c` | Strict C89 unit & adversarial test suite (nested quotes, `changequote`, `changecom`, `dnl` vs `dnl_foo`, `pushdef`/`popdef`, `ifelse`, `eval` WRAP32, `divert`/`undivert`, recursion bomb cap) |
| **[MODIFY]** | `omnivault/omnivault/arch_utils_main.c` | Wire `arch-utils m4` subcommand (if approved) |
| **[MODIFY]** | `omnivault/omnivault/omni_cli.c` + `Makefile` + `omni_build_columns.sh` | Wire `omnivault m4` applet + `make test-m4` target |
| **[MODIFY]** | `omnivault/omnivault/Makefile.arch-utils` + `export_>_arch-utils.sh` | Export & build `omni_m4.c` + `make test-m4` (if wired into `arch-utils`) |

---

## 5. Verification Plan

1. **Strict ANSI C89 Build:** `make clean-all && make all arch-utils` (zero warnings under `-std=c89 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef`).
2. **Unit & Adversarial Suite (`make test-m4`):**
   * Basic `define`, `$1..$9`, `$#`, `$*`, `$@`, `undefine`, `ifdef`, `ifelse`
   * `pushdef` / `popdef` shadow stacks & `shift` recursion
   * Nested quoting (`` ``nested'' ``), `changequote([, ])`, `changecom(/*, */)`
   * `dnl` discard-to-newline while preserving `dnl_foo` identifiers
   * `eval()` backed by `UTILITY_EXPR_WRAP32` (including `INT32_MIN / -1` and hex/radix output)
   * `divert(-1)`, `divert(1..9)`, `undivert`, and automatic EOF flush
   * Bomb caps: infinite recursion (`define(a, a)a`) fails closed cleanly without stack overflow or OOM
3. **Differential Check against Host `m4` (if installed):** Compare `arch-utils m4` output byte-for-byte against GNU `m4` on a shared POSIX test fixture.
4. **Full Sync & Export:** Run `make export-all` and verify `arch-utils` and `omnivault` stay 100% green.
