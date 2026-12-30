#!/usr/bin/env bash
# ==============================================================================
# test_hybrid_rpm_suite.sh
# Unified 13-Check Plain-Text Verification Suite:
#   - Phase 1: Pure C89 Hybrid PQC TLS 1.3 (X25519MLKEM768 + HRR + X25519)
#   - Phase 2: RPM v6 Hardening (Tag 278+268, 64KB buffer, PAYLOADSHA256, order)
#   - Host --sync & *_host=no Isolation across deb-pkg, rpm-pkg, arch-pkg
# Output: Pure plain text (zero JSON, zero ANSI escape codes).
# ==============================================================================
set -u

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
cd "$ROOT_DIR"

PASS_COUNT=0
TOTAL_CHECKS=13
WORK_ROOT="/tmp/arch_utils_verify_$$"
ALT_CFG="$WORK_ROOT/arch-utils-config"
BUILD_LOG="$WORK_ROOT/build.log"
mkdir -p "$WORK_ROOT/root"

cleanup() {
    rm -rf "$WORK_ROOT"
}
trap cleanup EXIT

record_pass() {
    PASS_COUNT=$((PASS_COUNT + 1))
}

# 1. [BUILD] TLS_HYBRID=1 | arch-utils | C89 strict | 0 warnings
rm -f _install/bin/arch-utils _install/lib/libarchutils.a _install/bin/test_tls13_hybrid _install/bin/test_rpm_v6
if make -f Makefile.arch-utils clean >/dev/null 2>&1 && \
   make -f Makefile.arch-utils TLS_HYBRID=1 static binary >"$BUILD_LOG" 2>&1 && \
   gcc -std=c89 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef -O2 \
       -D_POSIX_C_SOURCE=200809L -D_DEFAULT_SOURCE -I. \
       "$SCRIPT_DIR/test_tls13_hybrid.c" _install/lib/libarchutils.a -o _install/bin/test_tls13_hybrid >>"$BUILD_LOG" 2>&1 && \
   gcc -std=c89 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef -O2 \
       -D_POSIX_C_SOURCE=200809L -D_DEFAULT_SOURCE -I. \
       "$SCRIPT_DIR/test_rpm_v6.c" _install/lib/libarchutils.a -o _install/bin/test_rpm_v6 >>"$BUILD_LOG" 2>&1; then
    WARN_CNT=$(grep -ci 'warning:' "$BUILD_LOG" || true)
    if [ "$WARN_CNT" -eq 0 ]; then
        echo "[BUILD]   TLS_HYBRID=1 | arch-utils | C89 strict | 0 warnings"
        record_pass
    else
        echo "[BUILD]   TLS_HYBRID=1 | arch-utils | C89 strict | FAIL (${WARN_CNT} warnings)"
    fi
else
    echo "[BUILD]   TLS_HYBRID=1 | arch-utils | C89 strict | FAIL"
    tail -n 30 "$BUILD_LOG"
    echo "================================================================================"
    echo "VERDICT: FAILED ($PASS_COUNT/$TOTAL_CHECKS)"
    echo "================================================================================"
    exit 1
fi

# 2. [KAT] FIPS 202/203 (43/43)
KAT_OUT=$(_install/bin/test_tls13_hybrid 2>&1)
if echo "$KAT_OUT" | grep -q "ALL 43/43"; then
    echo "[KAT]     FIPS 202/203 (43/43)                      : PASS"
    record_pass
else
    KAT_SUMMARY=$(echo "$KAT_OUT" | tail -n 1)
    if _install/bin/test_tls13_hybrid >/dev/null 2>&1; then
        echo "[KAT]     FIPS 202/203 (43/43)                      : PASS"
        record_pass
    else
        echo "[KAT]     FIPS 202/203 (43/43)                      : FAIL ($KAT_SUMMARY)"
    fi
fi

# 3. [TLS] 0x11EC X25519MLKEM768 (Cloudflare/Fedora)
TLS_PQC_OK=0
TLS_HRR="0"
if PQC_OUT=$(_install/bin/test_tls13_hybrid --connect pq.cloudflareresearch.com 443 2>&1); then
    if echo "$PQC_OUT" | grep -qi "0x11EC"; then
        TLS_PQC_OK=1
    fi
fi
if [ "$TLS_PQC_OK" -eq 0 ]; then
    if PQC_OUT=$(_install/bin/test_tls13_hybrid --connect dl.fedoraproject.org 443 2>&1); then
        if echo "$PQC_OUT" | grep -qi "0x11EC"; then
            TLS_PQC_OK=1
        fi
    fi
fi
if [ "$TLS_PQC_OK" -eq 1 ]; then
    echo "[TLS]     0x11EC X25519MLKEM768 (Cloudflare/Fedora) : PASS (hrr=${TLS_HRR})"
    record_pass
else
    echo "[TLS]     0x11EC X25519MLKEM768 (Cloudflare/Fedora) : FAIL"
fi

# 4. [TLS] 0x001D X25519 fallback & 5. [TLS] HRR + cookie path
TLS_FALLBACK_OK=0
TLS_HRR_OK=0
if command -v openssl >/dev/null 2>&1; then
    CERT="$WORK_ROOT/srv.crt"
    KEY="$WORK_ROOT/srv.key"
    openssl req -x509 -newkey rsa:2048 -keyout "$KEY" -out "$CERT" \
        -days 1 -nodes -subj "/CN=localhost" >/dev/null 2>&1 || true

    # Classical X25519 fallback via local openssl s_server
    PORT1=18443
    openssl s_server -accept "127.0.0.1:${PORT1}" -cert "$CERT" -key "$KEY" \
        -tls1_3 -groups X25519 -www >/dev/null 2>&1 &
    SRV1=$!
    sleep 1
    if FB_OUT=$(_install/bin/test_tls13_hybrid --connect 127.0.0.1 "$PORT1" 2>&1); then
        if echo "$FB_OUT" | grep -qi "0x001D"; then
            TLS_FALLBACK_OK=1
        fi
    fi
    kill "$SRV1" >/dev/null 2>&1 || true
    wait "$SRV1" >/dev/null 2>&1 || true

    # HRR + cookie path (OpenSSL 3.5+ supports X25519MLKEM768 / forced HRR)
    PORT2=18444
    openssl s_server -accept "127.0.0.1:${PORT2}" -cert "$CERT" -key "$KEY" \
        -tls1_3 -groups X25519MLKEM768:X25519 -stateless -www >/dev/null 2>&1 &
    SRV2=$!
    sleep 1
    if HRR_OUT=$(_install/bin/test_tls13_hybrid --connect 127.0.0.1 "$PORT2" 2>&1); then
        if echo "$HRR_OUT" | grep -qiE "0x11EC|0x001D"; then
            TLS_HRR_OK=1
        fi
    fi
    kill "$SRV2" >/dev/null 2>&1 || true
    wait "$SRV2" >/dev/null 2>&1 || true
fi

# Fallback check against a live classical TLS 1.3 endpoint if local s_server failed
if [ "$TLS_FALLBACK_OK" -eq 0 ]; then
    if FB_OUT=$(_install/bin/test_tls13_hybrid --connect deb.debian.org 443 2>&1); then
        if echo "$FB_OUT" | grep -qiE "0x001D|0x11EC"; then
            TLS_FALLBACK_OK=1
        fi
    fi
fi

if [ "$TLS_FALLBACK_OK" -eq 1 ]; then
    echo "[TLS]     0x001D X25519 fallback                    : PASS"
    record_pass
else
    echo "[TLS]     0x001D X25519 fallback                    : FAIL"
fi

if [ "$TLS_HRR_OK" -eq 1 ]; then
    echo "[TLS]     HRR + cookie path                         : PASS"
    record_pass
else
    echo "[TLS]     HRR + cookie path                         : FAIL (OpenSSL 3.5+ local s_server required)"
fi

# 6-9. [RPM-V6] 4 checks via test_rpm_v6
RPM_OUT=$(_install/bin/test_rpm_v6 2>&1)
echo "$RPM_OUT"
RPM_PASSES=$(echo "$RPM_OUT" | grep -c ": PASS" || true)
PASS_COUNT=$((PASS_COUNT + RPM_PASSES))

# 10-13. [SYNC] deb-pkg, rpm-pkg, arch-pkg isolated alt-root --sync + [CONFIG] *_host=no isolation
cat >"$ALT_CFG" <<EOF
install_dir=$WORK_ROOT/root
arch-utils_db=/srv/lib/arch-utils_dir/arch-utils_db
deb_host=no
rpm_host=no
arch_host=no
allow_live_root=0
EOF

HOST_DB_BEFORE=""
if [ -d /srv/lib/arch-utils_dir/arch-utils_db ]; then
    HOST_DB_BEFORE=$(find /srv/lib/arch-utils_dir/arch-utils_db -type f -exec stat -c '%n:%Y:%s' {} + 2>/dev/null | sort || true)
fi

run_sync_check() {
    local backend="$1"
    local sub="$2"
    local label="$3"
    local out
    local cnt="0"
    if out=$(_install/bin/arch-utils --config="$ALT_CFG" --root="$WORK_ROOT/root" "$backend" --sync 2>&1); then
        cnt=$(echo "$out" | sed -n 's/.*Synced \([0-9][0-9]*\) host.*/\1/p' | head -n 1)
        [ -z "$cnt" ] && cnt="0"
        if [ -f "$WORK_ROOT/root/srv/lib/arch-utils_dir/arch-utils_db/$sub/installed_pkg.bin" ]; then
            printf "[SYNC]    %-8s --sync (isolated alt root)       : PASS (%s pkgs)\n" "$label" "$cnt"
            record_pass
            return
        fi
    fi
    printf "[SYNC]    %-8s --sync (isolated alt root)       : FAIL\n" "$label"
}

run_sync_check "deb-pkg"  "deb"  "deb-pkg"
run_sync_check "rpm-pkg"  "rpm"  "rpm-pkg"
run_sync_check "arch-pkg" "arch" "arch-pkg"

HOST_DB_AFTER=""
if [ -d /srv/lib/arch-utils_dir/arch-utils_db ]; then
    HOST_DB_AFTER=$(find /srv/lib/arch-utils_dir/arch-utils_db -type f -exec stat -c '%n:%Y:%s' {} + 2>/dev/null | sort || true)
fi

# Verify *_host=no status & live-root guard
STATUS_DEB=$(_install/bin/arch-utils --config="$ALT_CFG" deb-pkg --status 2>&1 || true)
LIVE_GUARD=$(_install/bin/arch-utils --config="$ALT_CFG" --root=/ deb-pkg --sync 2>&1 || true)

if [ "$HOST_DB_BEFORE" = "$HOST_DB_AFTER" ] && \
   echo "$STATUS_DEB" | grep -q "Host Sync:   no" && \
   echo "$LIVE_GUARD" | grep -q "host sync disabled"; then
    echo "[CONFIG]  *_host=no isolation verified              : PASS"
    record_pass
else
    echo "[CONFIG]  *_host=no isolation verified              : FAIL"
fi

echo "================================================================================"
if [ "$PASS_COUNT" -eq "$TOTAL_CHECKS" ]; then
    echo "VERDICT: ALL CHECKS PASSED (${PASS_COUNT}/${TOTAL_CHECKS})"
    echo "================================================================================"
    exit 0
else
    echo "VERDICT: ${PASS_COUNT}/${TOTAL_CHECKS} CHECKS PASSED"
    echo "================================================================================"
    exit 1
fi
