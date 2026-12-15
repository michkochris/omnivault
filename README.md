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

🧊 **Omnivault is truly a high octane, high performance pure C89 low-level core, extended high-level C++ FFI architecture with Clang optimizations using LTO (ThinLTO / Full LTO).**

💻 **Full-featured:** Unlike size-constrained multi-call tools, **omnivault** does not optimize for tiny applet footprints and builds extended clean-room implementations of full-featured desktop utility suites.

---

🛡️ **GPLv3:** is the platinum shield of open source software and freedom—turning code into a permanent public asset that protects builders and users from patent warfare and locked-down hardware.

💎 **Gemini AI Architect:** Designed and architected with **Gemini** as the primary AI coding agent, Omnivault introduces a pristine 5-layer multi-repository hierarchy (with 3 internal engine tiers), human-understandable sci-fi outer space module naming, and a Clang-only Link-Time Optimization (LTO) pipeline with zero nested directory bloat.

---

🪐 **Echelon /INIT upper echelon init**

**Two-tier split:** Solarus (low-level pure C89, zero-heap PID 1) and Titan (high-level C++20 FFI supervisor)...

**Echelon** is a two-tier, self-healing Linux init and supervision architecture built inside omnivault: first a zero-heap pure C89 PID 1 core (`omni_solarus.c`, `/INIT`) handles early mounts, coldplug, and fault recovery ladders, while a full-featured C++20 FFI supervisor (`omni_titan.cc`, Upper Echelon) provides service lifecycle supervision, dependency ordering, daemon orchestration, and `OMNI-SPEECH` IPC coordination.

---

☯︎ **The (omni-science) of `omniash`**, the **omnivault** shell, is that it is (**"everywhere, with-in, built-in"**)—silently sitting inside **omnivault**, all around, all knowing of things that concern a **basic Linux system.** At first glance, it looks like some tiny insignificant **sh** just sitting there, Zero-noise / Zero-day, asking for nothing. Until you actually use it. Beneath that silent surface is **high-grade, computer-science-level engineering in pure C89, bridged by a C++ FFI, and fused together with Clang-only optimizations.**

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
| **Layer 4: Dedicated Init System & Supervisor** | **`Echelon`** | Solarus zero-heap ANSI C89 PID 1 floor (`omni_solarus.c`) + Titan C++20 DAG supervisor (`omni_titan.cc`). | **The Apex Dedicated Init System:** Fully isolated, self-healing init system and daemon supervisor (`_install/sbin/init`), completely decoupled from package managers (`-DECHELON_STANDALONE_INIT`), growing independently into the ultimate system boot architecture. |

---

## ⚙️ `omnivault` Internal Engine Tiers (Flat File Architecture)

All implementation files sit **completely flat** inside `omnivault/omnivault/`, while all build outputs and binaries are cleanly staged into `_install/`:

| Engine Tier | Language | Modules | Core Responsibility |
| :--- | :--- | :--- | :--- |
| **Tier 1: Metal & Kernel Floor** | **Pure C89** | `omni_core.c`<br>`omni_solaris.c`<br>`omni_orbit.c`<br>`omni_vanguard.c`<br>`omni_vector.c`<br>`omni_matrix.c`<br>`utility_*matter.c` | **PID 1 & Syscalls:** Direct Linux syscall wrappers, Upper Echelon PID 1 root initialization (`omni_solaris.c`), signal reaping (`SIGCHLD`), mounts (`omni_orbit.c`), module loading (`omni_vanguard.c`), signaling (`omni_vector.c`), and core file primitives (`omni_matrix.c`). Zero heap allocation (`malloc`-free) in PID 1. The `utility_*matter.c` modules provide base atomic rescue capabilities. |
| **Tier 2: Stateful Subsystems & FFI Bridge** | **C89 / C++** | `omni_state.c`<br>`omni_storage.c`<br>`omni_config.c`<br>`omni_completion.c`<br>`utility_pack.c`<br>`utility_psychic.c`<br>`utility_defensive.c`<br>`omni_bridge.h`<br>`omnivault.h` | **State & Interoperability:** Core C89 subsystems handling stateful database storage, 8-state FSM transactions, cascading config, and CLI autocompletion alongside Layer 0 predictive path logic (`utility_psychic.c`), path jailing (`utility_defensive.c`), and package payloads (`utility_pack.c`), plus the flat `extern "C"` ABI bridge connecting the C89 dispatcher to C++ subsystems, and the master header (`omnivault.h`). |
| **Tier 3: Heavy Lifter Engines** | **Pure C++20** | `omni_nebula.cc`<br>`omni_pulsar.cc`<br>`omni_quasar.cc`<br>`omni_horizon.cc`<br>`omni_ion.cc`<br>`omni_titan.cc`<br>`omni_index.cc`<br>`omni_tui.cc` | **Complex Logic:** POSIX shell (`omniash`), multi-threaded archive streaming (`tar`), SIMD text pattern matching (`grep`), text editor (`vi`), network stack (`ping`/`httpd`/`wget`), hybrid binary autocomplete Patricia Trie, daemon supervisor (`titan`), and Terminal UI (`tui`). |

---

## 🛠️ Build & Compilation Instructions (Clang-Only Contract)

Omnivault enforces a strict **Clang-Only** build system utilizing LLVM IR unification, ThinLTO (`-flto=thin`), `-fno-semantic-interposition`, and `lld`.

### Prerequisites
Ensure `clang`, `clang++`, and `lld` are installed on your system:
```bash
# Ubuntu / Debian / Kali Linux
sudo apt-get install -y clang lld llvm
```

### Build & Staging Commands
Navigate into `omnivault/omnivault/` and use the colorized master Makefile:

```bash
cd omnivault/omnivault/

# 1. Build and stage binaries, shared library, and export headers into _install/
CC=clang CXX=clang++ make all

# 2. Generate standalone applet symlinks inside _install/bin/
make applets

# 3. Optional: Build static musl libc binary
CC=musl-gcc CXX="clang++ --target=x86_64-linux-musl" make all STATIC=1

# 4. Optional: Run Clang Static Analysis (scan-build)
make analyze

# 5. Optional: Run Profile-Guided Optimization (PGO) pipeline
make pgo

# Deep clean all intermediates and staging directory
make clean-all
```

### Staged Artifact Layout (`_install/`):
- `_install/bin/omnivault` — Master multi-call binary
- `_install/bin/init`, `mount`, `sh`, `tar`, `ar`, `gzip`, `xz`, `zstd`, `grep`, `vi`, `ping`, `service` — Multi-call applet symlinks
- `_install/standalone/` — Standalone applet executables (`init`, `mount`, `sh`, `tar`, `grep`, etc.)
- `_install/lib/libomnivault.so` — Reusable shared systems library
- `_install/include/omnivault.h` — Single master export header

---

## 💎 Using `libomnivault.so` in External Projects

`libomnivault.so` exposes the entire Omnivault core engine as an embeddable dynamic library. External applications (C, C++, Rust, Python, Go, Android JNI) can run full-featured Linux applets in-memory without spawning child processes.

---

### 🧬 The Systems Science & Architecture Behind `libomnivault.so`

1. **Position Independent Code (`-fPIC`) & ELF Dynamic Linker (`ld.so`)**
   - The shared object is compiled with `-fPIC`, instructing Clang to generate PC-relative (RIP-relative on x86_64) addressing for all code and data access.
   - ELF binaries resolve exported symbols at runtime via the Global Offset Table (GOT) and Procedure Linkage Table (PLT), allowing `libomnivault.so` to be dynamically mapped into any host process memory space without relocations rewriting the `.text` segment.

2. **Hidden Symbol Visibility (`-fvisibility=hidden`) & C ABI Stabilization (`OMNI_API`)**
   - Built with `-fvisibility=hidden` by default. Internal functions remain unexported, preventing symbol table bloat, eliminating symbol namespace collisions with host applications, and enabling deep compiler inline optimizations.
   - Public API functions in `omnivault.h` are marked with `OMNI_API` (`__attribute__((visibility("default")))`).
   - Wrapped in `extern "C"` blocks to prevent C++ name mangling, establishing a pure, deterministic C Application Binary Interface (ABI) compatible with any language supporting FFI.

3. **ThinLTO Across Layer Boundaries**
   - Clang's `-flto=thin` operates across the entire multi-language stack (C89 metal layer + C++20 heavy lifters). Interprocedural optimizations occur across translation unit boundaries inside `libomnivault.so` before stripping unexported internal symbols.

4. **Zero-Fork In-Memory Programmatic Dispatch**
   - Standard process invocation via `fork()` + `execve()` requires kernel task struct allocation, page table creation, binary mapping, and dynamic link resolution (typically 1–5ms per call).
   - `omni_dispatch_call()` resolves applets via in-memory function pointers (`omni_applet_fn`) in microsecond execution time, executing directly within the host process memory context.

---

### 💻 1. Embedded C / C++ Integration Example

Include `omnivault.h`, initialize the engine, and execute applets programmatically:

```c
#include <stdio.h>
#include <stdlib.h>
#include "omnivault.h"

int main(void) {
    int grep_status;
    int tar_status;
    char *grep_args[] = { "grep", "-i", "echelon", "README.md", NULL };
    char *tar_args[] = { "tar", "-czf", "archive.tar.gz", "README.md", NULL };

    /* 1. Initialize libomnivault subsystem state */
    if (omni_library_init() != 0) {
        fprintf(stderr, "Failed to initialize libomnivault\n");
        return EXIT_FAILURE;
    }

    printf("Running on: %s\n\n", omni_get_version());

    /* 2. Dispatch 'grep' programmatically in-memory */
    grep_status = omni_dispatch_call("grep", 4, grep_args);
    printf("Grep execution finished with return code: %d\n\n", grep_status);

    /* 3. Dispatch 'tar' programmatically */
    tar_status = omni_dispatch_call("tar", 4, tar_args);
    printf("Tar execution finished with return code: %d\n", tar_status);

    return (tar_status == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}
```

#### Compilation & Linker Instructions

Link against `_install/lib/libomnivault.so` and pass `-Wl,-rpath` so the runtime linker finds the shared object:

```bash
# Compile host application against Omnivault headers and library
clang -O3 main.c \
    -I_install/include \
    -L_install/lib \
    -lomnivault \
    -Wl,-rpath,$(pwd)/_install/lib \
    -o embed_demo

# Execute host application
./embed_demo
```

---

### 🐍 2. Python Polyglot FFI (`ctypes`) Example

Embed Omnivault directly into Python workflows without subprocessing overhead:

```python
import ctypes
import os

# Load libomnivault shared library
lib_path = os.path.abspath("_install/lib/libomnivault.so")
omnivault = ctypes.CDLL(lib_path)

# Define FFI function signatures
omnivault.omni_library_init.restype = ctypes.c_int
omnivault.omni_get_version.restype = ctypes.c_char_p
omnivault.omni_dispatch_call.argtypes = [ctypes.c_char_p, ctypes.c_int, ctypes.POINTER(ctypes.c_char_p)]
omnivault.omni_dispatch_call.restype = ctypes.c_int

# Initialize engine
omnivault.omni_library_init()
print(f"Loaded: {omnivault.omni_get_version().decode('utf-8')}")

# Helper wrapper for Python dispatch
def run_applet(name, args):
    cmd_args = [name.encode('utf-8')] + [a.encode('utf-8') for a in args]
    argv_type = ctypes.c_char_p * (len(cmd_args) + 1)
    argv = argv_type(*cmd_args, None)
    return omnivault.omni_dispatch_call(name.encode('utf-8'), len(cmd_args), argv)

# Run omnivault applets inside Python process
run_applet("md5sum", ["README.md"])
```

---

### 🦀 3. Rust FFI Integration Example

Call into `libomnivault.so` natively from Rust:

```rust
use std::ffi::CString;
use std::os::raw::{c_char, c_int};

#[link(name = "omnivault")]
extern "C" {
    fn omni_library_init() -> c_int;
    fn omni_get_version() -> *const c_char;
    fn omni_dispatch_call(applet: *const c_char, argc: c_int, argv: *const *const c_char) -> c_int;
}

pub fn dispatch(applet: &str, args: &[&str]) -> i32 {
    unsafe {
        omni_library_init();
        let c_applet = CString::new(applet).unwrap();
        let mut c_args: Vec<CString> = vec![c_applet.clone()];
        for arg in args {
            c_args.push(CString::new(*arg).unwrap());
        }
        let argv: Vec<*const c_char> = c_args.iter().map(|s| s.as_ptr()).chain(std::iter::once(std::ptr::null())).collect();
        omni_dispatch_call(c_applet.as_ptr(), (argv.len() - 1) as c_int, argv.as_ptr())
    }
}

fn main() {
    dispatch("sha256sum", &["README.md"]);
}
```

---

### 📋 `omnivault.h` Master API Reference

| Function | Signature | Description |
| :--- | :--- | :--- |
| `omni_library_init` | `int omni_library_init(void)` | Initializes internal state, registries, and memory pools for dynamic consumers. |
| `omni_dispatch_call` | `int omni_dispatch_call(const char *applet, int argc, char **argv)` | Dispatches applet execution programmatically in-memory. Returns applet exit code. |
| `omni_get_version` | `const char* omni_get_version(void)` | Returns version string identifier (`Omnivault 1.0.0-NOS`). |
| `omni_autocomplete_query` | `int omni_autocomplete_query(const char *prefix, char ***results_out)` | Queries built-in Patricia Trie and PATH binary index for CLI auto-completion candidates. |

---

## Philosophy & Contract

*Built with ❤️ for the GNU/Linux community. **omnivault** treats Linux utilities as building blocks rather than strict impossible things to build again. There is no reason why you can't and should when it comes to license, GPLv3 offers a chance to do things better, freedom from greedy patent people, hardware lock-down hooligans and other shenanigans...*

*Developed from years of experience with Custom Cross Linux From Scratch (CLFS), using my knowledge and intellect as an old school GNU Linux enthusiast and as a programmer.* 🧙 [michkochris@gmail.com](mailto:michkochris@gmail.com)

<img src="./docs/omni-logo-wide.svg?v=9" width="100%" alt="Omnivault" />