# <img src="./docs/perlz-tiny-logo.svg" width="32" height="32" align="absmiddle" alt="Omnivault" /> perlz — Multi-Threaded Micro-Perl

[![Version: v1.0](https://img.shields.io/badge/Version-v1.0-06b6d4?style=flat-square&labelColor=072636)](#verification)
[![Libc: musl static](https://img.shields.io/badge/Libc-musl%20static-06b6d4?style=flat-square&labelColor=072636)](https://musl.libc.org/)
[![Standard: ANSI C89 / C90](https://img.shields.io/badge/Standard-ANSI%20C89%20%2F%20C90-06b6d4?style=flat-square&labelColor=072636)](https://en.wikipedia.org/wiki/ANSI_C)
[![Dependencies: Zero](https://img.shields.io/badge/Dependencies-Zero-06b6d4?style=flat-square&labelColor=072636)](#core-capabilities)
[![License: GPLv3 Platinum Shield](https://img.shields.io/badge/License-GPLv3%20Platinum%20Shield-06b6d4?style=flat-square&labelColor=072636)](https://www.gnu.org/licenses/gpl-3.0)

> [!TIP]
> `BUILD STATE:` `SLOW STABLE`  
> `STATUS:` `[██░░░░░░░░] 15%` `PROGRESS: SLOW STEADY STABLE`
> ```text
> [!] 3-Tier C89/C++20 embedding ABI.
> ```
> 🍃 Solid core foundation established...

**🐪 `perlz` is a clean-room GPLv3, multi-threaded micro-Perl runtime for Linux and embedded systems, written in strict ANSI C89 and powered by Layer 0 `arch-utils`.**

🛡️ **GPLv3:** is the platinum shield of open source software and freedom — turning code into a permanent public asset that protects builders and users from patent warfare and locked-down hardware.

💎 **Gemini AI Architect:** Designed and architected with **Gemini** as the preferred primary AI coding agent, maintaining a clean flat C89 tree and compile-time C++20 ABI locks.

🤍 **White-Hat (Precision):** Zero external shared libraries, zero `<ctype.h>` locale leakage, strict `-std=c89 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef`, zero `getenv()` inside `libperlz`, and `nm -u` symbol purity audits.

## <img src="./docs/arch-utils-icon.svg" width="32" height="32" align="absmiddle" alt="Arch-Utils" /> Powered by `arch-utils` (Layer 0)

**arch-utils** is the zero-dependency, pure ANSI C89 Layer 0 systems foundation that `perlz` is built on. By supplying the core engines directly — lexing, arenas, linear-time Pike VM regex, codecs, hashing, diff, and TLS 1.3 networking — `arch-utils` lets `perlz` stay lean, self-contained, and statically linkable with zero external libraries.

**perlz** compiles in to a single zero-dependency static `musl` binary `perlz`, providing embeddable libraries (`libperlz.a` / `libperlz.so`), and an optional C++20 RAII header (`perlz.hpp`). 

**Beyond** standalone scripting and systems automation, `perlz` is actively used to push and refine `arch-utils` layer 0 lexing and parsing — providing fuel to develop the **`omniash`** shell.

## <img src="./docs/perlz-tiny-logo.svg" width="32" height="32" align="absmiddle" alt="perlz" /> Build & Installation

### Host System Requirements (Debian / Kali)
Run inside `perlz/` before building (each dependency script automatically runs `./version.sh` to verify your host toolchain):

```sh
cd perlz

./basic_depends.sh    # Standard GNU/Linux GCC toolchain + core build tools
./clang_depends.sh    # Optional: Clang / LLVM + lld toolchain
./musl_depends.sh     # Optional: Static musl libc (musl-gcc) toolchain
./version.sh          # Check host toolchain & C89/C++20 compiler sanity
```

### Build & Stage
All build artifacts stage cleanly inside `_install/` with zero symlinks.

```sh
# Default build (auto-detects gcc or clang) -> _install/bin/perlz, libperlz.a, libperlz.so
make all

# Optional: Select custom compiler (e.g., Clang)
export CC=<cc>
export CXX=<cxx>

# Optional: Override compiler (gcc, clang, tcc)
make TOOLCHAIN=<cc> all
make CC=<cc> CXX=<cxx> all

# Build statically linked musl binary & static libraries (musl-gcc)
make musl-all
make STATIC=1 perlz

# Strip staged binaries and shared libraries inside _install/
make strip

# Install to /usr/local (or custom PREFIX / DESTDIR)
sudo make install
make PREFIX=/opt/perlz install
make DESTDIR=/tmp/pkgroot PREFIX=/usr install

# Uninstall or clean
sudo make uninstall
make clean        # remove object files
make clean-all    # also remove _install/
```

---

## <img src="./docs/perlz-tiny-logo.svg" width="32" height="32" align="absmiddle" alt="Omnivault" /> Usage

![perlz CLI Usage](./docs/perlz-usage-logo.svg)

`perlz` executes `.pl` script files directly (including `#!/usr/local/bin/perlz` shebangs), inline `-e` one-liners, `-n`/`-p` stream filters, and pure-Perl `.pm` modules.

```sh
# Run .pl scripts directly
perlz script.pl
perlz -p filter.pl input.txt

# One-liners & -n / -p stream filters (lexical $_, standalone m// & s///)
perlz -e 'say "hello from perlz";'
perlz -pe 'next if m/^#/; s/foo/BAR/g' input.txt

# Pure-Perl .pm modules via -I or PERLZ_PATH (never implicitly searches '.')
PERLZ_PATH="/opt/perlz/lib" perlz -e 'use MyUtil qw(greet); say greet("world");'
perlz --no-env -I ./lib script.pl

# Built-in Layer 0 virtual modules (zero disk I/O)
perlz -e 'use Digest::SHA qw(sha256_hex); say sha256_hex("omnivault");'
```



| Flag / Env | Description |
| :--- | :--- |
| `-e <code>` | Run inline `perlz` code |
| `-n` / `-p` | Loop over input lines with lexical `$_` (`-p` auto-prints; `next` skips, `last` exits) |
| `-I <dir>` | Add `.pm` module search directory (up to 16 dirs) |
| `PERLZ_PATH` | Colon-separated `.pm` search path (CLI only; ignored with `--no-env`) |
| `--no-net` | Disable network access (`http_get` fails closed) |
| `-v`, `-h` | Print version or help |

---

## ⚡ Binary Autocomplete

A ready-to-source `bashrc` helper is included inside `perlz/` to add `_install/bin` to your `PATH` and enable tab-completion for `perlz` flags, `-I` include directories, and `.pl` scripts.

```sh
# Instant setup in the current shell (from perlz/)
source ./bashrc

# Persist across new terminals
echo "source $(pwd)/bashrc" >> ~/.bashrc
```

---

## <img src="./docs/perlz-tiny-logo.svg" width="32" height="32" align="absmiddle" alt="Omnivault" /> Architectural Design Choices

`perlz` keeps Perl's strengths in text processing, regex, and rapid systems scripting while systematically avoiding the 11 historical C-level design traps of Perl 5 (see [perl5_pitfalls.txt](perlz/perl5_pitfalls.txt) for the full breakdown):

| Area | Perl 5 Legacy Pitfall | `perlz` Clean-Room Architecture |
| :--- | :--- | :--- |
| **1. Global State** | Process-global `PL_*` variables & `dTHX` / `pTHX` / `aTHX` macro soup | Zero mutable globals; explicit `perlz_thr_t *` and `const perlz_prog_t *` context pointers everywhere |
| **2. Concurrency** | `ithreads` deep-cloning the entire interpreter (`perl_clone()`) per thread | Immutable shared `const perlz_prog_t` + isolated zero-GIL OS threads & mutex-refcounted bounded channels |
| **3. Value Model** | Polymorphic `SV` upgrade hierarchy (`PVIV`/`PVMG`/`MAGIC`) that mutates on read | Flat, fixed-size tagged `perlz_val_t`; values never mutate on read and carry zero `MAGIC` chains |
| **4. Memory & Lifetimes** | Non-atomic `SvREFCNT` churn and silent reference-cycle leaks | Thread-local `utility_arena_t` + metered OWNED values with deterministic teardown; deep-copied channel messages |
| **5. Execution Engine** | Pointer-chasing heap `OP *` tree (`op_next` indirect calls) | Compact, contiguous flat bytecode array (`uint32_t` ops) with compile-time constant folding via `utility_expr` |
| **6. Lexer & Parser** | 13,000-line context-sensitive `toke.c` + runtime `BEGIN` grammar mutation | One-way pipeline (`utility_lexer` -> recursive-descent + Pratt parser); bare `/pat/` scoped strictly to `=~`/`!~` |
| **7. Regex Engine** | Backtracking `regexec.c` (exponential ReDoS) & global `$&` copy penalty | Linear-time Layer 0 Pike VM (`utility_regex`) with thread-local, subject-pinned `$0..$15` slices |
| **8. Action-at-a-Distance** | Process-global punctuation variables (`$/`, `$,`, `$\`, `$_`) | Strictly lexical/thread-local `$_` and explicit parameters on all Layer 0 I/O & codec intrinsics |
| **9. Embedding ABI** | Exposing raw `SV*`/`AV*`/`HV*` internals to XS (permanent ABI freeze) | Opaque 3-Tier C89 ABI (`perlz_api_abi.h`, `-fvisibility=hidden`) + header-only `perlz.hpp`; binary XS rejected |
| **10. Type & Module Safety** | `wantarray` ambiguity, silent `"foo" == "bar"` coercion, runtime `@INC` / `open("\|cmd")` | Strict `my` variables, explicit `==` vs `eq`, compile-time `.pm` linking via `PERLZ_PATH`, and `ALLOW_IO`/`ALLOW_NET` sandbox gates |
| **11. Build System** | 25,000-line `Configure` maze and `#ifdef` explosion | Deterministic `Makefile` targeting strict ANSI C89 and static `musl` atop `libarchutils.a` |

---

## Philosophy & Contact

*Built with ❤️ for the GNU/Linux community. **`perlz`** treats scripting as a clean, embeddable systems building block — fast, static-linkable, and free of decades of legacy runtime debt.*

Developed from years of experience with Custom Cross Linux From Scratch (CLFS), **`perlz`** pairs classic Unix text-processing ergonomics with modern zero-GIL concurrency and strict Layer 0 C89 discipline.

🧙 Christopher Michael Michko [michkochris@gmail.com](mailto:michkochris@gmail.com)

<img src="./docs/perlz-wide-logo.svg?v=9" width="100%" alt="Omnivault" />