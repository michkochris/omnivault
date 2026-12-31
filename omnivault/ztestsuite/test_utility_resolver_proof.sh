#!/usr/bin/env bash
# ==============================================================================
# Layer 0 Minimal-Rescue Resolver & pkgdeps.bin Proof Harness
# Verifies:
#   1. Strict ANSI C89 compilation (-std=c89 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef)
#   2. Unit verification suite (test_utility_resolver)
#   3. End-to-end CLI proof: arch-utils deb-pkg --root=<alt> update + resolve-tree + --dry-run
#   4. C89 <-> C++20 FFI static_assert ABI locks (test_omni_ffi_guard)
# ==============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
cd "$ROOT_DIR"

echo "==> [PROOF 1/4] Building Layer 0 libarchutils.a & arch-utils (strict ANSI C89)..."
make -f Makefile.arch-utils static binary

echo "==> [PROOF 2/4] Running test_utility_resolver unit suite..."
make -f Makefile.arch-utils test-resolver

echo "==> [PROOF 3/4] Running end-to-end CLI resolve-tree & alt-root --dry-run proof..."
TMP_WORK="/tmp/au_resolver_cli_proof_$$"
trap 'rm -rf "$TMP_WORK"' EXIT
mkdir -p "$TMP_WORK/alt_root"

cat > "$TMP_WORK/Packages" << 'EOF'
Package: file
Version: 1:5.45-3
Architecture: amd64
Filename: pool/main/f/file/file_5.45-3_amd64.deb
Size: 43000
Depends: libc6 (>= 2.34), libmagic1t64 (= 1:5.45-3)

Package: libmagic1t64
Version: 1:5.45-3
Architecture: amd64
Filename: pool/main/f/file/libmagic1t64_5.45-3_amd64.deb
Size: 108000
Depends: libmagic-mgc (= 1:5.45-3), libc6 (>= 2.34), zlib1g, debconf

Package: libmagic-mgc
Version: 1:5.45-3
Architecture: all
Filename: pool/main/f/file/libmagic-mgc_5.45-3_all.deb
Size: 330000

Package: libc6
Version: 2.38-1
Architecture: amd64
Essential: yes
Filename: pool/main/g/glibc/libc6_2.38-1_amd64.deb
Size: 2800000
Depends: libgcc-s1

Package: libgcc-s1
Version: 14.2.0-1
Architecture: amd64
Filename: pool/main/g/gcc-14/libgcc-s1_14.2.0-1_amd64.deb
Size: 72000
Depends: libc6 (>= 2.34)

Package: zlib1g
Version: 1:1.3.1-1
Architecture: amd64
Filename: pool/main/z/zlib/zlib1g_1.3.1-1_amd64.deb
Size: 88000
Depends: libc6 (>= 2.34)

Package: debconf
Version: 1.5.87
Architecture: all
Filename: pool/main/d/debconf/debconf_1.5.87_all.deb
Size: 120000
Depends: perl-base

Package: perl-base
Version: 5.38.2-5
Architecture: amd64
Filename: pool/main/p/perl/perl-base_5.38.2-5_amd64.deb
Size: 1600000
EOF

NO_COLOR=1 ./_install/bin/arch-utils deb-pkg --root="$TMP_WORK/alt_root" update "$TMP_WORK/Packages"
NO_COLOR=1 ./_install/bin/arch-utils deb-pkg --root="$TMP_WORK/alt_root" resolve-tree file | tee "$TMP_WORK/tree.out"
grep -q "resolve-tree" "$TMP_WORK/tree.out"
grep -q "libgcc-s1" "$TMP_WORK/tree.out"
grep -q "libc6" "$TMP_WORK/tree.out"
grep -q "\[PRUNED: policy\]" "$TMP_WORK/tree.out"
if grep -q "perl-base" "$TMP_WORK/tree.out"; then
    echo "ERROR: perl-base leaked into minimal rescue tree!" >&2
    exit 1
fi

NO_COLOR=1 ./_install/bin/arch-utils deb-pkg --root="$TMP_WORK/alt_root" --dry-run install file | tee "$TMP_WORK/dry.out"
grep -q "Stage 0 (Core Runtime)" "$TMP_WORK/dry.out"
grep -q "Stage 2 (Target Packages)" "$TMP_WORK/dry.out"

if command -v clang++ >/dev/null 2>&1 || command -v g++ >/dev/null 2>&1; then
    echo "==> [PROOF 4/4] Checking C89 <-> C++20 FFI ABI locks (test_omni_ffi_guard)..."
    CXX_BIN="$(command -v clang++ || command -v g++)"
    "$CXX_BIN" -std=c++20 -Wall -Wextra -I. "$SCRIPT_DIR/test_omni_ffi_guard.cc" omnivault_guard.cc omnivault_security.cc ./_install/lib/libarchutils.a -pthread -o "$TMP_WORK/test_ffi"
    "$TMP_WORK/test_ffi"
else
    echo "==> [PROOF 4/4] Skipped C++20 FFI guard (no clang++/g++ found in PATH)."
fi

echo "==> ALL LAYER 0 RESOLVER PROOFS PASSED!"
