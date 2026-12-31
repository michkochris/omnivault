# <img src="./docs/arch-utils-icon.svg" width="32" height="32" align="absmiddle" alt="Arch-Utils" /> arch-utils — Linux Rescue Archetype

[![Libc: musl static](https://img.shields.io/badge/Libc-musl%20static-06b6d4?style=flat-square&labelColor=f1f5f9)](https://musl.libc.org/)
[![Standard: ANSI C89 / C90](https://img.shields.io/badge/Standard-ANSI%20C89%20%2F%20C90-0284c7?style=flat-square&labelColor=f1f5f9)](https://en.wikipedia.org/wiki/ANSI_C)
[![Language: Pure C](https://img.shields.io/badge/Language-Pure%20C-38bdf8?style=flat-square&labelColor=f1f5f9)](https://github.com/michkochris/arch-utils)
[![Dependencies: Zero](https://img.shields.io/badge/Dependencies-Zero-94a3b8?style=flat-square&labelColor=f1f5f9)](#%EF%B8%8F-build--compilation-instructions-pure-c89-purity-contract)
[![License: GPLv3 Platinum Shield](https://img.shields.io/badge/License-GPLv3%20Platinum%20Shield-d4af37?style=flat-square&labelColor=f1f5f9)](https://www.gnu.org/licenses/gpl-3.0)

> [!TIP]
> `BUILD STATE:` `STEADY STABLE`  
> `STATUS:` `[████████████████] 100%` `PROGRESS: Very Good`
> ```text
> [!] Layer 0 White-Hat Jewel of Low-Level GNU Linux systems...
> ```
> 🍃 Good time to build upon arch-utils rescue archetype...

 🧙 **`arch-utils`** is truly a white-hat jewel of Low-Level GNU Linux systems rescue/programming. A zero-dependency, pure ANSI C89 Layer 0 systems bedrock spanning clever cross-arch safety and decontamination, clean-room GPLv3 compression and post-quantum networking, tri-distro packaging, and deterministic lexer/parser archetype built to power shells and compilers.

🤍 **White-Hat Precision:** Zero external shared libraries (`libz`, `liblzma`, `libzstd`, `libcurl`, `libssl`), zero `<stdint.h>` requirement, zero runtime `/usr/bin/*` shellouts, zero symlinks in `_install/`, strict `-std=c89 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef`, ASan + UBSan clean (0 leaks, 0 UB), and verified `nm -u` symbol hygiene across every object file.

🛡️ GPLv3: is the platinum shield of open source software and freedom—turning code into a permanent public asset that protects builders and users from patent warfare and locked-down hardware.

💎 Gemini AI Architect: Designed and architected with Gemini as the preferred primary AI coding agent, arch-utils maintains a pristine flat Layer 0 source tree (utility_*.c / utility_*.h), clean-room implementations of public standards (ANSI C89, POSIX, Linux UAPI, SysV AMD64 psABI, ELF64, RFC 1951/8446/8878/9000/9113/10024, FIPS 180-4/202/203), and rock-solid extern "C" ABI contracts (libarchutils.a & libarchutils.so).

🧊 **arch-utils** is a zero-dependency, pure ANSI C89 `Layer 0 Archetype ` foundation built to do two jobs from one codebase: act as a single static `musl` rescue binary you can drop onto a broken or air-gapped Linux system, and serve as the foundational library (`libarchutils.a` / `libarchutils.so`) that higher-level systems software builds upon. Standalone, it brings clean-room GPLv3 compression codecs, TLS 1.3 networking, tri-distro package recovery solutions for `Debian,` `RPM Based Linux Distro's` and `Arch Linux` (`deb-pkg` · `rpm-pkg` · `arch-pkg`), ELF/usr-merge repair (`doctor`), and solo-rescue text and diff/patch applets into one self-contained executable. As a Layer 0 core, it exports those same audited codecs, protocols, and zero-I/O lexer, expression, regex, and diff engines cleanly to downstream package managers, shells, init systems, and compilers.

🧊 **Layer 0 Systems Archetype:** More than a loose collection of standalone tools, **`arch-utils` is a deterministic, zero-dependency Layer 0 systems archetype** built on a strict ANSI C89 substrate (`libarchutils.a`). Rather than repeating ad-hoc memory management and fragile dynamic linking in every binary, Layer 0 enforces a single architectural blueprint across the entire ecosystem: zero-copy `utility_slice` views, O(1) `utility_arena` memory lifetimes and monotonic string interning, uniform `file:line:col` diagnostics (`utility_diag_t`), and composable engines (7-mode pull lexer, Pratt expression evaluator, Pike VM regex, bounded Myers diff/confined patch, and native compression/PQC cryptography). Every upper-layer binary—from bare-metal rescue applets and scripting engines to `omniash`, `echelon`, and `ccc`—instantiates this exact substrate, guaranteeing predictable, self-contained execution with zero external runtime dependencies.

🧬 **[Lore and Architectural Design Choices](docs/ARCH.md)**

## <img src="./docs/arch-utils-icon.svg" width="32" height="32" align="absmiddle" alt="Arch-Utils" /> Build & Installation

### Host System Requirements (Debian / Kali)
Run inside `arch-utils/` before building (each dependency script automatically runs `./version.sh` to verify your host toolchain):

```sh
cd arch-utils

./basic_depends.sh    # Standard GNU/Linux GCC toolchain + core build tools
./clang_depends.sh    # Optional: Clang / LLVM + lld toolchain
./musl_depends.sh     # Optional: Static musl libc (musl-gcc) toolchain
./version.sh          # Check host toolchain & C89/C++20 compiler sanity
```

### Build & Stage
All build artifacts stage cleanly inside `_install/` with zero symlinks.

```sh
# Default build (auto-detects gcc or clang) -> _install/bin/arch-utils, libarchutils.a, libarchutils.so
make all

# Optional: Select custom compiler (e.g., Clang)
export CC=<cc>

# Optional: Override compiler (gcc, clang, tcc)
make TOOLCHAIN=<cc> all
make CC=<cc> all

# Optional: Enable Hybrid Post-Quantum TLS 1.3 (X25519MLKEM768)
make TLS_HYBRID=1 all

# Build statically linked musl binary & static library (musl-gcc)
make musl-all
make STATIC=1 binary

# Strip staged binaries and shared libraries inside _install/
make strip

# Install to /usr/local (or custom PREFIX / DESTDIR)
sudo make install
make PREFIX=/opt/arch-utils install
make DESTDIR=/tmp/pkgroot PREFIX=/usr install

# Uninstall or clean
sudo make uninstall
make clean        # remove object files
make clean-all    # also remove _install/
```

---

## <img src="./docs/arch-utils-icon.svg" width="32" height="32" align="absmiddle" alt="Arch-Utils" /> Usage

![arch-utils CLI Usage](./docs/arch-utils-usage-logo.svg)

`arch-utils` operates as a single self-contained multi-call binary covering tri-distro package recovery, ELF/usr-merge repair, clean-room compression, POSIX coreutils/text tools, and `ccc` lexer/parser frontends.

```sh
# System rescue & diagnostics (read-only audit by default; --fix applies atomic repairs)
arch-utils psychic-doctor --check-elf --check-db
arch-utils --root=/mnt/rescue psychic-doctor --fix --merge-split

# Tri-distro package recovery (deb-pkg | rpm-pkg | arch-pkg share the same subcommands)
arch-utils deb-pkg --update
arch-utils deb-pkg resolve-tree coreutils
arch-utils --root=/mnt/rescue deb-pkg --install bash coreutils
arch-utils rpm-pkg --status
arch-utils arch-pkg --extract pkg.pkg.tar.zst /tmp/out

# Clean-room archives, codecs & digests (zero external binaries or libs)
arch-utils tar -xzf archive.tar.gz -C /tmp/out
arch-utils zstd -dc payload.zst > payload.bin
arch-utils sha256sum payload.bin

# Coreutils, diff/patch, Pike VM grep, expr, POSIX m4 & embedded perlz
arch-utils diff -u old.c new.c > fix.patch
arch-utils patch -p1 < fix.patch
arch-utils grep -En 'pattern' file.txt
arch-utils m4 -DVER=1.0 template.m4
arch-utils perlz -e 'use Digest::SHA qw(sha256_hex); say sha256_hex("arch-utils");'
arch-utils perlz script.pl

# CCC lexer/parser frontends (C, C++, Java, Fortran, Go, Rust, Zig, Ada, COBOL, XS)
arch-utils ccc_c --parse main.c
arch-utils ccc_xs --emit-c module.xs
```

---

## ⚡ Binary Autocomplete

`arch-utils` ships a built-in shell completion generator (`--completion-script`) and a ready-to-source `bashrc` helper inside `arch-utils/` that puts `_install/bin` on your `PATH` and activates live tab-completion for subcommands, `ccc_*` frontends, flags, and indexed packages.

```sh
# Instant setup in the current shell (from arch-utils/)
source ./bashrc

# Persist across new terminals
echo "source $(pwd)/bashrc" >> ~/.bashrc

# Or, if installed system-wide via `sudo make install`, add directly to ~/.bashrc:
eval "$(arch-utils --completion-script)"
```

---

## ⚙️ Configuration (`arch-utils-config`)

`arch-utils` reads its runtime configuration from `arch-utils-config` (installed to `/etc/arch-utils/arch-utils-config` by `make install`, and overridable per invocation with `--config=<path>` or `ARCH_UTILS_CONFIG_PATH`).

- **Path rules:** Use absolute paths with **no trailing `/`**. Persistent Layer 0 storage lives strictly under `/srv/lib/arch-utils_dir` (never `/var/lib`). Values support automatic `~`, `${VAR}`, and `${pwd}` expansion.
- **Safe-by-default staging:** `install_dir` defaults to `/srv/lib/arch-utils_dir/install_dir` so host `/` is never modified accidentally.
- **Dual live-root safety latch:** Writing to live host root `/` requires **both** `--allow-live-root` (or `allow_live_root=1`) **and** `ARCH_UTILS_ALLOW_LIVE_ROOT=1` exported in the environment.

| Key | Default / Example | Purpose |
| :--- | :--- | :--- |
| `install_dir` | `/srv/lib/arch-utils_dir/install_dir` | Target root for package extraction/install (`/` for live rescue) |
| `arch-utils_db` | `/srv/lib/arch-utils_dir/arch-utils_db` | Binary-neutral Layer 0 DB split into `deb/`, `rpm/`, `arch/` (auto-reanchored under `--root`) |
| `target_arch` | `amd64:x86_64-linux-gnu` | Target architecture + GNU triplet for cross-arch staging & ArchGate ELF checks |
| `target_sysroot` | `/srv/lib/arch-utils_dir/target_sysroot` | Isolated cross-arch sysroot for FHS and dynamic linker verification |
| `dpkg_host` / `rpm_host` / `pacman_host` | `auto` (`auto` \| `none`) | Coordinate read-only with host distro DB or stay fully isolated (`none`) |
| `max_threads` | `4` (`1`–`32`) | Parallel worker count for repository fetches and indexing |
| `allow_live_root` | `0` (`0` \| `1`) | Gate 1 live-root latch (must also export `ARCH_UTILS_ALLOW_LIVE_ROOT=1`) |
| `deb` / `rpm` / `arch` | Mirror URLs | Repository sources for `deb-pkg` (Debian/Kali), `rpm-pkg` (Fedora), and `arch-pkg` (Arch) |

```ini
# Example override without editing /etc/arch-utils/arch-utils-config
ARCH_UTILS_CONFIG_PATH=/etc/arch-utils/arch-utils-config arch-utils deb-pkg --update
```

---

## 🗺️ Using `libarchutils.a` & `libarchutils.so` in External Projects

`libarchutils.a` and `libarchutils.so` expose the entire Layer 0 white-hat substrate as an embeddable, zero-dependency pure C89 library. External applications (C, C++, Rust, Python, Go, Android JNI) can run cross-arch ELF validation, slices, arenas, 7-mode lexing, Pratt expressions, Pike VM regex, bounded Myers diff/patch, clean-room compression, hybrid PQC TLS 1.3, and tri-distro package operations in-memory without spawning external binaries or linking third-party libraries.

### 📚 Comprehensive API & ABI Documentation
For complete, junior-friendly tutorials, code examples (C, C++, Python, Rust), and deep-dive binary ABI specifications, refer to our dedicated documentation inside the `docs/` directory of each repository:
- API Reference & Developer Guide (`docs/API.md`)
- Universal C ABI Specification (`docs/ABI.md`)

---

## Philosophy & Contact

*Built with 🤍 for the old-school GNU/Linux community. **`arch-utils`** is a white-hat jewel of low-level GNU/Linux and embedded systems — clean, inspectable C89 building blocks made to rescue, build, and last without black boxes or lock-in.*

Forged from years of hands-on Custom Cross Linux From Scratch (CLFS) experience and genuine love for the craft, protected under **GPLv3** so low-level systems software stays free and open for everyone.

🧙 [michkochris@gmail.com](mailto:michkochris@gmail.com)

<img src="./docs/arch-utils-wide.svg" width="100%" alt="Arch-Utils" />
