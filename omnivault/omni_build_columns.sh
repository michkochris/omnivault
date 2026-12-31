#!/usr/bin/env bash
set -e

# --- COLOR DEFINITIONS ---
C_RESET="\033[0m"
C_BOLD="\033[1m"
C_BLUE="\033[1;34m"
C_PURPLE="\033[1;35m"
C_GREEN="\033[1;32m"
C_CYAN="\033[1;36m"
C_YELLOW="\033[1;33m"

# --- COMPILER & FLAGS ---
CC="${CC:-gcc}"
CXX="${CXX:-g++}"

CFLAGS="${CFLAGS:--std=c89 -Wall -Wextra -O3 -DNDEBUG -fno-semantic-interposition -flto=auto -D_GNU_SOURCE -D_XOPEN_SOURCE=700}"
CXXFLAGS="${CXXFLAGS:--std=c++20 -Wall -Wextra -O3 -DNDEBUG -fno-exceptions -fno-rtti -flto=auto}"
SO_CFLAGS="${SO_CFLAGS:-$CFLAGS -fPIC -fvisibility=hidden -DOMNIVAULT_BUILD_SHARED}"
SO_CXXFLAGS="${SO_CXXFLAGS:-$CXXFLAGS -fPIC -fvisibility=hidden -DOMNIVAULT_BUILD_SHARED}"
TLS_HYBRID="${TLS_HYBRID:-0}"
if [ "$TLS_HYBRID" = "1" ]; then
    TLS_DRIVER_ENTRY="utility_tls13_hybrid.c:0"
else
    TLS_DRIVER_ENTRY="utility_tls13.c:0"
fi

left_sources=(
    "omni_core.c:0"
    "omni_cli.c:0"
    "omni_solaris.c:0"
    "omni_orbit.c:0"
    "omni_vanguard.c:0"
    "omni_vector.c:0"
    "omni_matrix.c:0"
    "utility_truematter.c:0"
    "utility_rawmatter.c:0"
    "utility_neomatter.c:0"
    "utility_voidmatter.c:0"
    "utility_mirrormatter.c:0"
    "utility_spinmatter.c:0"
    "utility_darkmatter.c:0"
    "utility_fluxmatter.c:0"
    "utility_oddmatter.c:0"
    "utility_submatter.c:0"
    "utility_exomatter.c:0"
    "utility_digestion.c:0"
    "utility_redmatter.c:0"
    "utility_protomatter.c:0"
    "utility_graymatter.c:0"
    "utility_nullmatter.c:0"
    "utility_psychic.c:0"
    "omni_beacon.c:0"
    "omni_http_fsm.c:0"
    "omni_stream.c:0"
    "utility_antimatter.c:0"
    "utility_defensive.c:0"
    "utility_utilities.c:0"
    "utility_exec.c:0"
    "utility_config.c:0"
    "utility_state.c:0"
    "utility_stream.c:0"
    "utility_http_fsm.c:0"
    "utility_net.c:0"
    "utility_h2.c:0"
    "utility_h3.c:0"
    "utility_deflate.c:0"
    "utility_slice.c:0"
    "utility_arena.c:0"
    "utility_intern.c:0"
    "utility_symtab.c:0"
    "utility_diag.c:0"
    "utility_scan.c:0"
    "utility_lexer.c:0"
    "utility_expr.c:0"
    "utility_regex.c:0"
    "utility_cmd.c:0"
    "perlz_val.c:0"
    "perlz_parse.c:0"
    "perlz_vm.c:0"
)

right_sources=(
    "utility_xz.c:0"
    "utility_zstd.c:0"
    "utility_cpio.c:0"
    "utility_tri_pkg.c:0"
    "utility_tri_pkg_deb.c:0"
    "utility_tri_pkg_rpm.c:0"
    "utility_tri_pkg_alpm.c:0"
    "utility_resolver.c:0"
    "utility_security.c:0"
    "utility_diff.c:0"
    "utility_keccak.c:0"
    "utility_mlkem768.c:0"
    "$TLS_DRIVER_ENTRY"
    "runepkg_config.c:0"
    "utility_host.c:0"
    "runepkg_storage.c:0"
    "utility_hashtable.c:0"
    "utility_package.c:0"
    "runepkg_completion.c:0"
    "runepkg_state.c:0"
    "runepkg_handle.c:0"
    "runepkg_crypto.c:0"
    "runepkg_install.c:0"
    "runepkg_cli.c:0"
    "util_dvf_cli.c:0"
    "util_dvf_auto.c:0"
    "util_dvf_config.c:0"
    "util_dvf_db.c:0"
    "util_dvf_fsm.c:0"
    "util_dvf_rpm.c:0"
    "omni_ipc.c:0"
    "omni_broker.c:0"
    "omni_spawn.c:0"
    "omni_event_loop.c:0"
    "omni_m4.c:0"
    "perlz_chan.c:0"
    "perlz_io.c:0"
    "perlz_sys.c:0"
    "perlz_cli.c:0"
    "omni_nebula.cc:1"
    "omni_pulsar.cc:1"
    "omni_quasar.cc:1"
    "omni_horizon.cc:1"
    "omni_ion.cc:1"
    "omni_titan.cc:1"
    "omni_index.cc:1"
    "omni_tui.cc:1"
    "omni_guard.cc:1"
    "omni_security.cc:1"
)

# Print two-column symmetrical build dashboard
printf "${C_CYAN}${C_BOLD}==> [Sci-Fi Sovereign] Symmetrical Two-Column Build Dashboard (${TOOLCHAIN:-$CC} / $CC + $CXX)${C_RESET}\n"
printf "${C_BLUE}${C_BOLD}  [COLUMN A (${#left_sources[@]} modules)]                  ${C_PURPLE}${C_BOLD}[COLUMN B (${#right_sources[@]} modules)]${C_RESET}\n"
printf "${C_CYAN}---------------------------------------------------------------------------${C_RESET}\n"

max_len=${#left_sources[@]}
if [ ${#right_sources[@]} -gt "$max_len" ]; then
    max_len=${#right_sources[@]}
fi

for ((i=0; i<max_len; i++)); do
    l_entry="${left_sources[i]:-}"
    r_entry="${right_sources[i]:-}"

    l_str=""
    l_color=""
    if [ -n "$l_entry" ]; then
        l_src="${l_entry%:*}"
        l_cxx="${l_entry#*:}"
        if [ "$l_cxx" = "1" ]; then
            l_str="CXX  $l_src"
            l_color="$C_PURPLE"
        else
            l_str="CC   $l_src"
            l_color="$C_BLUE"
        fi
    fi

    r_str=""
    r_color=""
    if [ -n "$r_entry" ]; then
        r_src="${r_entry%:*}"
        r_cxx="${r_entry#*:}"
        if [ "$r_cxx" = "1" ]; then
            r_str="CXX  $r_src"
            r_color="$C_PURPLE"
        else
            r_str="CC   $r_src"
            r_color="$C_BLUE"
        fi
    fi

    printf "%b%-38s%b %b%s%b\n" "$l_color" "$l_str" "$C_RESET" "$r_color" "$r_str" "$C_RESET"
done

# Parallel compilation logic
compile_module() {
    local src="$1"
    local is_cxx="$2"
    local compiler cflags pic_cflags obj pic_obj

    if [ "$is_cxx" = "1" ]; then
        compiler="$CXX"
        cflags="$CXXFLAGS"
        pic_cflags="$SO_CXXFLAGS"
    else
        compiler="$CC"
        cflags="$CFLAGS"
        pic_cflags="$SO_CFLAGS"
    fi

    obj="${src%.*}.o"
    pic_obj="${src%.*}.so.o"

    if [ ! -f "$obj" ] || [ "$src" -nt "$obj" ]; then
        $compiler $cflags -c "$src" -o "$obj"
    fi

    if [ ! -f "$pic_obj" ] || [ "$src" -nt "$pic_obj" ]; then
        $compiler $pic_cflags -c "$src" -o "$pic_obj"
    fi
}

all_entries=("${left_sources[@]}" "${right_sources[@]}")
pids=()

for entry in "${all_entries[@]}"; do
    src="${entry%:*}"
    is_cxx="${entry#*:}"
    compile_module "$src" "$is_cxx" &
    pids+=($!)
done

fail=0
for pid in "${pids[@]}"; do
    if ! wait "$pid"; then
        fail=1
    fi
done

if [ "$fail" -ne 0 ]; then
    exit 1
fi

printf "${C_GREEN}${C_BOLD}==> Perfectly symmetrical two-column parallel compilation completed successfully!${C_RESET}\n"
