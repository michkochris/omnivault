# <img src="./docs/luaz-tiny-logo.svg" width="32" height="32" align="absmiddle" alt="luaz" /> luaz — Multi-Threaded Micro-Lua + C89 FFI

[![Version: v1.0](https://img.shields.io/badge/Version-v1.0-06b6d4?style=flat-square&labelColor=072636)](#build--installation)
[![Libc: musl static](https://img.shields.io/badge/Libc-musl%20static-06b6d4?style=flat-square&labelColor=072636)](https://musl.libc.org/)
[![Standard: ANSI C89 / C90](https://img.shields.io/badge/Standard-ANSI%20C89%20%2F%20C90-06b6d4?style=flat-square&labelColor=072636)](https://en.wikipedia.org/wiki/ANSI_C)
[![Dependencies: Zero](https://img.shields.io/badge/Dependencies-Zero-06b6d4?style=flat-square&labelColor=072636)](#powered-by-arch-utils-layer-0)
[![License: GPLv3 Platinum Shield](https://img.shields.io/badge/License-GPLv3%20Platinum%20Shield-06b6d4?style=flat-square&labelColor=072636)](https://www.gnu.org/licenses/gpl-3.0)

> [!TIP]
> `BUILD STATE:` `SLOW STABLE`  
> `STATUS:` `[██░░░░░░░░] 15%` `PROGRESS: SLOW STEADY STABLE`
> ```text
> [!] Virtual-Stack C89/C++20 embedding ABI + built-in ffi.cdef.
> ```
> 🍃 Solid core foundation established...

**🌙 `luaz` is a clean-room GPLv3, multi-threaded micro-Lua + C89 FFI runtime for Linux and embedded systems, written in strict ANSI C89 and powered by Layer 0 `arch-utils`.**

🛡️ **GPLv3:** is the platinum shield of open source software and freedom — turning code into a permanent public asset that protects builders and users from patent warfare and locked-down hardware.

💎 **Gemini AI Architect:** Designed and architected with **Gemini** as the preferred primary AI coding agent, maintaining a clean flat C89 tree and compile-time C++20 ABI locks (`LZGL`).

🤍 **White-Hat (Precision):** Zero external shared libraries (`libffi=0`, `libstdc++=0`), zero `setjmp`/`longjmp`, zero `<ctype.h>` locale leakage, strict `-std=c89 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef`, zero `libdl`/`pthread` in `libluaz` and Stage-1/1.5 `luaz`, and `nm -u` / `readelf -d` symbol purity audits.

---

## <img src="./docs/luaz-tiny-logo.svg" width="32" height="32" align="absmiddle" alt="luaz" /> Powered by `arch-utils` (Layer 0)

**arch-utils** is the zero-dependency, pure ANSI C89 Layer 0 systems foundation that `luaz` is built on. By supplying the core engines directly — lexing, arenas, binary-safe slices, interning, diagnostics, and the full C89 preprocessor/parser/LP64 type-layout engine (`utility_cdef_ffi`) — `arch-utils` lets `luaz` stay tiny, self-contained, and statically linkable with built-in LuaJIT-style `ffi.cdef` and zero external libraries.

**luaz** compiles into a zero-dependency static `musl` binary `luaz` (Stage-1/1.5, `libdl=0`), an optional Stage-2 `luaz-dynamic` binary (`RTLD_NOW | RTLD_LOCAL` + pure-C89 `ffi.C.*`), embeddable libraries (`libluaz.a` / `libluaz.so`), and an explicit virtual-stack C89 ABI (`luaz_stack_interface.h`) locked with C++20 `static_assert` guards.

**Beyond** featherweight scripting and C/C++ embedding, `luaz` pairs directly with `ccc_glue` and `utility_cdef_ffi` — proving that Layer 0's C89 AST and glue emitters cleanly drive independent scripting VMs alongside `perlz`.

---

## <img src="./docs/luaz-tiny-logo.svg" width="32" height="32" align="absmiddle" alt="luaz" /> Build & Installation

### Host System Requirements (Debian / Kali)
Run inside `luaz/` before building (each dependency script automatically runs `./version.sh` to verify your host toolchain):

```sh
cd luaz

./basic_depends.sh    # Standard GNU/Linux GCC toolchain + core build tools
./clang_depends.sh    # Optional: Clang / LLVM + lld toolchain
./musl_depends.sh     # Optional: Static musl libc (musl-gcc) toolchain
./version.sh          # Check host toolchain & C89/C++20 compiler sanity
```

### Build & Stage
All build artifacts stage cleanly inside `_install/` with zero symlinks.

```sh
# Default build (auto-detects gcc or clang) -> _install/bin/luaz, luaz-dynamic, libluaz.a, libluaz.so
make all

# Optional: Select custom compiler (e.g., Clang)
export CC=<cc>
export CXX=<cxx>

# Optional: Override compiler (gcc, clang, tcc)
make TOOLCHAIN=<cc> all
make CC=<cc> CXX=<cxx> all

# Build statically linked musl binary & static libraries (musl-gcc, libdl=0)
make musl-all
make STATIC=1 luaz

# Run regression, 2-thread TSan (100/100), and Stage-2 dynamic suites
make test-luaz
make test-luaz-tsan
make test-luaz-dynamic

# Strip staged binaries and shared libraries inside _install/
make strip

# Install to /usr/local (or custom PREFIX / DESTDIR)
sudo make install
make PREFIX=/opt/luaz install
make DESTDIR=/tmp/pkgroot PREFIX=/usr install

# Uninstall or clean
sudo make uninstall
make clean        # remove object files
make clean-all    # also remove _install/
```

---

## <img src="./docs/luaz-tiny-logo.svg" width="32" height="32" align="absmiddle" alt="luaz" /> Usage

![luaz CLI Usage](./docs/luaz-usage-logo.svg)

`luaz` executes `.lua` script files directly (including `#!/usr/local/bin/luaz` shebangs), inline `-e` one-liners, built-in `ffi.cdef` C89 binary struct layouts, and `ccc_glue`-bound C89/C++20 extensions. Stage-2 `luaz-dynamic` additionally supports `RTLD_NOW | RTLD_LOCAL` shared modules and pure-C89 `ffi.C.*` direct calls.

```sh
# Run .lua scripts directly
luaz script.lua

# One-liners
luaz -e 'print("hello from luaz")'

# Built-in runtime ffi.cdef (exact LP64 sizeof/offsetof & bounds-checked pack/unpack, zero libffi)
luaz -e '
  ffi.cdef([[ struct hdr { uint32_t magic; uint16_t flags; }; ]])
  local buf = ffi.new("hdr")
  ffi.set(buf, "magic", 0x4C5A474C)
  ffi.set(buf, "flags", 7)
  print(ffi.sizeof("hdr"), ffi.offsetof("hdr", "flags"), ffi.get(buf, "magic"))
'

# Stage-2 dynamic .so loading & pure-C89 ffi.C.* direct calls (RTLD_NOW | RTLD_LOCAL)
luaz-dynamic -e '
  ffi.cdef([[ int abs(int x); ]])
  local lib = ffi.load("./libdemo.so")
  print(ffi.call(lib, "abs", -42))
'
```

| Binary / Flag | Description |
| :--- | :--- |
| `luaz` | Stage-1/1.5 standalone CLI & static glue host (`libdl=0`, `pthread=0`, `libstdc++=0`, static `musl` ready) |
| `luaz-dynamic` | Stage-2 dynamic CLI (`-ldl -Wl,--export-dynamic`, `RTLD_NOW \| RTLD_LOCAL`, pure-C89 `ffi.C.*`) |
| `-e <code>` | Execute inline `luaz` code |
| `ffi.cdef(...)` | Compile C89 struct/union/enum/bitfield declarations at runtime via Layer 0 LP64 layout engine |
| `ffi.load(...)` | Stage-2 (`luaz-dynamic`) only: load a shared library with `RTLD_NOW \| RTLD_LOCAL` |
| `-v`, `-h` | Print version or help |

---

## ⚡ Binary Autocomplete

A ready-to-source `bashrc` helper is included inside `luaz/` to add `_install/bin` to your `PATH` and enable tab-completion for `luaz` / `luaz-dynamic` flags and `.lua` scripts.

```sh
# Instant setup in the current shell (from luaz/)
source ./bashrc

# Persist across new terminals
echo "source $(pwd)/bashrc" >> ~/.bashrc
```

---

## <img src="./docs/luaz-tiny-logo.svg" width="32" height="32" align="absmiddle" alt="luaz" /> Architectural Design Choices

`luaz` preserves Lua's clean ~20-keyword grammar, unified tables, and minimalist virtual-stack C API while eliminating legacy C runtime pitfalls across threading, error unwinding, FFI portability, and dynamic module safety:

| Area | Legacy Lua / LuaJIT / C-FFI Pitfall | `luaz` Clean-Room Architecture |
| :--- | :--- | :--- |
| **1. Error Unwinding** | `setjmp` / `longjmp` throwing across C/C++ stack frames (skipping destructors & cleanup) | Zero `setjmp`/`longjmp`; `pcall`/`xpcall`/`error` unwind cleanly through VM call frames with explicit `luaz_status_t` |
| **2. Concurrency** | Single-threaded `lua_State` universe requiring coarse locks or full VM duplication per thread | Immutable shared `const luaz_prog_t` + isolated per-thread `luaz_state_t` (zero GIL; 100/100 2-thread TSan, 0 races) |
| **3. Value Model** | Platform-dependent NaN-boxing tricks or pointer-tagged GC headers | Clean, fixed 24-byte LP64 non-mutating tagged values (`luaz_value_core`) with zero UB under `-O3` & UBSan |
| **4. Memory & Cycles** | Stop-the-world GC pauses or refcount leaks on cyclic tables (`t.self = t`) | Thread-local `luaz_state_t`-owned table/closure pool + `utility_arena_t` scratch; deterministic 0-leak teardown under ASan |
| **5. `ffi.cdef` Engine** | Requires a complex JIT compiler or external `libffi` + hand-written assembly trampolines | Built directly on Layer 0 `utility_preproc_*` + `utility_c89_*` (`utility_cdef_ffi`) + Stage-2 pure-C89 signature-class `ffi.C.*` (zero `libffi`, zero inline asm) |
| **6. Binary Struct Safety** | Casting `uint8_t *` slices directly to struct pointers (strict-aliasing & alignment UB) | Bounds-checked `memcpy` field reads/writes and unsigned bitfield shifts — zero unaligned UB, embedded `\0` preserved |
| **7. Virtual-Stack C API** | Implicit `longjmp` panics and unvalidated `const char *` / `void *` userdata casts | Explicit `luaz_state_t *L` everywhere (`luaz_stack_interface.h`), NUL-checked `luaz_to_cstr()`, binary-safe `luaz_to_slice()`, and 64-bit type-tagged opaque handles |
| **8. C / C++20 Glue** | Hand-written boilerplate wrappers or C++ exceptions aborting across C ABI boundaries | Auto-generated C89 bindings + C++20 `extern "C" noexcept` shims via `ccc_glue`, trapping `std::exception` & `...` cleanly into `pcall()` |
| **9. Dynamic Modules** | Unversioned `luaopen_*` symbols, `RTLD_GLOBAL` pollution, and UAF on `dlclose()` | Versioned `LZGL` (`0x4C5A474C`) `luaz_module_desc_t` locked in `omnivault_guard.h`, strict `RTLD_NOW \| RTLD_LOCAL`, and reverse `fini_fn` before `dlclose()` |
| **10. Linkage Firewall** | `libdl`, `-pthread`, or `libstdc++` leaking into static rescue binaries and core libraries | Hard separation: `libluaz.{a,so}` & Stage-1/1.5 `luaz` have `libdl=0`, `pthread=0`, `libstdc++=0`; Stage-2 dynamic code isolated strictly to `luaz-dynamic` |
| **11. Build System** | Platform-specific `#ifdef` forests and third-party build wrappers | Deterministic strict ANSI C89 `-Werror` `Makefile` targeting static `musl` atop `libarchutils.a` |

---

## Philosophy & Contact

*Built with ❤️ for the GNU/Linux community. **`luaz`** treats embedded scripting and C89 FFI as a featherweight, static-linkable systems building block — fast, thread-safe, and free of `longjmp`, `libffi`, and legacy runtime bloat.*

Developed from years of experience with Custom Cross Linux From Scratch (CLFS), **`luaz`** pairs classic Lua ergonomics with modern zero-GIL concurrency and strict Layer 0 C89 discipline.

🧙 Christopher Michael Michko [michkochris@gmail.com](mailto:michkochris@gmail.com)

<img src="./docs/luaz-wide-logo.svg" width="100%" alt="luaz" />
