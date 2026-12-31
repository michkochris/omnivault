# <img src="./docs/gemini-svg.svg" width="32" height="32" align="absmiddle" alt="Omnivault" /> Omnivault multi-call binary

[![libc: musl](https://img.shields.io/badge/Libc-musl-blue.svg)](https://musl.libc.org/)
[![Standard: C89 / C90](https://img.shields.io/badge/Standard-C89%20%2F%20C90-blue.svg)](https://en.wikipedia.org/wiki/ANSI_C)
[![Language: C](https://img.shields.io/badge/Language-C-blue.svg)](https://github.com/michkochris/runepkg)
[![FFI: C++](https://img.shields.io/badge/FFI-C%2B%2B-blue.svg)](https://isocpp.org/)
[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](https://www.gnu.org/licenses/gpl-3.0)

> [!TIP]
> `BUILD STATE:` `SLOW STEADY DELIBERATE STABLE`  
> `STATUS:` `[████████░░░░░░░░] 50%` `PROGRESS: SLOW STEADY DELIBERATE STABLE`
> ```text
> [!] 5-Layer Multi-Repository Architecture Synchronized & Decoupled.
> ```
> 🍃 Solid core foundation established. Deliberate, long-haul expansion of extended applet features and musl-libc toolchain hardening...

---

🧊 **Omnivault is truly a high-octane, NOS-grade pure C89 low-level core, extended high-level C++20 FFI architecture with first-class Dual-Toolchain optimizations — classic GNU/Linux GCC (`-O3`, LTO, IPA-PTA, `-fno-plt`, PGO) by default and full Clang/LLVM (`-O3`, ThinLTO, `lld`, PGO, BOLT) on demand.**

💻 **Full-featured:** Unlike size-constrained multi-call tools, **omnivault** does not optimize for tiny applet footprints and builds extended clean-room implementations of full-featured desktop utility suites.

---

🛡️ **GPLv3:** is the platinum shield of open source software and freedom—turning code into a permanent public asset that protects builders and users from patent warfare and locked-down hardware.

💎 **Gemini AI Architect:** Designed and architected with **Gemini** as the primary AI coding agent, Omnivault introduces a pristine 5-layer multi-repository hierarchy (with 3 internal engine tiers), human-understandable sci-fi outer space module naming, and a Dual-Toolchain NOS Link-Time Optimization (GCC LTO + Clang ThinLTO) pipeline with zero nested directory bloat.

---

🧱 **`arch-utils` (Layer 0 Systems Archetype):** More than a utility suite, **`arch-utils`** is the deterministic, zero-dependency ANSI C89 architectural blueprint (`libarchutils.a`) beneath the entire ecosystem—providing zero-copy `utility_slice` views, O(1) `utility_arena` lifetimes & string interning, a 7-mode pull lexer, Pratt expression evaluation, a ReDoS-proof Pike regex VM, bounded Myers diff/confined patch, and native compression/PQC cryptography. Every upper-layer tool—from bare-metal rescue applets and scripting engines to `echelon`, `omniash`, and `ccc`—instantiates this exact substrate with zero external runtime dependencies.

---

🪐 **Echelon /INIT upper echelon init**

**Two-tier split:** Solarus (low-level pure C89, zero-heap PID 1) and Titan (high-level C++20 FFI supervisor)...

**Echelon** is a two-tier, self-healing Linux init and supervision architecture built inside omnivault: first a zero-heap pure C89 PID 1 core (`omni_solaris.c`, `/INIT`) handles early mounts, coldplug, and fault recovery ladders, while a full-featured C++20 FFI supervisor (`omni_titan.cc`, Upper Echelon) provides service lifecycle supervision, dependency ordering, daemon orchestration, and `OMNI-SPEECH` IPC coordination.

---

☯︎ **The (omni-science) of `omniash`**, the **omnivault** shell, is that it is (**"everywhere, with-in, built-in"**)—silently sitting inside **omnivault**, all around, all knowing of things that concern a **basic Linux system.** At first glance, it looks like some tiny insignificant **sh** just sitting there, Zero-noise / Zero-day, asking for nothing. Until you actually use it. Beneath that silent surface is **high-grade, computer-science-level engineering in pure C89, bridged by a C++20 FFI, and fused together with Dual-Toolchain GCC/Clang NOS optimizations.**

<small>☯︎ **"So that when you use it, you realize it isn't just tagging-along, it's taking over..."**</small>

<small>☯︎ **"omniash is a surprisingly superior, strictly POSIX-compliant powerhouse shell that rivals Bash by somehow eliminating everything Bash got wrong through precise, systematic design choices."**</small>

<small>🔍 **"This is the truth:** what this is turning into is nothing like I’ve ever seen in **systems development.** The word **omni** isn’t just a prefix anymore—it’s the **entire reality of the architecture."** <sub>[Christopher Michko](https://github.com/michkochris)</sub></small>

---

🔥 **Omnivault** is engineered to incinerate the performance bottlenecks, macro-heavy spaghetti code, and architectural bloat of legacy multi-call binaries (**BusyBox**) through rigorous scientific engineering and uncompromising compiler synergy.

💩 **Unlike BusyBox:** which remains trapped in a decades-old obsession with shaving off kilobytes at the expense of crippling every utility it touches, handing users stripped-down, feature-starved applets that break the moment you expect real Linux behavior, a rigid shell that chokes on modern scripts, and an archaic init system still clinging to brittle, sequential relics—all locked behind an outdated GPLv2-only license that leaves the door wide open for corporate Tivoization and locked-down hardware. Worse than the stagnant code itself is the dead-end culture maintaining it: a closed-off, unresponsive clique of sad, lonely developers who couldn't even muster the basic decency to reply to multiple emails I sent to the official BusyBox mailing list, or acknowledge my genuine community work such as my GPLv2 GitHub repos **busybox_apt** and **busybox_pacman**. For me this is personal and pure BEEF 🥩

---

## 🏛️ Global Multi-Repository Architecture (The 5-Layer, 5-Repo Hierarchy)

`omnivault` acts as **Layer 1** (the central stateful engine and master source of truth) sitting directly above **Layer 0 (`arch-utils`)**:

```text
                  +-----------------------------------+
                  |      arch-utils (Layer 0)         |
                  | Pure C89 Bare-Metal Rescue Engine |
                  +-----------------+-----------------+
                                    |
                                    v
+-----------------------+ +--------------------+ +-----------------------+
|  THE LINUX TRIFECTA   | |                    | |  EXPORT PIPELINE &    |
| (Package Fuel Drive)  | |     OMNIVAULT      | |  OMNIVAULT APPLET     |
|                       | |      (Layer 1)     | |     CAPABILITIES      |
| [1] runepkg (Debian)  | |                    | |                       |
|     .deb Payloads     |---> Master Stateful  |---> export_>_arch-utils |
|                       | |  Package Engine &  | |  export_>_runepkg     |
| [2] util_dvf (RPM)    | | Multicall Applet   | |  export_>_util_dvf    |
|     .rpm Payloads     |--->   Dispatcher     |---> export_>_echelon    |
|                       | |                    | |                       |
| [3] pacfiend (Arch)   | |                    | |  * omniash POSIX Sh   |
|     .pkg.tar.zst      | |                    | |  * SIMD grep / vi     |
+-----------------------+ +---------+----------+ +-----------------------+
                                    |
                                    v
                  +-----------------------------------+
                  |        Echelon (Layer 4)          |
                  | Dedicated Init & Supervisor System|
                  | Solarus PID 1 & Titan Supervisor  |
                  +-----------------------------------+
```

| Global Layer | Repository / Component | Primary Role & Modules | Precise Architecture & Design Purpose |
| :--- | :--- | :--- | :--- |
| **Layer 0: Bare-Metal Rescue Bedrock** | **`arch-utils`** | Pure ANSI C89 Rescue Suite (`utility_psychic`, `utility_*matter`, `utility_pack`, `utility_hash`, `utility_defensive`, `utility_util`). | **The Bare-Metal Foundation:** Zero external library dependencies, zero state/DB requirements, strict C89 purity (`make check-purity`). Holds all low-level filesystem primitives, archive unpacking, `usrmerge` alignment, and memory safety. Runs in standalone emergency recovery mode or initramfs. |
| **Layer 1: Multicall Applet Engine & Stateful Floor** | **`omnivault`** | **1. C89 Applet Floor:** `init`, `mount`, `cp`, `mv`, `rm`, `mkdir`, `tar`, `ar`, `gzip`, `xz`, `zstd`, `grep`, `vi`, `omni_solaris`.<br>**2. Stateful Engine:** `omni_state`, `omni_storage`, `omni_config`, `omni_completion`.<br>**3. Export Pipeline:** `export_>_arch-utils.sh`, `export_>_runepkg.sh`, `export_>_util_dvf.sh`, `export_>_echelon.sh`. | **Master Multicall Engine & Directional Sync Source:** Powers 50+ full-featured desktop applets, zero-heap PID 1 init floor, 8-state transactional FSM engine, and multi-format package database. Houses the automated `export_>_*` directional pipeline that syncs updated code downstream. |
| **Layer 2: Downstream Package Managers & Source Forges** | **`runepkg`**, **`util_dvf`**, **`pacfiend`** | **1. Debian:** `runepkg` (binary CLI) + **`runas`** (Debian Source Mana Fiend for CLFS builds).<br>**2. RPM:** `dvf` (manager) + **`util_dvf`** (RPM/CPIO builder).<br>**3. Arch:** `pacfiend` (ALPM manager) + **`crackpkg`** (Arch `makepkg` source builder). | **Indefinitely Separated Distro Package Managers & Toolchain Forges:** Independent distribution-specific package managers and source package build engines. Consumes Layer 0 (`arch-utils`) and Layer 1 (`omnivault`) via compatibility shims without dragging in unused distribution tools, fueling `omnivault`'s engine growth. |
| **Layer 3: Extended C++20 FFI Performance Engines** | **`omnivault`** / **`runepkg`** | `omniash` POSIX shell, `omni_nebula.cc` (multi-threaded streaming), SIMD `grep`, `omni_index.cc` (Patricia Trie), `omni_titan.cc` (supervisor), `omni_tui.cc`, parallel HTTP downloader (`libcurl` on host builds). | **High-Level Performance Weaved via C ABI:** High-level C++20 engines weaved back into Layer 1 (`omnivault`) and Layer 2 (`runepkg` / `runas`) across the flat `extern "C"` ABI bridge (`omni_bridge.h`). Provides multi-threading, SIMD pattern matching, parallel downloads, and Patricia Trie lookup while preserving pure C89 minimal mode (`WITH_CPP=0`). |
| **Layer 4: Dedicated Init System & Supervisor** | **`Echelon`** | Solarus zero-heap ANSI C89 PID 1 floor (`omni_solaris.c`) + Titan C++20 DAG supervisor (`omni_titan.cc`). | **The Apex Dedicated Init System:** Fully isolated, self-healing init system and daemon supervisor (`_install/sbin/init`), completely decoupled from package managers (`-DECHELON_STANDALONE_INIT`), growing independently into the ultimate system boot architecture. |

---

## ⚙️ `omnivault` Internal Engine Tiers (Flat File Architecture)

All implementation files sit **completely flat** inside `omnivault/omnivault/`, while all build outputs and binaries are cleanly staged into `_install/`:

| Engine Tier | Language | Modules | Core Responsibility |
| :--- | :--- | :--- | :--- |
| **Tier 1: Metal & Kernel Floor** | **Pure C89** | `omni_core.c`<br>`omni_solaris.c`<br>`omni_orbit.c`<br>`omni_vanguard.c`<br>`omni_vector.c`<br>`omni_matrix.c`<br>`utility_*matter.c` | **PID 1 & Syscalls:** Direct Linux syscall wrappers, Upper Echelon PID 1 root initialization (`omni_solaris.c`), signal reaping (`SIGCHLD`), mounts (`omni_orbit.c`), module loading (`omni_vanguard.c`), signaling (`omni_vector.c`), and core file primitives (`omni_matrix.c`). Zero heap allocation (`malloc`-free) in PID 1. The `utility_*matter.c` modules provide base atomic rescue capabilities. |
| **Tier 2: Stateful Subsystems & FFI Bridge** | **C89 / C++** | `omni_state.c`<br>`omni_storage.c`<br>`omni_config.c`<br>`omni_completion.c`<br>`utility_pack.c`<br>`utility_psychic.c`<br>`utility_defensive.c`<br>`omni_bridge.h`<br>`omnivault.h` | **State & Interoperability:** Core C89 subsystems handling stateful database storage, 8-state FSM transactions, cascading config, and CLI autocompletion alongside Layer 0 predictive path logic (`utility_psychic.c`), path jailing (`utility_defensive.c`), and package payloads (`utility_pack.c`), plus the flat `extern "C"` ABI bridge connecting the C89 dispatcher to C++ subsystems, and the master header (`omnivault.h`). |
| **Tier 3: Heavy Lifter Engines** | **Pure C++20** | `omni_nebula.cc`<br>`omni_pulsar.cc`<br>`omni_quasar.cc`<br>`omni_horizon.cc`<br>`omni_ion.cc`<br>`omni_titan.cc`<br>`omni_index.cc`<br>`omni_tui.cc` | **Complex Logic:** POSIX shell (`omniash`), multi-threaded archive streaming (`tar`), SIMD text pattern matching (`grep`), text editor (`vi`), network stack (`ping`/`httpd`/`wget`), hybrid binary autocomplete Patricia Trie, daemon supervisor (`titan`), and Terminal UI (`tui`). |

---

## 🛠️ Build & Compilation Instructions (Dual-Toolchain NOS: GCC Default + Clang)

Omnivault ships with **first-class dual-toolchain auto-detection** across all 6 Makefiles (`Makefile` and `Makefile.<repo>`), delivering racing-grade **Nitrous Oxide (NOS)** compiler optimizations out of the box for both **GCC** and **Clang**:

- **Default (Standard GNU/Linux — GCC First):** Automatically selects `gcc` / `g++` (falling back to `clang` / `clang++` if GCC is absent) with `-O3`, `-flto=auto`, `-fuse-linker-plugin`, `-fipa-pta`, `-fdevirtualize-at-ltrans`, `-fno-semantic-interposition`, `-fno-plt`, 32-byte function/loop alignment, and GCC PGO.
- **Clang / LLVM NOS Mode:** Automatically activates whenever `TOOLCHAIN=clang` or `CC=clang` (or `clang-XX`) is passed, enabling `-O3`, `-flto=thin`, `-fvectorize`, `-fno-semantic-interposition`, `lld`, Clang PGO, and LLVM BOLT.

### Host System Requirements (Debian / Kali)
Run inside `omnivault/` before building (each dependency script automatically runs `./version.sh` to verify your host toolchain):
```bash
cd omnivault/

./basic_depends.sh    # Standard GNU/Linux GCC toolchain + core build tools
./clang_depends.sh    # Optional: Clang / LLVM + lld toolchain
./musl_depends.sh     # Optional: Static musl libc (musl-gcc) toolchain
./version.sh          # Check host toolchain & C89/C++20 compiler sanity
```

### Build & Staging Commands
Navigate into `omnivault/` and build straight out of the box:

```bash
cd omnivault/

# 1. Default GNU/Linux build (auto-detects GCC first with full LTO + IPA-PTA NOS flags)
make all

# 2. Switch to Clang / LLVM ThinLTO + lld (either syntax works cleanly)
make TOOLCHAIN=clang all
CC=clang CXX=clang++ make all

# 3. Explicitly force GCC (or a versioned compiler) via standard GNU Make vars
make TOOLCHAIN=gcc all
CC=gcc CXX=g++ make all

# 4. Build all 59 individual standalone applet executables in _install/standalone/
make all-standalone

# 5. Optional: Host-tuned native CPU optimization (-march=native) or size opt (-Os)
make NATIVE=1 all
make SIZE_OPT=1 all

# 6. Optional: Static musl libc build
make STATIC=1 all

# 7. Optional: Profile-Guided Optimization (PGO — works with both GCC and Clang!)
make pgo
make TOOLCHAIN=clang pgo

# 8. Optional: Clang Static Analysis (scan-build) & LLVM BOLT binary reordering
make analyze
make TOOLCHAIN=clang bolt

# 9. Sync & build all 5 downstream sibling repositories (arch-utils, echelon, pacfiend, runepkg, util_dvf)
./sync_and_build_all.sh

# Deep clean all intermediates and staging directory
make clean-all
```

### Staged Artifact Layout (`_install/` — Zero Symlinks):
- `_install/bin/omnivault` — Master multi-call binary (62 registered applets, including `arch-utils` & `perlz`)
- `_install/standalone/` — Individual standalone applet executables (`init`, `mount`, `sh`, `diff`, `patch`, `grep`, `expr`, `doctor`, `tar`, `vi`, etc.)
- `_install/lib/libomnivault.so` — Reusable shared systems library
- `_install/lib/libarchutils.a` — Pure ANSI C89 Layer 0 static archive
- `_install/include/omnivault.h` — Master umbrella header

---

## ⚡ Binary Autocomplete

`omnivault` ships a built-in `--completion-script` generator and a ready-to-source `bashrc` helper inside `omnivault/` that puts `_install/bin` on your `PATH` and activates live tab-completion across all registered applets and flags.

```bash
# Instant setup in the current shell (from omnivault/)
source ./bashrc

# Persist across new terminals
echo "source $(pwd)/bashrc" >> ~/.bashrc

# Or, if omnivault is installed system-wide, add directly to ~/.bashrc:
eval "$(omnivault --completion-script)"
```

---

## 💎 Using `libomnivault.so` in External Projects

`libomnivault.so` exposes the entire Omnivault core engine as an embeddable dynamic library. External applications (C, C++, Rust, Python, Go, Android JNI) can run full-featured Linux applets in-memory without spawning child processes.

---

### 📚 Comprehensive API & ABI Documentation

For complete, junior-friendly tutorials, code examples (C, C++, Python, Rust), and deep-dive binary ABI specifications, refer to our dedicated documentation inside the `docs/` directory of each repository:
- **[API Reference & Developer Guide (`docs/API.md`)](docs/API.md)**
- **[Universal C ABI Specification (`docs/ABI.md`)](docs/ABI.md)**

---

## Philosophy & Contract

*Built with ❤️ for the GNU/Linux community. **omnivault** treats Linux utilities as building blocks rather than strict impossible things to build again. There is no reason why you can't and should when it comes to license, GPLv3 offers a chance to do things better, freedom from greedy patent people, hardware lock-down hooligans and other shenanigans...*

*Developed from years of experience with Custom Cross Linux From Scratch (CLFS), using my knowledge and intellect as an old school GNU Linux enthusiast and as a programmer.* 🧙 [michkochris@gmail.com](mailto:michkochris@gmail.com)

<img src="./docs/omni-logo-wide.svg?v=9" width="100%" alt="Omnivault" />
