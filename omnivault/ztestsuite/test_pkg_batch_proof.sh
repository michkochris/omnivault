#!/usr/bin/env bash
# ==============================================================================
# test_pkg_batch_proof.sh
# Isolated 9-Check Package Manager UX, Vercmp & Batch Install Suite -> proof.txt
# Strictly confined to /tmp/arch_utils_batch_proof_$$ with *_host=no.
# Zero host root mutation, zero JSON, zero ANSI escape codes in proof.txt.
# ==============================================================================
set -u

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
cd "$ROOT_DIR"

WORK_DIR="/tmp/arch_utils_batch_proof_$$"
ALT_ROOT="$WORK_DIR/alt_root"
ALT_CFG="$WORK_DIR/arch-utils-config"
PKG_DIR="$WORK_DIR/pkgs"
PROOF_FILE="$SCRIPT_DIR/proof.txt"
mkdir -p "$ALT_ROOT" "$PKG_DIR"

cleanup() {
    rm -rf "$WORK_DIR"
}
trap cleanup EXIT

PASS_COUNT=0
TOTAL_CHECKS=9
REPORT_LINES=""

emit() {
    echo "$1"
    REPORT_LINES="${REPORT_LINES}${1}"$'\n'
}

record_pass() {
    PASS_COUNT=$((PASS_COUNT + 1))
}

# Snapshot host DB state before running anything
HOST_SNAP_BEFORE=""
for p in /srv/lib/arch-utils_dir/arch-utils_db /var/lib/dpkg/status /var/lib/rpm /var/lib/pacman/local; do
    if [ -e "$p" ]; then
        HOST_SNAP_BEFORE="${HOST_SNAP_BEFORE}$(stat -c '%n:%Y:%s' "$p" 2>/dev/null || true)"$'\n'
    fi
done

# 1. [BUILD] arch-utils (C89 strict, TLS_HYBRID=1, 0 warnings)
BUILD_LOG="$WORK_DIR/build.log"
if make -f Makefile.arch-utils clean >/dev/null 2>&1 && \
   make -f Makefile.arch-utils TLS_HYBRID=1 static binary >"$BUILD_LOG" 2>&1 && \
   gcc -std=c89 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef -O2 \
       -D_POSIX_C_SOURCE=200809L -D_DEFAULT_SOURCE -I. \
       "$SCRIPT_DIR/test_pkg_vercmp_ux.c" _install/lib/libarchutils.a -o "$WORK_DIR/test_pkg_vercmp_ux" >>"$BUILD_LOG" 2>&1; then
    WARN_CNT=$(grep -ci 'warning:' "$BUILD_LOG" || true)
    if [ "$WARN_CNT" -eq 0 ]; then
        emit "[BUILD]   arch-utils (C89 strict, TLS_HYBRID=1)      : PASS (0 warnings)"
        record_pass
    else
        emit "[BUILD]   arch-utils (C89 strict, TLS_HYBRID=1)      : FAIL (${WARN_CNT} warnings)"
    fi
else
    emit "[BUILD]   arch-utils (C89 strict, TLS_HYBRID=1)      : FAIL"
    tail -n 25 "$BUILD_LOG"
    printf "%s" "$REPORT_LINES" > "$PROOF_FILE"
    exit 1
fi

# 2-5. [VERCMP] deb/rpm/arch + [UX] Blue/Cyan/White + NO_COLOR strip
VU_OUT=$("$WORK_DIR/test_pkg_vercmp_ux" 2>&1)
while IFS= read -r line; do
    [ -z "$line" ] && continue
    emit "$line"
    if echo "$line" | grep -q ": PASS"; then
        record_pass
    fi
done <<EOF
$VU_OUT
EOF

# Generate deterministic synthetic .deb, .rpm, and .pkg.tar.gz packages in $PKG_DIR
python3 - "$PKG_DIR" <<'PYEOF'
import gzip, io, os, struct, sys, tarfile

pkg_dir = sys.argv[1]

def make_ar_member(name, data):
    hdr = f"{name:<16}{0:<12}{0:<6}{0:<6}{100644:<8}{len(data):<10}`\n".encode("ascii")
    pad = b"\n" if (len(data) % 2 == 1) else b""
    return hdr + data + pad

def make_deb(path, name, ver, content_path, content_bytes):
    # control.tar.gz
    cbuf = io.BytesIO()
    with tarfile.open(fileobj=cbuf, mode="w:gz", format=tarfile.USTAR_FORMAT) as tf:
        ctrl = f"Package: {name}\nVersion: {ver}\nArchitecture: all\nDescription: test\n".encode()
        ti = tarfile.TarInfo("control")
        ti.size = len(ctrl)
        ti.mode = 0o644
        tf.addfile(ti, io.BytesIO(ctrl))
    # data.tar.gz
    dbuf = io.BytesIO()
    with tarfile.open(fileobj=dbuf, mode="w:gz", format=tarfile.USTAR_FORMAT) as tf:
        ti = tarfile.TarInfo(content_path)
        ti.size = len(content_bytes)
        ti.mode = 0o644
        tf.addfile(ti, io.BytesIO(content_bytes))
    ar = b"!<arch>\n"
    ar += make_ar_member("debian-binary", b"2.0\n")
    ar += make_ar_member("control.tar.gz", cbuf.getvalue())
    ar += make_ar_member("data.tar.gz", dbuf.getvalue())
    with open(path, "wb") as f:
        f.write(ar)

def cpio_entry(name, data):
    nb = name.encode("ascii") + b"\x00"
    mode = 0o100644 if name != "TRAILER!!!" else 0
    hdr = (
        f"070701"
        f"{1:08x}{mode:08x}{0:08x}{0:08x}{1:08x}{0:08x}"
        f"{len(data):08x}{0:08x}{0:08x}{0:08x}{0:08x}{len(nb):08x}{0:08x}"
    ).encode("ascii")
    out = hdr + nb
    while len(out) % 4 != 0:
        out += b"\x00"
    out += data
    while len(out) % 4 != 0:
        out += b"\x00"
    return out

def make_rpm_hdr(entries, pad8):
    store = bytearray()
    idx = bytearray()
    for tag, typ, cnt, raw in entries:
        off = len(store)
        idx += struct.pack(">IIII", tag, typ, off, cnt)
        store += raw
    intro = b"\x8e\xad\xe8\x01\x00\x00\x00\x00" + struct.pack(">II", len(entries), len(store))
    body = bytes(idx) + bytes(store)
    if pad8:
        rem = len(body) % 8
        if rem:
            body += b"\x00" * (8 - rem)
    return intro + body

def make_rpm(path, name, ver, rel, content_path, content_bytes):
    lead = bytearray(96)
    lead[0:5] = b"\xed\xab\xee\xdb\x06"
    sig = make_rpm_hdr([(268, 7, 16, b"\x5a" * 16)], True)
    hdr = make_rpm_hdr([
        (1000, 6, 1, name.encode() + b"\x00"),
        (1001, 6, 1, ver.encode() + b"\x00"),
        (1002, 6, 1, rel.encode() + b"\x00"),
        (1022, 6, 1, b"noarch\x00"),
        (1124, 6, 1, b"cpio\x00"),
        (1125, 6, 1, b"gzip\x00"),
    ], False)
    cpio = cpio_entry(content_path, content_bytes) + cpio_entry("TRAILER!!!", b"")
    payload = gzip.compress(cpio)
    with open(path, "wb") as f:
        f.write(lead + sig + hdr + payload)

def make_alpm(path, name, ver, content_path, content_bytes):
    with tarfile.open(path, mode="w:gz", format=tarfile.USTAR_FORMAT) as tf:
        pkginfo = f"pkgname = {name}\npkgver = {ver}\narch = any\npkgdesc = test\n".encode()
        ti = tarfile.TarInfo(".PKGINFO")
        ti.size = len(pkginfo)
        ti.mode = 0o644
        tf.addfile(ti, io.BytesIO(pkginfo))
        ti2 = tarfile.TarInfo(content_path)
        ti2.size = len(content_bytes)
        ti2.mode = 0o644
        tf.addfile(ti2, io.BytesIO(content_bytes))

make_deb(os.path.join(pkg_dir, "deb-a.deb"), "deb-a", "1:1.0-1", "usr/share/deb-a.txt", b"deb-a\n")
make_deb(os.path.join(pkg_dir, "deb-b.deb"), "deb-b", "2.0~rc1-1", "usr/share/deb-b.txt", b"deb-b\n")
make_rpm(os.path.join(pkg_dir, "rpm-a.rpm"), "rpm-a", "1.0", "1.fc43", "usr/share/rpm-a.txt", b"rpm-a\n")
make_rpm(os.path.join(pkg_dir, "rpm-b.rpm"), "rpm-b", "2.0", "1.fc43", "usr/share/rpm-b.txt", b"rpm-b\n")
make_alpm(os.path.join(pkg_dir, "arch-a.pkg.tar.gz"), "arch-a", "1.0-1", "usr/share/arch-a.txt", b"arch-a\n")
make_alpm(os.path.join(pkg_dir, "arch-b.pkg.tar.gz"), "arch-b", "2.0-1", "usr/share/arch-b.txt", b"arch-b\n")
PYEOF

cat >"$ALT_CFG" <<EOF
install_dir=$ALT_ROOT
arch-utils_db=/srv/lib/arch-utils_dir/arch-utils_db
deb_host=no
rpm_host=no
arch_host=no
allow_live_root=0
EOF

run_batch_check() {
    local backend="$1"
    local sub="$2"
    local p1="$3"
    local p2="$4"
    local f1="$5"
    local f2="$6"
    local out
    if out=$(NO_COLOR=1 _install/bin/arch-utils --config="$ALT_CFG" --root="$ALT_ROOT" "$backend" --install "$p1" "$p2" 2>&1); then
        if echo "$out" | grep -q "\[OK\] Batch complete: 2 package(s) installed (0 errors)" && \
           [ -f "$ALT_ROOT/$f1" ] && [ -f "$ALT_ROOT/$f2" ] && \
           [ -f "$ALT_ROOT/srv/lib/arch-utils_dir/arch-utils_db/$sub/installed_pkg.bin" ]; then
            printf -v line "[BATCH]   %-8s batch fetch/install (alt root)    : PASS (2 pkgs)" "$backend"
            emit "$line"
            record_pass
            return
        fi
    fi
    printf -v line "[BATCH]   %-8s batch fetch/install (alt root)    : FAIL" "$backend"
    emit "$line"
}

# 6-8. [BATCH] deb-pkg, rpm-pkg, arch-pkg isolated batch installs
run_batch_check "deb-pkg"  "deb"  "$PKG_DIR/deb-a.deb"  "$PKG_DIR/deb-b.deb"  "usr/share/deb-a.txt"  "usr/share/deb-b.txt"
run_batch_check "rpm-pkg"  "rpm"  "$PKG_DIR/rpm-a.rpm"  "$PKG_DIR/rpm-b.rpm"  "usr/share/rpm-a.txt"  "usr/share/rpm-b.txt"
run_batch_check "arch-pkg" "arch" "$PKG_DIR/arch-a.pkg.tar.gz" "$PKG_DIR/arch-b.pkg.tar.gz" "usr/share/arch-a.txt" "usr/share/arch-b.txt"

# 9. [ISOLATE] Host root & native DBs untouched
HOST_SNAP_AFTER=""
for p in /srv/lib/arch-utils_dir/arch-utils_db /var/lib/dpkg/status /var/lib/rpm /var/lib/pacman/local; do
    if [ -e "$p" ]; then
        HOST_SNAP_AFTER="${HOST_SNAP_AFTER}$(stat -c '%n:%Y:%s' "$p" 2>/dev/null || true)"$'\n'
    fi
done

if [ "$HOST_SNAP_BEFORE" = "$HOST_SNAP_AFTER" ]; then
    emit "[ISOLATE] Host root & native DBs untouched           : PASS"
    record_pass
else
    emit "[ISOLATE] Host root & native DBs untouched           : FAIL"
fi

emit "================================================================================"
if [ "$PASS_COUNT" -eq "$TOTAL_CHECKS" ]; then
    emit "VERDICT: ALL PACKAGE MANAGER CHECKS PASSED (${PASS_COUNT}/${TOTAL_CHECKS})"
    emit "================================================================================"
    printf "%s" "$REPORT_LINES" > "$PROOF_FILE"
    exit 0
else
    emit "VERDICT: ${PASS_COUNT}/${TOTAL_CHECKS} PACKAGE MANAGER CHECKS PASSED"
    emit "================================================================================"
    printf "%s" "$REPORT_LINES" > "$PROOF_FILE"
    exit 1
fi
