# <img src="./docs/a-de-regt-icon.svg" width="32" height="32" align="absmiddle" alt="a-de-regt" /> a-de-regt — A Decent Regex Recker (`-Wshadow`)

[![Libc: musl static](https://img.shields.io/badge/Libc-musl%20static-06b6d4?style=flat-square&labelColor=f1f5f9)](https://musl.libc.org/)
[![Standard: ANSI C89 / C90](https://img.shields.io/badge/Standard-ANSI%20C89%20%2F%20C90-0284c7?style=flat-square&labelColor=f1f5f9)](https://en.wikipedia.org/wiki/ANSI_C)
[![Language: Pure C](https://img.shields.io/badge/Language-Pure%20C-38bdf8?style=flat-square&labelColor=f1f5f9)](https://github.com/michkochris/a-de-regt)
[![Dependencies: Zero](https://img.shields.io/badge/Dependencies-Zero-94a3b8?style=flat-square&labelColor=f1f5f9)](#build--installation)
[![License: GPLv3 Platinum Shield](https://img.shields.io/badge/License-GPLv3%20Platinum%20Shield-0891b2?style=flat-square&labelColor=f1f5f9)](https://www.gnu.org/licenses/gpl-3.0)

> [!TIP]
> `BUILD STATE:` `STEADY STABLE`  
> `STATUS:` `[████████████████] 100%` `PROGRESS: Co-Equal Layer 0 Engine Live`
> ```text
> [!] A Decent Regex Recker — Co-Equal Layer 0 (-Wshadow) Language, Regex & Diagnostic Engine
> ```
> 🍃 Standalone zero-dependency release of the `arch-utils` dual-engine language & regex core...

🧙 **`a-de-regt`** (*"A Decent Regex Recker"*) is the **Co-Equal Layer 0 `-Wshadow` Engine** paired with **`arch-utils`** (`-Werror`). Built in strict, clean-room ANSI C89 with zero external dependencies, it provides a deterministic Pike VM regex engine, multi-language semantic IDE scanner (`c89`, `perl`, `lua`, `sh`, `regex`, `diff`, `log`), classic GCC-style `file:line:col:` caret diagnostics (`ok:`, `note:`, `warning:`, `error:`), a real-time ANSI syntax stream lens, a pure POSIX PTY wrapper (`posix_openpt`/`grantpt`/`unlockpt`/`ptsname` — zero `-lutil`), and a zero-`ncurses` interactive prompt editor.

🤍 **Why Standalone?** Inside the Omnivault ecosystem, **`arch-utils`** is a **Dual-Engine Layer 0 Architecture**:
- **`arch-utils` (`-Werror` Metal Floor):** Bare-metal systems rescue, compression codecs, post-quantum TLS 1.3, tri-distro package recovery, and the core slice/arena/lexer substrate.
- **`a-de-regt` (`-Wshadow` Language, Regex & Diagnostic Engine):** Semantic code scanning, lexical shadowing & delimiter verification, Pike VM regex X-ray, ANSI terminal lens, and pure POSIX PTY/prompt tooling.

Rather than keeping this engine locked away inside a monolithic systems suite, we export **`a-de-regt`** as its own clean, zero-dependency standalone repository and library (`liba-de-regt.a` / `liba-de-regt.so`) — because we don't want to be selfish with such power.

🛡️ **Strict Purity Contract:** Zero `ncurses`, zero `-lutil`, zero `libdl`, zero `pthread`, zero `libstdc++`, zero `<ctype.h>` locale leakage, zero `getenv()` inside `liba-de-regt`, zero symlinks in `_install/`, strict `-std=c89 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef`, ASan + UBSan clean (0 leaks, 0 UB), and static `musl-gcc` verified.

---

## <img src="./docs/a-de-regt-icon.svg" width="32" height="32" align="absmiddle" alt="a-de-regt" /> Build & Installation

### Host System Requirements (Debian / Kali)
Run inside `a-de-regt/` before building (each dependency script automatically runs `./version.sh` to verify your host toolchain):

```sh
cd a-de-regt

./basic_depends.sh    # Standard GNU/Linux GCC toolchain + core build tools
./clang_depends.sh    # Optional: Clang / LLVM + lld toolchain
./musl_depends.sh     # Optional: Static musl libc (musl-gcc) toolchain
./version.sh          # Check host toolchain & C89 compiler sanity
```

### Build & Stage
All build artifacts stage cleanly inside `_install/` with zero symlinks.

```sh
# Default build (auto-detects gcc or clang) -> _install/bin/a-de-regt, liba-de-regt.a, liba-de-regt.so
make all

# Optional: Override compiler (gcc, clang)
make TOOLCHAIN=clang all
make CC=gcc all

# Build statically linked musl binary & static library (musl-gcc)
make musl-all
make STATIC=1 binary

# Run purity, ELF/symbol hygiene audit & dual-split test suite
make check-purity
make audit-aderegt
make test-aderegt-split

# Strip staged binary and shared library inside _install/
make strip

# Install to /usr/local (or custom PREFIX / DESTDIR)
sudo make install
make PREFIX=/opt/a-de-regt install
make DESTDIR=/tmp/pkgroot PREFIX=/usr install

# Uninstall or clean
sudo make uninstall
make clean        # remove object files
make clean-all    # also remove _install/
```

---

## <img src="./docs/a-de-regt-icon.svg" width="32" height="32" align="absmiddle" alt="a-de-regt" /> Usage

![a-de-regt CLI Usage](./docs/a-de-regt-usage-logo.svg)

`a-de-regt` ships as a single self-contained binary with five focused subcommands (`scan`, `stream`, `xray`, `wrap`, `prompt`):

```sh
# 1. Semantic IDE scan (default: bright-green functions/types, cyan regexes, purple -Wshadow, red errors)
a-de-regt scan source.c
a-de-regt scan -Werror script.pl

# 2. Full forensic per-token trace (raw byte offsets, decoded strings/numbers, operators, sigils, pairs)
a-de-regt scan -Wtoken script.pl
a-de-regt scan -Wregex -Wdelim -Wshadow source.c

# 3. Real-time ANSI syntax stream lens (pipe any compiler, diff, log, or source file)
a-de-regt stream source.c
git diff | a-de-regt stream --lang=diff

# 4. Pike VM regex X-ray (highlights exact matches & capture groups)
a-de-regt xray --pattern='([A-Za-z_][A-Za-z0-9_]*)\s*\(' source.c

# 5. Pure POSIX PTY wrapper (colorizes live TTY output & supports expect/send automation)
a-de-regt wrap -- ./my_tool --verbose
a-de-regt wrap --expect='Password:' --send='secret\n' -- ./interactive_cli

# 6. Zero-ncurses interactive prompt editor demo
a-de-regt prompt --demo
```

---

## ⚡ Binary Autocomplete

`a-de-regt` includes a ready-to-source `bashrc` helper inside `a-de-regt/` that puts `_install/bin` on your `PATH` and activates bash tab-completion for all subcommands (`scan`, `stream`, `xray`, `wrap`, `prompt`), GCC-style `-W*` flags, and `--lang=` modes.

```sh
# Instant setup in the current shell (from a-de-regt/)
source ./bashrc

# Persist across new terminals
echo "source $(pwd)/bashrc" >> ~/.bashrc
```

---

## <img src="./docs/a-de-regt-icon.svg" width="32" height="32" align="absmiddle" alt="a-de-regt" /> Using `liba-de-regt.a` & `liba-de-regt.so` in External Projects

`liba-de-regt.a` and `liba-de-regt.so` expose the entire Co-Equal Layer 0 `-Wshadow` engine as an embeddable, zero-dependency pure C89 library. Compilers, shells, interpreters (`perlz`, `luaz`, `ccc`, `omniash`), and developer tools can link directly against `liba-de-regt` to gain:
- Classic GCC-style `file:line:col:` caret diagnostics (`a-de-regt_diag.h`)
- Deterministic Pike VM regex compilation & matching (`a-de-regt_regex.h`)
- Multi-language semantic & structural scanning (`a-de-regt_precise_lens.h`, `a-de-regt_lexer.h`, `a-de-regt_xray.h`)
- Pure POSIX PTY & zero-`ncurses` terminal prompt primitives (`a-de-regt_pty.h`, `a-de-regt_tty.h`, `a-de-regt_prompt.h`)

```c
#include "a-de-regt_diag.h"
#include "a-de-regt_regex.h"
```

```sh
gcc -std=c89 -I_install/include app.c _install/lib/liba-de-regt.a -o app
```

---

## Philosophy & Contact

🔮 **Origin & Dedication:** *This project came together one night before bed while looking at my GitHub's single follower — my only personal developer friend in real life — and deciding to build something clean, sharp, and genuinely useful as a dedication to him.*

*Built with 🤍 for the old-school GNU/Linux community. **`a-de-regt`** proves that serious regex, diagnostic, and terminal tooling does not need bloated dependencies, `ncurses`, or opaque runtimes — just clean, inspectable ANSI C89 protected under **GPLv3**.*

🧙 [michkochris@gmail.com](mailto:michkochris@gmail.com)

<img src="./docs/a-de-regt-wide.svg" width="100%" alt="a-de-regt" />
