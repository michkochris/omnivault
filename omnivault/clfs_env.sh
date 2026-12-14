#!/usr/bin/env sh
# ==============================================================================
# OMNIVAULT / UPPER ECHELON — CLFS CROSS-TARGET STAGING PROFILE (clfs_env.sh)
# Locks down pkg-config, compiler flags, and sysroot paths to prevent host pollution
# ==============================================================================

# Target Architecture & Sysroot Root
export OMNI_TARGET="${OMNI_TARGET:-x86_64-linux-musl}"
export OMNI_SYSROOT="${OMNI_SYSROOT:-/opt/clfs/target-sysroot}"

# Cross-Compiler Toolchain
export CC="clang --target=${OMNI_TARGET} --sysroot=${OMNI_SYSROOT}"
export CXX="clang++ --target=${OMNI_TARGET} --sysroot=${OMNI_SYSROOT}"
export LD="ld.lld"

# pkg-config lockdown (Prevent host /usr/lib/pkgconfig pollution)
export PKG_CONFIG_SYSROOT_DIR="${OMNI_SYSROOT}"
export PKG_CONFIG_LIBDIR="${OMNI_SYSROOT}/usr/lib/pkgconfig:${OMNI_SYSROOT}/usr/share/pkgconfig"
export PKG_CONFIG_ALLOW_SYSTEM_CFLAGS=1
export PKG_CONFIG_ALLOW_SYSTEM_LIBS=1

# Build flags
export CFLAGS="-O3 -DNDEBUG --target=${OMNI_TARGET} --sysroot=${OMNI_SYSROOT}"
export CXXFLAGS="-O3 -DNDEBUG --target=${OMNI_TARGET} --sysroot=${OMNI_SYSROOT}"
export LDFLAGS="--target=${OMNI_TARGET} --sysroot=${OMNI_SYSROOT} -fuse-ld=lld"

echo "==> [CLFS Environment Loaded] Target: ${OMNI_TARGET} | Sysroot: ${OMNI_SYSROOT}"
echo "==> pkg-config locked down to target sysroot."
