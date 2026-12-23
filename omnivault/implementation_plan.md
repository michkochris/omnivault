# Unified Binary Autocomplete Across Omnivault & All Independent Repositories

Consolidate all shell and interactive tab completion onto a single Layer 0 pure C89 engine so `arch-utils`, `runepkg`, `util_dvf`, `pacfiend`, `crackpkg`, and `omnivault`/`omniash` share identical whitespace tokenization, zero-copy `mmap()` package lookups, `=`/`:` handling, and collision-free shell hooks—then propagate the unified engine cleanly into every independent downstream repository.

## User Review & Critical Decisions

> [!IMPORTANT]
> Review these architectural decisions before execution begins. Proceeding confirms the recommended defaults below.

- **Single Master Source of Truth + Untouched Export Scripts**: All C89/C++20 autocomplete refactors and the overhauled master `bashrc` will be authored in the master Omnivault flat tree and copied directly into all five independent repository folders inside this workspace (`arch-utils`, `runepkg`, `util_dvf`, `pacfiend`, and `echelon_init`) so you can move them straight back to your Linux `/home/user` directory. None of the existing `export_>_*.sh` scripts will be modified, preserving their external `../../` Linux host paths untouched.
- **Confirmed: Overhauled Master `bashrc` Included in Every Sub-Repo**: Replace the outdated `bashrc` completion block (which called the broken legacy `arch-utils "" ""` trigger and lacked `util_dvf`, `pacfiend`, and `crackpkg` hooks) with a clean, self-detecting master `bashrc` that loads collision-free completion hooks for every binary (`omnivault`, `omni`, `omniash`, `arch-utils`, `deb-pkg`, `rpm-pkg`, `arch-pkg`, `runepkg`, `runas`, `util_dvf`, `pacfiend`, `crackpkg`, and local build staging paths) and copy that updated `bashrc` directly into every independent sub-repo directory.
- **Unifying `runepkg` Onto Layer 0 (Recommended)**: Route both `runepkg --complete-line` and the legacy 4-argument Bash trigger directly through Layer 0's `utility_tri_pkg_complete_line()`, replacing the divergent 1,500-line legacy completion path with a thin adapter while preserving backward compatibility for existing shell hooks.
- **Bash `COMP_WORDBREAKS` Colon/Equals Safety (Recommended)**: Generate self-contained Bash/Zsh hooks from `--completion-script` that pass raw `COMP_LINE` and `COMP_POINT` into `--complete-line` and automatically strip any already-typed prefix up to the last active `:` or `=` wordbreak character before populating `COMPREPLY`, preventing Bash from duplicating `--target=arm64:` on tab completion without mutating the user's global `COMP_WORDBREAKS`.
- **Interactive Verification in the Web Workbench (Recommended)**: Mirror the exact Layer 0 tokenizer, `=`/`:` path/target completion, store switching, duplicate suppression, and shell hook generator inside the live AI Studio web workbench so every rule can be interactively tested in the browser right alongside the C89 unit test suite (ready for native Clang/GCC execution on your Linux host).

---

## 1. Overview & Core Concept

- **What It Does**: Establishes one authoritative, zero-heap-drift binary autocomplete engine in Layer 0 that serves every package manager (`arch-utils`, `deb-pkg`, `rpm-pkg`, `arch-pkg`, `runepkg`, `util_dvf`, `pacfiend`, `crackpkg`) as well as the master multi-call binary (`omnivault`) and interactive shell (`omniash`).
- **Why Autocomplete Failed Previously**: Auditing the current codebase revealed six concrete breaks causing empty or mangled completions in live shells:
  1. **Mismatched Shell Hooks**: The sample `bashrc` invoked `arch-utils` with a legacy 4-argument `"" ""` trigger that `arch-utils` does not recognize (it expects `--complete-line`), while `runepkg` only recognized the legacy trigger and lacked `--completion-script` and `--complete-line`.
  2. **`COMP_WORDBREAKS` Splitting on `:` and `=`**: Generated shell hooks populated `COMPREPLY` with full `--target=arm64:aarch64-linux-gnu` strings without compensating for Bash splitting the active token on `=` and `:`, causing duplicated prefixes or empty matches.
  3. **Missing Path Completion for Value Flags**: Layer 0's `utility_tri_pkg_complete_line()` completed `--target=<arch>:<triplet>`, but fell through without completing filesystem paths for `--root=/...`, `--sysroot=/...`, `--config=/...`, or `crackpkg`'s `--pkgbuild=/...`, `--out-dir=/...`, `--work-dir=/...`, and `--pack-dir=/...`.
  4. **Missing `crackpkg` Mode & Hook Collisions**: The script generator only mapped three tool names and defaulted all other binaries to `_arch_utils_complete`, causing shell hook collisions whenever multiple tools were loaded together; `crackpkg` had no completion flags at all.
  5. **Disconnected `omnivault` / `omniash` Pipeline**: Neither `omni_complete()` nor `omniash`'s TAB handler delegated package-manager commands to Layer 0's `mmap()` engine; `omniash` also appended a trailing space after single `=` flag completions (breaking `--target=<TAB>`), and the C++20 applet index only listed 25 of the 55+ applets.
  6. **Incomplete Verb-to-Store Coverage & Option Order Bug**: Verbs like `--info`, `--show`, `--purge`, and `--status` were not consistently mapped to the repo vs. installed `mmap()` stores, and specifying `--target=` after `--root=` could overwrite the explicit sysroot during completion path resolution.
- **Target Audience**: Systems engineers and daily Linux/CLFS users running `omnivault`, `omniash`, or any standalone Layer 0/2/4 binary inside Bash, Zsh, or bare-metal rescue consoles.
- **Key Value**: One command (`eval "$(<tool> --completion-script)"`) unlocks fast, deterministic, collision-free binary autocomplete across every single tool in the ecosystem—both inside the unified multi-call binary and inside each standalone repository.

---

## 2. User Experience & Interactive Flows

### Key CLI & Shell User Flows

1. **Zero-Collision Multi-Tool Shell Registration & Master `bashrc`**:
   - User can either source the polished master `bashrc` included in Omnivault and every independent sub-repo, or load any combination of tools manually via `eval "$(arch-utils --completion-script)"`, `eval "$(runepkg --completion-script)"`, `eval "$(util_dvf --completion-script)"`, `eval "$(pacfiend --completion-script)"`, `eval "$(crackpkg --completion-script)"`, and `eval "$(omnivault --completion-script)"`.
   - The master `bashrc` automatically discovers installed and local build-staged (`./`, `./_install/bin/`) binaries, evaluates each tool's `--completion-script` cleanly when present, and provides collision-free fallback hooks (`_arch_utils_complete`, `_runepkg_complete`, `_util_dvf_complete`, `_pacfiend_complete`, `_crackpkg_complete`, `_omnivault_complete`) with zero namespace collisions and safe `COMP_WORDBREAKS` handling.
2. **Seamless `=` and `:` Value Completion**:
   - Typing `arch-utils deb-pkg --target=arm64:<TAB>` completes cleanly to `--target=arm64:aarch64-linux-gnu` without colon duplication.
   - Typing `pacfiend --root=/tmp/sys<TAB>` or `runepkg --config=/etc/arch<TAB>` completes matching directories/files with `nospace` kept active on directories and trailing `=` flags.
3. **Context-Aware `mmap()` Package Completion & Duplicate Suppression**:
   - Typing `runepkg install fi<TAB>`, `util_dvf search fi<TAB>`, or `pacfiend --info fi<TAB>` queries `/srv/lib/.../autocomplete.bin`.
   - Typing `runepkg remove fi<TAB>`, `util_dvf remove fi<TAB>`, or `pacfiend --uninstall fi<TAB>` queries `/srv/lib/.../installed_autocomplete.bin`.
   - Typing `pacfiend --install pkgA pkg<TAB>` automatically suppresses `pkgA` from the dropdown so already-selected packages are never repeated.
4. **Native `omniash` & Chained `omnivault` Completion**:
   - Inside `omniash`, pressing `TAB` on `pacfiend --install fi`, `arch-utils rpm-pkg --target=ri`, or `omnivault mkdir -p /tmp/a ++ runepkg install li` routes the active chain slice through the exact same Layer 0 engine, suppresses trailing space on `=` flags, and displays clean interactive dropdown candidates.

### Web Workbench Verification Experience

- **Visual Identity & Theme**: Retains the existing Omnivault Systems Workbench dark slate console aesthetic (`#0B1120` canvas, `#111827` single-elevation surfaces, `1px solid #1F2937` borders, sky-blue `#0EA5E9` primary actions, `Plus Jakarta Sans` / `DM Sans` / `JetBrains Mono` typography with tabular figures, zero pill enclosures on static metadata).
- **Interactive Autocomplete Verifier**: Extends the Applet Console with a live completion-inspector bar allowing the user to pick any binary profile (`arch-utils`, `runepkg`, `util_dvf`, `pacfiend`, `crackpkg`, `omnivault`), inspect exact `COMP_LINE` / `COMP_POINT` tokenization, verify which `mmap()` store (`autocomplete.bin` vs. `installed_autocomplete.bin`) is selected, preview the generated collision-free `--completion-script`, and test `=`/`:` completion and duplicate suppression in real time.

---

## 3. Key Product Decisions & Trade-Offs

- **Decision 1: Single Layer 0 Engine vs. Per-Tool Tokenizers**
  - *Chosen Approach*: Consolidate whitespace tokenization, option-prefix path completion, multi-arch `--target=` matching, verb-to-store routing, and `mmap()` querying inside Layer 0's `utility_tri_pkg_complete_line()`. Upper-layer tools pass only their mode enum, default distro ID, and cascaded config.
  - *Why*: Eliminates five drifting completion codebases; any bug fix or new architecture triplet immediately applies to every tool and repository.
  - *Alternatives Considered*: Keeping bespoke completion engines in `runepkg` and `omnivault`—rejected because drift already caused inconsistent `COMP_WORDBREAKS` and missing flags.
- **Decision 2: Safe `COMP_WORDBREAKS` Prefix Trimming Inside Generated Hooks**
  - *Chosen Approach*: Keep `COMP_LINE` and `COMP_POINT` authoritative in the C89 binary, and add a small pure-Bash/Zsh post-processor in the emitted hook that inspects `COMP_WORDBREAKS` for `=` and `:` and trims only the prefix already consumed by Bash's word splitting.
  - *Why*: Works reliably across default Bash 4/5 and Zsh (`bashcompinit`) without side-effecting the user's global shell `COMP_WORDBREAKS` for other commands.
  - *Alternatives Considered*: Globally stripping `:` and `=` from `COMP_WORDBREAKS`—rejected because it alters completion behavior for unrelated tools like `scp` or `git`.
- **Decision 3: Dual-Pipeline Bridge Inside `omnivault` & `omniash`**
  - *Chosen Approach*: Keep `.rodata` zero-heap static completion for core Unix/init applets (`ls`, `tar`, `service`, `echctl`, etc.), and delegate any package-manager applet slice (`arch-utils`, `deb-pkg`, `rpm-pkg`, `arch-pkg`, `runepkg`, `util_dvf`, `pacfiend`, `crackpkg`) directly to Layer 0 `utility_tri_pkg_complete_line()` via an in-memory callback wrapper.
  - *Why*: Preserves bare-metal zero-file completion for emergency rescue applets while giving package commands full `mmap()` package-name awareness inside `omnivault` chains and `omniash` sessions.

---

## 4. Technical Architecture & Data Strategy

### System Architecture & Completion Data Flow

```text
┌────────────────────────────────────────────────────────────────────────────┐
│                   Shells & Interactive Frontends                           │
│   Bash / Zsh (eval "$(<tool> --completion-script)")     omniash (PTY TAB)  │
│   • Isolated hooks: _arch_utils_complete, _runepkg_complete,               │
│     _util_dvf_complete, _pacfiend_complete, _crackpkg_complete,            │
│     _omnivault_complete                                                    │
│   • Safe COMP_WORDBREAKS ':' / '=' prefix trimming + nospace on '=' & '/'  │
└───────────────────────────────────┬────────────────────────────────────────┘
                                    │ COMP_LINE + COMP_POINT (or active slice)
                                    ▼
┌────────────────────────────────────────────────────────────────────────────┐
│               Unified Entry Dispatch Across All Binaries                   │
│                                                                            │
│  ┌──────────────────────────────┐     ┌──────────────────────────────────┐ │
│  │ Layer 1 / 3: omnivault &     │     │ Layer 0 & Layer 2 CLI Drivers    │ │
│  │ omniash (omni_cli + nebula)  │     │ • arch-utils / deb|rpm|arch-pkg  │ │
│  │ • Slices chains on :: / ++   │     │ • runepkg (--complete-line +     │ │
│  │ • Static .rodata applets     │     │   legacy 4-arg compat shim)      │ │
│  │ • Full synced applet index   │     │ • util_dvf (--complete-line)     │ │
│  │ • Delegates pkg applets ─────┼──┐  │ • pacfiend (--complete-line)     │ │
│  └──────────────────────────────┘  │  │ • crackpkg (--complete-line)     │ │
│                                    │  └────────────────┬─────────────────┘ │
└────────────────────────────────────┼───────────────────┼───────────────────┘
                                     ▼                   ▼
┌────────────────────────────────────────────────────────────────────────────┐
│       Layer 0 Shared Engine: utility_tri_pkg_complete_line() (Pure C89)    │
│                                                                            │
│  1. Whitespace-only tokenizer (preserves '=' and ':' inside tokens)        │
│  2. Mode & distro profile table (ARCHUTILS | RUNEPKG | DVF | PACFIEND |    │
│     CRACKPKG) + explicit --root / --sysroot / --config / --target context  │
│  3. Value-flag completers:                                                 │
│     • --target=<arch>:<triplet>  (multi-arch triplet table)                │
│     • --root=, --sysroot=, --config=, --pkgbuild=, --out-dir=,             │
│       --work-dir=, --pack-dir=   (POSIX directory/file path completer)     │
│     • --format=                  (zst | gz | tar for crackpkg)             │
│  4. Context-aware store router + duplicate-token suppression:              │
│     • install / search / info / show / download  ──▶  autocomplete.bin     │
│     • remove / uninstall / purge / status        ──▶  installed_auto..bin  │
│  5. Collision-free hook generator: utility_tri_pkg_print_completion_script │
│     (sanitizes any binary name -> _<sanitized>_complete)                   │
└───────────────────────────────────┬────────────────────────────────────────┘
                                    │ O(log N) zero-copy POSIX mmap()
                                    ▼
┌────────────────────────────────────────────────────────────────────────────┐
│               /srv/lib Binary-Neutral Stores (Per-Distro)                  │
│   deb/{autocomplete.bin, installed_autocomplete.bin}                       │
│   rpm/{autocomplete.bin, installed_autocomplete.bin}                       │
│   arch/{autocomplete.bin, installed_autocomplete.bin}                      │
└────────────────────────────────────────────────────────────────────────────┘
                                    │
                                    ▼
┌────────────────────────────────────────────────────────────────────────────┐
│         Workspace Multi-Repo Sync & Verification (Export Scripts Intact)   │
│  • Mirrors updated Layer 0/2/4 sources + polished master bashrc directly   │
│    into arch-utils, runepkg, util_dvf, pacfiend, and echelon_init          │
│  • Keeps all export_>_*.sh scripts completely untouched for host /home use │
│  • Expands pure C89 Layer 0 test suite covering all 5 modes & edge cases   │
│  • Mirrors exact completion protocol in Web Workbench for live testing     │
└────────────────────────────────────────────────────────────────────────────┘
```

### Data Model & Core Invariants

- **Completion Profile Modes**: Extend `utility_complete_mode_t` with `UTILITY_COMPLETE_MODE_CRACKPKG` alongside `AUTO`, `ARCHUTILS`, `DVF`, `RUNEPKG`, and `PACFIEND`. Each mode binds a static subcommand/flag table, default distro backend (`DEBIAN`, `FEDORA`, `ARCH`), and value-flag path/enum completion rules.
- **Callback-First Core Architecture**: Introduce an internal callback-emitting variant (`utility_tri_pkg_complete_line_cb`) underneath `utility_tri_pkg_complete_line()` so both CLI stdout (`FILE *out`) and in-process `omniash` dropdown rendering (`omni_complete_cb`) share 100% of the exact same Layer 0 code path with zero temp files or pipes.
- **Explicit Context Precedence**: During preceding-token scanning, track whether `--root=` or `--sysroot=` was explicitly supplied so a subsequent `--target=` flag never clobbers the user's explicit sysroot when resolving the `mmap()` database path.
- **Repository Purity & Untouched Exporters**: Maintain strict ANSI C89 purity (`-std=c89 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef`) in Layer 0 with zero external library dependencies. Leave all `export_>_*.sh` scripts untouched, and directly sync the refactored files plus polished `bashrc` into each of the five independent repo folders inside the workspace so each folder is self-contained and ready to move back to your Linux host.

### Verification Strategy

1. **Pure C89 Unit Test Expansion**: Add comprehensive test assertions in Layer 0's unit test suite verifying all 5 tool modes (`arch-utils`, `runepkg`, `util_dvf`, `pacfiend`, `crackpkg`), `--target=arm64:` triplet matching, `--root=/tmp/` and `--config=/` filesystem completion, `autocomplete.bin` vs. `installed_autocomplete.bin` store switching, already-typed package suppression, and collision-free hook names for all five binaries.
2. **Independent Repo Sync & Master `bashrc` Check**: Confirm all five independent repository folders inside the workspace have identical updated Layer 0/2/4 files and the freshly updated master `bashrc` (validated with `bash -n`), with zero cross-layer leakage and all `export_>_*.sh` scripts unmodified.
3. **Interactive Web Workbench Verification**: Update the Node.js workbench completion engine to mirror the unified `--complete-line` and `--completion-script` behavior, then compile, lint, and verify live endpoints on port `3000`.
