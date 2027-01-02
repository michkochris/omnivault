/******************************************************************************
- Filename:    omnivault_guard.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-25
- Description: Layer 1/2 C++20 RAII Scope Guards, noexcept FFI Boundary Gates,
               and Compile-Time ABI Layout Locks (C89 <-> C++20 Seam).
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef OMNI_GUARD_H
#define OMNI_GUARD_H

#include "utility_security.h"
#include "utility_slice.h"
#include "utility_arena.h"
#include "utility_interner.h"
#include "utility_symbol_table.h"
#include "utility_diagnostic.h"
#include "utility_scanner.h"
#include "utility_lexer.h"
#include "utility_expression.h"
#include "utility_regex.h"
#include "utility_diff.h"
#include "utility_tri_pkg.h"
#include "utility_resolver.h"
#include "utility_psychic.h"
#include "utility_command.h"
#include "utility_config.h"
#include "omnivault_echelon_shm.h"
#include "perlz_api_abi.h"
#include "perlz_xs_interface.h"
#include "utility_glue_interface.h"
#include "utility_glue_bridge.h"
#include "utility_ccc_ir.h"
#include "luaz_stack_interface.h"
#include "utility_aderegt_color.h"
#include "utility_aderegt_lens.h"
#include "a-de-regt_color.h"
#include "a-de-regt_diag.h"
#include "a-de-regt_precise_lens.h"

#ifdef __cplusplus
#include <cstddef>
#include <string>
#include <unistd.h>

namespace omnivault {
namespace guard {

/* Compile-time C89 <-> C++20 ABI Layout Locks */
/* perlz Public Embedding ABI Locks (perlz_api_abi.h) */
static_assert(PERLZ_ABI_VERSION == 2U, "PERLZ_ABI_VERSION ABI mismatch");
static_assert(offsetof(perlz_cfg_t, abi_version) == 0U, "perlz_cfg_t.abi_version offset mismatch");
static_assert(offsetof(perlz_cfg_t, struct_size) == 4U, "perlz_cfg_t.struct_size offset mismatch");
static_assert(offsetof(perlz_cfg_t, max_steps) == 8U, "perlz_cfg_t.max_steps offset mismatch");
static_assert(offsetof(perlz_cfg_t, max_thr_mem) == 16U, "perlz_cfg_t.max_thr_mem offset mismatch");
static_assert(offsetof(perlz_cfg_t, max_call_depth) == 24U, "perlz_cfg_t.max_call_depth offset mismatch");
static_assert(offsetof(perlz_cfg_t, flags) == 28U, "perlz_cfg_t.flags offset mismatch");
static_assert(sizeof(perlz_cfg_t) == 40U + 4U * sizeof(void *), "perlz_cfg_t portable ABI size mismatch");
static_assert(offsetof(perlz_result_t, status_code) == 0U, "perlz_result_t.status_code offset mismatch");
static_assert(offsetof(perlz_result_t, exit_code) == 4U, "perlz_result_t.exit_code offset mismatch");
static_assert(offsetof(perlz_result_t, err_msg) == 32U, "perlz_result_t.err_msg offset mismatch");
static_assert(sizeof(perlz_result_t) == 160U, "perlz_result_t ABI size mismatch");
#if defined(__LP64__) || defined(_LP64)
static_assert(sizeof(perlz_cfg_t) == 72U, "perlz_cfg_t LP64 ABI size mismatch");
#endif

/* perlz Tier 3 XS ABI Locks (perlz_xs_interface.h) */
static_assert(PERLZ_XS_ABI_MAGIC == 0x505A5853UL, "PERLZ_XS_ABI_MAGIC ABI mismatch");
static_assert(PERLZ_XS_ABI_VERSION_1 == 1UL, "PERLZ_XS_ABI_VERSION_1 ABI mismatch");
static_assert(offsetof(perlz_xs_fn_t, name) == 0U, "perlz_xs_fn_t.name offset mismatch");
static_assert(sizeof(perlz_xs_fn_t) == 2U * sizeof(void *) + 8U, "perlz_xs_fn_t portable ABI size mismatch");
static_assert(offsetof(perlz_xs_module_desc_t, abi_magic) == 0U, "perlz_xs_module_desc_t.abi_magic offset mismatch");
static_assert(offsetof(perlz_xs_module_desc_t, abi_version) == 4U, "perlz_xs_module_desc_t.abi_version offset mismatch");
static_assert(offsetof(perlz_xs_module_desc_t, struct_size) == 8U, "perlz_xs_module_desc_t.struct_size offset mismatch");
#if defined(__LP64__) || defined(_LP64)
static_assert(sizeof(perlz_xs_fn_t) == 24U, "perlz_xs_fn_t LP64 ABI size mismatch");
static_assert(offsetof(perlz_xs_fn_t, fn) == 8U, "perlz_xs_fn_t.fn LP64 offset mismatch");
static_assert(offsetof(perlz_xs_fn_t, min_args) == 16U, "perlz_xs_fn_t.min_args LP64 offset mismatch");
static_assert(offsetof(perlz_xs_fn_t, max_args) == 20U, "perlz_xs_fn_t.max_args LP64 offset mismatch");
static_assert(sizeof(perlz_xs_module_desc_t) == 56U, "perlz_xs_module_desc_t LP64 ABI size mismatch");
static_assert(offsetof(perlz_xs_module_desc_t, module_name) == 16U, "perlz_xs_module_desc_t.module_name LP64 offset mismatch");
static_assert(offsetof(perlz_xs_module_desc_t, functions) == 24U, "perlz_xs_module_desc_t.functions LP64 offset mismatch");
static_assert(offsetof(perlz_xs_module_desc_t, function_count) == 32U, "perlz_xs_module_desc_t.function_count LP64 offset mismatch");
static_assert(offsetof(perlz_xs_module_desc_t, boot_fn) == 40U, "perlz_xs_module_desc_t.boot_fn LP64 offset mismatch");
static_assert(offsetof(perlz_xs_module_desc_t, fini_fn) == 48U, "perlz_xs_module_desc_t.fini_fn LP64 offset mismatch");
#endif

/* Layer 0 Glue & CDEF ABI Locks (utility_glue_interface.h) */
static_assert(UTILITY_GLUE_OK == 0, "UTILITY_GLUE_OK ABI mismatch");
static_assert(UTILITY_GLUE_ERR_CPP_EXCEPTION == -8, "UTILITY_GLUE_ERR_CPP_EXCEPTION ABI mismatch");
static_assert(UTILITY_GLUE_ERR_UNSUPPORTED_SIG == -10, "UTILITY_GLUE_ERR_UNSUPPORTED_SIG ABI mismatch");
static_assert(offsetof(utility_cdef_field_t, name) == 0U, "utility_cdef_field_t.name offset mismatch");
static_assert(offsetof(utility_cdef_struct_t, name) == 0U, "utility_cdef_struct_t.name offset mismatch");
static_assert(offsetof(utility_cdef_val_t, kind) == 0U, "utility_cdef_val_t.kind offset mismatch");
#if defined(__LP64__) || defined(_LP64)
static_assert(sizeof(utility_cdef_field_t) == 64U, "utility_cdef_field_t LP64 ABI size mismatch");
static_assert(offsetof(utility_cdef_field_t, offset) == 8U, "utility_cdef_field_t.offset LP64 mismatch");
static_assert(offsetof(utility_cdef_field_t, size) == 16U, "utility_cdef_field_t.size LP64 mismatch");
static_assert(offsetof(utility_cdef_field_t, array_len) == 24U, "utility_cdef_field_t.array_len LP64 mismatch");
static_assert(offsetof(utility_cdef_field_t, kind) == 32U, "utility_cdef_field_t.kind LP64 mismatch");
static_assert(offsetof(utility_cdef_field_t, is_bitfield) == 40U, "utility_cdef_field_t.is_bitfield LP64 mismatch");
static_assert(offsetof(utility_cdef_field_t, nested_struct_id) == 56U, "utility_cdef_field_t.nested_struct_id LP64 mismatch");
static_assert(sizeof(utility_cdef_struct_t) == 48U, "utility_cdef_struct_t LP64 ABI size mismatch");
static_assert(offsetof(utility_cdef_struct_t, size) == 8U, "utility_cdef_struct_t.size LP64 mismatch");
static_assert(offsetof(utility_cdef_struct_t, align) == 16U, "utility_cdef_struct_t.align LP64 mismatch");
static_assert(offsetof(utility_cdef_struct_t, fields) == 24U, "utility_cdef_struct_t.fields LP64 mismatch");
static_assert(offsetof(utility_cdef_struct_t, field_count) == 32U, "utility_cdef_struct_t.field_count LP64 mismatch");
static_assert(sizeof(utility_cdef_val_t) == 24U, "utility_cdef_val_t LP64 ABI size mismatch");
static_assert(offsetof(utility_cdef_val_t, u) == 8U, "utility_cdef_val_t.u LP64 mismatch");
#endif

/* Clean-Room luaz Virtual-Stack & LZGL Module Descriptor ABI Locks (luaz_stack_interface.h) */
static_assert(LUAZ_ABI_MAGIC == 0x4C5A474CUL, "LUAZ_ABI_MAGIC ABI mismatch");
static_assert(LUAZ_ABI_VERSION_1 == 1UL, "LUAZ_ABI_VERSION_1 ABI mismatch");
static_assert(offsetof(luaz_fn_entry_t, name) == 0U, "luaz_fn_entry_t.name offset mismatch");
static_assert(sizeof(luaz_fn_entry_t) == 2U * sizeof(void *) + 8U, "luaz_fn_entry_t portable ABI size mismatch");
static_assert(offsetof(luaz_module_desc_t, abi_magic) == 0U, "luaz_module_desc_t.abi_magic offset mismatch");
static_assert(offsetof(luaz_module_desc_t, abi_version) == 4U, "luaz_module_desc_t.abi_version offset mismatch");
static_assert(offsetof(luaz_module_desc_t, struct_size) == 8U, "luaz_module_desc_t.struct_size offset mismatch");
#if defined(__LP64__) || defined(_LP64)
static_assert(sizeof(luaz_fn_entry_t) == 24U, "luaz_fn_entry_t LP64 ABI size mismatch");
static_assert(offsetof(luaz_fn_entry_t, fn) == 8U, "luaz_fn_entry_t.fn LP64 offset mismatch");
static_assert(offsetof(luaz_fn_entry_t, min_args) == 16U, "luaz_fn_entry_t.min_args LP64 offset mismatch");
static_assert(offsetof(luaz_fn_entry_t, max_args) == 20U, "luaz_fn_entry_t.max_args LP64 offset mismatch");
static_assert(sizeof(luaz_module_desc_t) == 56U, "luaz_module_desc_t LP64 ABI size mismatch");
static_assert(offsetof(luaz_module_desc_t, module_name) == 16U, "luaz_module_desc_t.module_name LP64 offset mismatch");
static_assert(offsetof(luaz_module_desc_t, functions) == 24U, "luaz_module_desc_t.functions LP64 offset mismatch");
static_assert(offsetof(luaz_module_desc_t, function_count) == 32U, "luaz_module_desc_t.function_count LP64 offset mismatch");
static_assert(offsetof(luaz_module_desc_t, boot_fn) == 40U, "luaz_module_desc_t.boot_fn LP64 offset mismatch");
static_assert(offsetof(luaz_module_desc_t, fini_fn) == 48U, "luaz_module_desc_t.fini_fn LP64 offset mismatch");
#endif

static_assert(sizeof(echelon_fd_msg_t) == 24U, "echelon_fd_msg_t ABI size mismatch");
static_assert(offsetof(echelon_fd_msg_t, magic) == 0U, "echelon_fd_msg_t.magic offset mismatch");
static_assert(offsetof(echelon_fd_msg_t, op) == 4U, "echelon_fd_msg_t.op offset mismatch");

static_assert(offsetof(echelon_shm_entry_t, name) == 0U, "echelon_shm_entry_t.name offset mismatch");
static_assert(offsetof(echelon_shm_entry_t, pid) == 64U, "echelon_shm_entry_t.pid offset mismatch");
static_assert(offsetof(echelon_shm_entry_t, state) == 68U, "echelon_shm_entry_t.state offset mismatch");
static_assert(offsetof(echelon_shm_entry_t, start_ticks) == 72U, "echelon_shm_entry_t.start_ticks offset mismatch");

static_assert(offsetof(echelon_shm_buffer_t, magic) == 0U, "echelon_shm_buffer_t.magic offset mismatch");
static_assert(offsetof(echelon_shm_buffer_t, version) == 4U, "echelon_shm_buffer_t.version offset mismatch");
static_assert(offsetof(echelon_shm_buffer_t, generation) == 8U, "echelon_shm_buffer_t.generation offset mismatch");

static_assert(offsetof(utility_rpm_sig_info_t, sig_offset) == 0U, "utility_rpm_sig_info_t.sig_offset mismatch");
static_assert(offsetof(utility_rpm_sig_info_t, hdr_offset) == 16U, "utility_rpm_sig_info_t.hdr_offset mismatch");
static_assert(offsetof(utility_tri_cfg_t, debian_dir) == 0U, "utility_tri_cfg_t.debian_dir mismatch");
static_assert(sizeof(((utility_tri_cfg_t *)0)->cfg_state) == 4U, "utility_tri_cfg_t.cfg_state fixed-width ABI mismatch");
static_assert(sizeof(((utility_tri_cfg_t *)0)->fault_code) == 4U, "utility_tri_cfg_t.fault_code fixed-width ABI mismatch");
static_assert(sizeof(((utility_tri_cfg_t *)0)->fault_line) == 4U, "utility_tri_cfg_t.fault_line fixed-width ABI mismatch");
static_assert(offsetof(utility_tri_cfg_t, fault_code) == offsetof(utility_tri_cfg_t, cfg_state) + 4U,
              "utility_tri_cfg_t.fault_code tail alignment mismatch");
static_assert(offsetof(utility_tri_cfg_t, fault_line) == offsetof(utility_tri_cfg_t, fault_code) + 4U,
              "utility_tri_cfg_t.fault_line tail alignment mismatch");
static_assert(UTILITY_STATE_FAULT == -2, "UTILITY_STATE_FAULT constant ABI mismatch");
static_assert(UTILITY_PKG_VER_MAX_INPUT == 4096U, "UTILITY_PKG_VER_MAX_INPUT constant ABI mismatch");
static_assert(sizeof(utility_pkg_record_t) == 560U, "utility_pkg_record_t ABI size mismatch");
static_assert(sizeof(utility_installed_record_t) == 496U, "utility_installed_record_t ABI size mismatch");

/* Layer 0 Minimal-Rescue Resolver & pkgdeps.bin Companion Store ABI Locks */
static_assert(UTILITY_PKGDEPS_VERSION == 1U, "UTILITY_PKGDEPS_VERSION ABI mismatch");
static_assert(UTILITY_PKGDEPS_HDR_SIZE == 32U, "UTILITY_PKGDEPS_HDR_SIZE ABI mismatch");
static_assert(UTILITY_RESOLVER_DEFAULT_DEPTH == 16U, "UTILITY_RESOLVER_DEFAULT_DEPTH ABI mismatch");

/* Layer 0 a-de-regt Shared Color & Structural Scanner ABI Locks */
static_assert(offsetof(ade_color_theme_t, reset) == 0U, "ade_color_theme_t.reset offset mismatch");
static_assert(sizeof(ade_color_theme_t) == 9U * sizeof(const char *), "ade_color_theme_t ABI size mismatch");
static_assert(offsetof(ade_lens_anomaly_t, kind) == 0U, "ade_lens_anomaly_t.kind offset mismatch");
static_assert(offsetof(ade_lens_anomaly_t, line) == 4U, "ade_lens_anomaly_t.line offset mismatch");
static_assert(offsetof(ade_lens_anomaly_t, col) == 8U, "ade_lens_anomaly_t.col offset mismatch");
static_assert(offsetof(ade_lens_anomaly_t, message) == 16U, "ade_lens_anomaly_t.message offset mismatch");
static_assert(sizeof(ade_lens_anomaly_t) == 96U, "ade_lens_anomaly_t ABI size mismatch");
static_assert(offsetof(ade_lens_scan_report_t, lines) == 0U, "ade_lens_scan_report_t.lines offset mismatch");
static_assert(offsetof(ade_lens_scan_report_t, first_anomaly) == 24U, "ade_lens_scan_report_t.first_anomaly offset mismatch");
static_assert(offsetof(ade_lens_scan_report_t, balanced) == 120U, "ade_lens_scan_report_t.balanced offset mismatch");
static_assert(sizeof(ade_lens_scan_report_t) == 128U, "ade_lens_scan_report_t ABI size mismatch");

/* Co-Equal Layer 0 a-de-regt Dual-Engine Split ABI Locks */
static_assert(offsetof(adr_palette_t, white) == 0U, "adr_palette_t.white offset mismatch");
static_assert(offsetof(adr_palette_t, green) == 5U * sizeof(const char *), "adr_palette_t.green offset mismatch");
static_assert(sizeof(adr_palette_t) == 7U * sizeof(const char *), "adr_palette_t ABI size mismatch");
static_assert(offsetof(adr_diag_entry_t, severity) == 0U, "adr_diag_entry_t.severity offset mismatch");
static_assert(offsetof(adr_diag_entry_t, file) == 32U, "adr_diag_entry_t.file offset mismatch");
static_assert(offsetof(adr_diag_entry_t, message) == 96U, "adr_diag_entry_t.message offset mismatch");
static_assert(sizeof(adr_diag_entry_t) == 192U, "adr_diag_entry_t ABI size mismatch");
static_assert(offsetof(adr_precise_result_t, matched) == 0U, "adr_precise_result_t.matched offset mismatch");
static_assert(offsetof(adr_precise_result_t, frontier_offset) == 144U, "adr_precise_result_t.frontier_offset offset mismatch");
static_assert(offsetof(adr_precise_result_t, reason) == 168U, "adr_precise_result_t.reason offset mismatch");
static_assert(sizeof(adr_precise_result_t) == 248U, "adr_precise_result_t ABI size mismatch");
static_assert(UTILITY_RESOLVER_HARD_MAX_DEPTH == 32U, "UTILITY_RESOLVER_HARD_MAX_DEPTH ABI mismatch");
static_assert(sizeof(utility_resolver_opts_t) == 24U, "utility_resolver_opts_t fixed-width ABI size mismatch");
static_assert(offsetof(utility_resolver_opts_t, mode) == 0U, "utility_resolver_opts_t.mode offset mismatch");
static_assert(offsetof(utility_resolver_opts_t, max_depth) == 4U, "utility_resolver_opts_t.max_depth offset mismatch");
static_assert(offsetof(utility_resolver_opts_t, show_pruned) == 20U, "utility_resolver_opts_t.show_pruned offset mismatch");
static_assert(offsetof(utility_pkgdeps_store_t, mapped) == 0U, "utility_pkgdeps_store_t.mapped offset mismatch");
static_assert(sizeof(((utility_pkgdeps_store_t *)0)->distro_id) == 4U, "utility_pkgdeps_store_t.distro_id fixed-width ABI mismatch");

/* Layer 0 CLI Command Context ABI Locks (utility_nullmatter_ctx_t / utility_command.h) */
static_assert(offsetof(utility_nullmatter_ctx_t, sysroot) == 0U, "utility_nullmatter_ctx_t.sysroot offset mismatch");
static_assert(sizeof(((utility_nullmatter_ctx_t *)0)->max_bytes) == 8U, "utility_nullmatter_ctx_t.max_bytes fixed-width ABI mismatch");
static_assert(sizeof(((utility_nullmatter_ctx_t *)0)->verbose) == 4U, "utility_nullmatter_ctx_t.verbose fixed-width ABI mismatch");
static_assert(sizeof(((utility_nullmatter_ctx_t *)0)->reserved) == 4U, "utility_nullmatter_ctx_t.reserved fixed-width ABI mismatch");
static_assert(UTILITY_CMD_DEFAULT_MAX_BYTES == (64U * 1024U * 1024U), "UTILITY_CMD_DEFAULT_MAX_BYTES ABI mismatch");
#if defined(__LP64__) || defined(_LP64)
static_assert(sizeof(utility_nullmatter_ctx_t) == 24U, "utility_nullmatter_ctx_t LP64 ABI size mismatch");
static_assert(offsetof(utility_nullmatter_ctx_t, max_bytes) == 8U, "utility_nullmatter_ctx_t.max_bytes LP64 offset mismatch");
static_assert(offsetof(utility_nullmatter_ctx_t, verbose) == 16U, "utility_nullmatter_ctx_t.verbose LP64 offset mismatch");
static_assert(offsetof(utility_nullmatter_ctx_t, reserved) == 20U, "utility_nullmatter_ctx_t.reserved LP64 offset mismatch");
#endif

/* Layer 0 Tri-Distro Doctor Engine (utility_psychic.h) Portable + LP64 ABI Locks */
static_assert(UTILITY_PSYCHIC_DISTRO_AUTO == 0U, "UTILITY_PSYCHIC_DISTRO_AUTO ABI mismatch");
static_assert(UTILITY_PSYCHIC_DISTRO_DEB  == 1U, "UTILITY_PSYCHIC_DISTRO_DEB ABI mismatch");
static_assert(UTILITY_PSYCHIC_DISTRO_RPM  == 2U, "UTILITY_PSYCHIC_DISTRO_RPM ABI mismatch");
static_assert(UTILITY_PSYCHIC_DISTRO_ARCH == 3U, "UTILITY_PSYCHIC_DISTRO_ARCH ABI mismatch");
static_assert(UTILITY_PSYCHIC_DISTRO_MUSL == 4U, "UTILITY_PSYCHIC_DISTRO_MUSL ABI mismatch");
static_assert(sizeof(utility_psychic_opts_t) == sizeof(const char *) + 4U * sizeof(uint32_t),
              "utility_psychic_opts_t portable ABI size mismatch");
static_assert(sizeof(utility_psychic_report_t) == 16U * sizeof(uint32_t),
              "utility_psychic_report_t portable ABI size mismatch");
static_assert(offsetof(utility_psychic_opts_t, root_dir) == 0U,
              "utility_psychic_opts_t.root_dir offset mismatch");
static_assert(offsetof(utility_psychic_report_t, detected_distro) == 0U,
              "utility_psychic_report_t.detected_distro offset mismatch");
static_assert(offsetof(utility_psychic_report_t, db_drift_count) == 60U,
              "utility_psychic_report_t.db_drift_count offset mismatch");
#if defined(__LP64__) || defined(_LP64)
static_assert(sizeof(void *) == 8U, "LP64 pointer size sanity check");
static_assert(sizeof(utility_psychic_opts_t) == 24U, "utility_psychic_opts_t LP64 ABI size mismatch");
static_assert(offsetof(utility_psychic_opts_t, distro_id) == 8U, "utility_psychic_opts_t.distro_id LP64 offset mismatch");
static_assert(offsetof(utility_psychic_opts_t, flags) == 12U, "utility_psychic_opts_t.flags LP64 offset mismatch");
static_assert(offsetof(utility_psychic_opts_t, max_entries) == 16U, "utility_psychic_opts_t.max_entries LP64 offset mismatch");
static_assert(offsetof(utility_psychic_opts_t, reserved) == 20U, "utility_psychic_opts_t.reserved LP64 offset mismatch");
#endif

/* Layer 0 Gen 2 Phase [1] Portable + LP64 ABI Layout Locks */
static_assert(offsetof(utility_slice_t, data) == 0U, "utility_slice_t.data offset mismatch");
static_assert(sizeof(utility_slice_t) == 2U * sizeof(void *), "utility_slice_t portable ABI size mismatch");
static_assert(offsetof(utility_diag_t, code) == 0U, "utility_diag_t.code offset mismatch");
static_assert(sizeof(utility_sym_id_t) == 4U, "utility_sym_id_t ABI size mismatch");
#if defined(__LP64__) || defined(_LP64)
static_assert(sizeof(utility_slice_t) == 16U, "utility_slice_t LP64 ABI size mismatch");
static_assert(offsetof(utility_slice_t, len) == 8U, "utility_slice_t.len LP64 offset mismatch");
#endif

/* Layer 0 Gen 2b Compiler Plumbing (utility_symbol_table.h / utility_diagnostic.h) ABI Locks */
static_assert(UTILITY_SYM_INVALID == 0U, "UTILITY_SYM_INVALID ABI mismatch");
static_assert(offsetof(utility_sym_entry_t, sym_id) == 0U, "utility_sym_entry_t.sym_id offset mismatch");
static_assert(offsetof(utility_sym_entry_t, ns) == 4U, "utility_sym_entry_t.ns offset mismatch");
static_assert(offsetof(utility_sym_entry_t, kind) == 6U, "utility_sym_entry_t.kind offset mismatch");
static_assert(offsetof(utility_sym_entry_t, scope_depth) == 8U, "utility_sym_entry_t.scope_depth offset mismatch");
static_assert(offsetof(utility_sym_entry_t, flags) == 12U, "utility_sym_entry_t.flags offset mismatch");
static_assert(offsetof(utility_sym_entry_t, type_id) == 16U, "utility_sym_entry_t.type_id offset mismatch");
static_assert(offsetof(utility_sym_entry_t, line) == 20U, "utility_sym_entry_t.line offset mismatch");
static_assert(offsetof(utility_sym_entry_t, col) == 24U, "utility_sym_entry_t.col offset mismatch");
static_assert(offsetof(utility_sym_entry_t, reserved) == 28U, "utility_sym_entry_t.reserved offset mismatch");
static_assert(offsetof(utility_sym_entry_t, aux_u64) == 32U, "utility_sym_entry_t.aux_u64 offset mismatch");
static_assert(offsetof(utility_sym_entry_t, user_ptr) == 40U, "utility_sym_entry_t.user_ptr offset mismatch");
static_assert(sizeof(utility_sym_entry_t) == 40U + sizeof(void *),
              "utility_sym_entry_t portable ABI size mismatch");
static_assert(offsetof(utility_diag_item_t, severity) == 0U, "utility_diag_item_t.severity offset mismatch");
static_assert(offsetof(utility_diag_item_t, code) == 4U, "utility_diag_item_t.code offset mismatch");
static_assert(offsetof(utility_diag_item_t, file_id) == 8U, "utility_diag_item_t.file_id offset mismatch");
static_assert(offsetof(utility_diag_item_t, line) == 12U, "utility_diag_item_t.line offset mismatch");
static_assert(offsetof(utility_diag_item_t, col) == 16U, "utility_diag_item_t.col offset mismatch");
static_assert(offsetof(utility_diag_item_t, span_len) == 20U, "utility_diag_item_t.span_len offset mismatch");
static_assert(offsetof(utility_diag_item_t, parent_idx) == 24U, "utility_diag_item_t.parent_idx offset mismatch");
static_assert(offsetof(utility_diag_item_t, reserved) == 28U, "utility_diag_item_t.reserved offset mismatch");
static_assert(offsetof(utility_diag_item_t, msg_slice) == 32U, "utility_diag_item_t.msg_slice offset mismatch");
static_assert(sizeof(utility_diag_item_t) == 32U + sizeof(utility_slice_t),
              "utility_diag_item_t portable ABI size mismatch");
#if defined(__LP64__) || defined(_LP64)
static_assert(sizeof(utility_sym_entry_t) == 48U, "utility_sym_entry_t LP64 ABI size mismatch");
static_assert(sizeof(utility_diag_item_t) == 48U, "utility_diag_item_t LP64 ABI size mismatch");
static_assert(sizeof(utility_scan_t) == 32U, "utility_scan_t LP64 ABI size mismatch");
static_assert(offsetof(utility_scan_t, line) == 24U, "utility_scan_t.line LP64 offset mismatch");
static_assert(offsetof(utility_scan_t, col) == 28U, "utility_scan_t.col LP64 offset mismatch");
#endif
static_assert(offsetof(utility_scan_t, data) == 0U, "utility_scan_t.data offset mismatch");
static_assert(sizeof(utility_scan_t) == 3U * sizeof(void *) + 8U,
              "utility_scan_t portable ABI size mismatch");

/* Layer 0 Gen 2 Phase [2] Portable + LP64 ABI Layout Locks */
static_assert(offsetof(utility_token_t, kind) == 0U, "utility_token_t.kind offset mismatch");
static_assert(sizeof(utility_token_t) >= 2U * sizeof(utility_slice_t) + 3U * sizeof(size_t), "utility_token_t portable ABI size mismatch");
#if defined(__LP64__) || defined(_LP64)
static_assert(sizeof(utility_token_t) == 72U, "utility_token_t LP64 ABI size mismatch");
static_assert(offsetof(utility_token_t, flags) == 4U, "utility_token_t.flags LP64 offset mismatch");
static_assert(offsetof(utility_token_t, lexeme) == 8U, "utility_token_t.lexeme LP64 offset mismatch");
static_assert(offsetof(utility_token_t, payload) == 24U, "utility_token_t.payload LP64 offset mismatch");
static_assert(offsetof(utility_token_t, sym_id) == 40U, "utility_token_t.sym_id LP64 offset mismatch");
static_assert(offsetof(utility_token_t, line) == 48U, "utility_token_t.line LP64 offset mismatch");
static_assert(offsetof(utility_token_t, col) == 56U, "utility_token_t.col LP64 offset mismatch");
static_assert(offsetof(utility_token_t, offset) == 64U, "utility_token_t.offset LP64 offset mismatch");
#endif

/* Layer 0 Gen 2 Phase [3] Portable + LP64 ABI Layout Locks */
static_assert(offsetof(utility_expr_result_t, i64) == 0U, "utility_expr_result_t.i64 offset mismatch");
static_assert(sizeof(utility_expr_result_t) >= 24U, "utility_expr_result_t portable ABI size mismatch");
#if defined(__LP64__) || defined(_LP64)
static_assert(sizeof(utility_expr_result_t) == 24U, "utility_expr_result_t LP64 ABI size mismatch");
static_assert(offsetof(utility_expr_result_t, u64) == 8U, "utility_expr_result_t.u64 LP64 offset mismatch");
static_assert(offsetof(utility_expr_result_t, warn_flags) == 16U, "utility_expr_result_t.warn_flags LP64 offset mismatch");
static_assert(offsetof(utility_expr_result_t, mode_used) == 20U, "utility_expr_result_t.mode_used LP64 offset mismatch");
#endif

/* Layer 0 Gen 2 Phase [4a] Portable + LP64 ABI Layout Locks */
static_assert(offsetof(utility_regex_match_t, group_count) == 0U, "utility_regex_match_t.group_count offset mismatch");
static_assert(sizeof(utility_regex_match_t) >= sizeof(size_t) + UTILITY_REGEX_MAX_GROUPS * sizeof(utility_slice_t) + UTILITY_REGEX_MAX_GROUPS, "utility_regex_match_t portable ABI size mismatch");
#if defined(__LP64__) || defined(_LP64)
static_assert(sizeof(utility_regex_match_t) == 280U, "utility_regex_match_t LP64 ABI size mismatch");
static_assert(offsetof(utility_regex_match_t, groups) == 8U, "utility_regex_match_t.groups LP64 offset mismatch");
static_assert(offsetof(utility_regex_match_t, present) == 264U, "utility_regex_match_t.present LP64 offset mismatch");
#endif

/* Layer 0 Gen 2 Phase [4b] Portable + LP64 ABI Layout Locks */
static_assert(offsetof(utility_diff_opts_t, old_label) == 0U, "utility_diff_opts_t.old_label offset mismatch");
static_assert(sizeof(utility_diff_opts_t) >= 2U * sizeof(utility_slice_t) + 3U * sizeof(size_t) + 8U, "utility_diff_opts_t portable ABI size mismatch");
static_assert(offsetof(utility_diff_stats_t, old_lines) == 0U, "utility_diff_stats_t.old_lines offset mismatch");
static_assert(sizeof(utility_diff_stats_t) >= 6U * sizeof(size_t) + 8U, "utility_diff_stats_t portable ABI size mismatch");
static_assert(offsetof(utility_patch_opts_t, strip_components) == 0U, "utility_patch_opts_t.strip_components offset mismatch");
static_assert(sizeof(utility_patch_opts_t) >= 4U * sizeof(size_t) + 8U, "utility_patch_opts_t portable ABI size mismatch");
static_assert(offsetof(utility_patch_result_t, target_path) == 0U, "utility_patch_result_t.target_path offset mismatch");
static_assert(sizeof(utility_patch_result_t) >= sizeof(utility_slice_t) + 4U * sizeof(size_t) + 8U, "utility_patch_result_t portable ABI size mismatch");
#if defined(__LP64__) || defined(_LP64)
static_assert(sizeof(utility_diff_opts_t) == 64U, "utility_diff_opts_t LP64 ABI size mismatch");
static_assert(offsetof(utility_diff_opts_t, new_label) == 16U, "utility_diff_opts_t.new_label LP64 offset mismatch");
static_assert(offsetof(utility_diff_opts_t, context_lines) == 32U, "utility_diff_opts_t.context_lines LP64 offset mismatch");
static_assert(offsetof(utility_diff_opts_t, max_edit_distance) == 40U, "utility_diff_opts_t.max_edit_distance LP64 offset mismatch");
static_assert(offsetof(utility_diff_opts_t, max_lines) == 48U, "utility_diff_opts_t.max_lines LP64 offset mismatch");
static_assert(offsetof(utility_diff_opts_t, flags) == 56U, "utility_diff_opts_t.flags LP64 offset mismatch");
static_assert(sizeof(utility_diff_stats_t) == 56U, "utility_diff_stats_t LP64 ABI size mismatch");
static_assert(offsetof(utility_diff_stats_t, edit_distance) == 40U, "utility_diff_stats_t.edit_distance LP64 offset mismatch");
static_assert(offsetof(utility_diff_stats_t, identical) == 48U, "utility_diff_stats_t.identical LP64 offset mismatch");
static_assert(sizeof(utility_patch_opts_t) == 40U, "utility_patch_opts_t LP64 ABI size mismatch");
static_assert(offsetof(utility_patch_opts_t, max_fuzz) == 8U, "utility_patch_opts_t.max_fuzz LP64 offset mismatch");
static_assert(offsetof(utility_patch_opts_t, flags) == 32U, "utility_patch_opts_t.flags LP64 offset mismatch");
static_assert(sizeof(utility_patch_result_t) == 56U, "utility_patch_result_t LP64 ABI size mismatch");
static_assert(offsetof(utility_patch_result_t, hunks_total) == 16U, "utility_patch_result_t.hunks_total LP64 offset mismatch");
static_assert(offsetof(utility_patch_result_t, hunks_rejected) == 32U, "utility_patch_result_t.hunks_rejected LP64 offset mismatch");
static_assert(offsetof(utility_patch_result_t, file_action) == 48U, "utility_patch_result_t.file_action LP64 offset mismatch");
static_assert(sizeof(ccc_ir_inst_t) == 64U, "ccc_ir_inst_t LP64 ABI size mismatch");
static_assert(offsetof(ccc_ir_inst_t, imm_i64) == 32U, "ccc_ir_inst_t.imm_i64 LP64 offset mismatch");
static_assert(offsetof(ccc_ir_inst_t, sym_name) == 48U, "ccc_ir_inst_t.sym_name LP64 offset mismatch");
static_assert(sizeof(utility_bridge_slot_t) == 48U, "utility_bridge_slot_t LP64 ABI size mismatch");
static_assert(offsetof(utility_bridge_slot_t, opaque_tag) == 8U, "utility_bridge_slot_t.opaque_tag LP64 offset mismatch");
static_assert(offsetof(utility_bridge_slot_t, slice) == 24U, "utility_bridge_slot_t.slice LP64 offset mismatch");
#endif

/* RAII File Descriptor Guard */
class OmniFdGuard {
public:
    explicit OmniFdGuard(int fd = -1) noexcept : fd_(fd) {}
    ~OmniFdGuard() noexcept {
        if (fd_ >= 0) {
            (void)::close(fd_);
            fd_ = -1;
        }
    }
    OmniFdGuard(const OmniFdGuard &) = delete;
    OmniFdGuard &operator=(const OmniFdGuard &) = delete;

    int get() const noexcept { return fd_; }
    int release() noexcept {
        int out = fd_;
        fd_ = -1;
        return out;
    }

private:
    int fd_;
};

/* RAII Secret Buffer Zeroize Guard (delegates to Layer 0 utility_sec_zeroize) */
class OmniZeroizeGuard {
public:
    OmniZeroizeGuard(void *ptr, std::size_t len) noexcept : ptr_(ptr), len_(len) {}
    ~OmniZeroizeGuard() noexcept {
        if (ptr_ && len_ > 0U) {
            utility_sec_zeroize(ptr_, len_);
        }
    }
    OmniZeroizeGuard(const OmniZeroizeGuard &) = delete;
    OmniZeroizeGuard &operator=(const OmniZeroizeGuard &) = delete;

private:
    void *ptr_;
    std::size_t len_;
};

/* RAII Staging Directory Guard (auto-removes on scope exit unless committed) */
class OmniTempDirGuard {
public:
    explicit OmniTempDirGuard(std::string path) noexcept
        : path_(std::move(path)), committed_(false) {}
    ~OmniTempDirGuard() noexcept {
        if (!committed_ && !path_.empty()) {
            (void)::rmdir(path_.c_str());
        }
    }
    OmniTempDirGuard(const OmniTempDirGuard &) = delete;
    OmniTempDirGuard &operator=(const OmniTempDirGuard &) = delete;

    void commit() noexcept { committed_ = true; }
    const std::string &path() const noexcept { return path_; }

private:
    std::string path_;
    bool committed_;
};

/* noexcept C++20 FFI bridge onto hardened Layer 0 tri-distro version comparator */
inline utility_error_t vercmp_ex(
    utility_distro_id_t distro,
    const char *v1,
    const char *v2,
    int &out_cmp
) noexcept {
    int cmp = 0;
    utility_error_t rc = utility_tri_vercmp_ex(distro, v1, v2, &cmp);
    out_cmp = cmp;
    return rc;
}

/* noexcept C++20 FFI bridge checking Layer 0 config fault latch */
inline bool cfg_is_faulted(const utility_tri_cfg_t *cfg) noexcept {
    return utility_tri_cfg_is_faulted(cfg) != 0;
}

/* noexcept C++20 FFI bridges onto Layer 0 utility_psychic ("doctor") engine */
inline int psychic_scan(
    const utility_psychic_opts_t &opts,
    utility_psychic_report_t &out_report
) noexcept {
    return utility_psychic_scan(&opts, &out_report);
}

inline int psychic_repair(
    const utility_psychic_opts_t &opts,
    utility_psychic_report_t &out_report
) noexcept {
    return utility_psychic_repair(&opts, &out_report);
}

} /* namespace guard */
} /* namespace omnivault */

extern "C" {
#endif

typedef utility_error_t (*omni_ffi_callback_fn)(void *ctx);

/* noexcept FFI gate translating any C++ exception into utility_error_t */
utility_error_t omni_guard_ffi_invoke(omni_ffi_callback_fn fn, void *ctx)
#ifdef __cplusplus
    noexcept
#endif
;

utility_error_t omni_guard_verify_abi(void)
#ifdef __cplusplus
    noexcept
#endif
;

#ifdef __cplusplus
}
#endif

#endif /* OMNI_GUARD_H */
