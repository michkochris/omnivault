/******************************************************************************
- Filename:    utility_ccc_codegen_x64.h
- Author:      <michkochris@gmail.com>
- Date:        2027-01-01
- Description: Layer 0 Clean-Room SysV AMD64 LP64 Code Generator (`ccc_codegen`):
               - Lowers `ccc_ir_module_t` -> `ccc_elf64_obj_t` (x86_64 ELF64 `.o`)
               - Strict SysV AMD64 ABI: 6 int regs (rdi..r9), xmm0..xmm7 SSE2,
                 16-byte stack alignment before every call, stack spills,
                 `.rela.data` R_X86_64_64 for PIE-safe pointer descriptors,
                 and `.note.GNU-stack` NX stack section.
               - One-call C89 compiler driver: `ccc_c_compile_file_to_obj` &
                 `ccc_c_compile_mem_to_obj`.
               Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_CCC_CODEGEN_X64_H
#define ARCH_UTILS_UTILITY_CCC_CODEGEN_X64_H

#include "utility_ccc_ir.h"
#include "utility_ccc_elf64_writer.h"
#include "utility_preproc_engine.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Lower an IR module into an in-memory x86_64 ELF64 relocatable object */
utility_error_t ccc_codegen_x64_emit_module(
    const ccc_ir_module_t *mod,
    ccc_elf64_obj_t *out_obj
);

/* End-to-end clean-room C89 -> ELF64 `.o` compiler driver (memory input) */
utility_error_t ccc_c_compile_mem_to_obj(
    const char *src,
    size_t src_len,
    const char *logical_name,
    const char *const *inc_dirs,
    size_t inc_count,
    const char *const *sys_dirs,
    size_t sys_count,
    const char *out_obj_path,
    utility_diag_bag_t *opt_diag
);

/* End-to-end clean-room C89 -> ELF64 `.o` compiler driver (file input) */
utility_error_t ccc_c_compile_file_to_obj(
    const char *in_c_path,
    const char *const *inc_dirs,
    size_t inc_count,
    const char *const *sys_dirs,
    size_t sys_count,
    const char *out_obj_path,
    utility_diag_bag_t *opt_diag
);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_CCC_CODEGEN_X64_H */
