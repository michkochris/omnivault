/******************************************************************************
- Filename:    utility_ccc_elf64_writer.h
- Author:      <michkochris@gmail.com>
- Date:        2027-01-01
- Description: Layer 0 Clean-Room x86_64 Relocatable ELF64 (`.o`) Emitter:
               - Emits `.text`, `.rodata`, `.data`, `.bss`, `.rela.text`,
                 `.rela.data` (R_X86_64_64), `.symtab` (STB_LOCAL before
                 STB_GLOBAL), `.strtab`, `.shstrtab`, and empty SHT_PROGBITS
                 `.note.GNU-stack` (sh_flags=0, strict NX stack).
               - Zero external libraries (no libelf), pure ANSI C89.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_CCC_ELF64_WRITER_H
#define ARCH_UTILS_UTILITY_CCC_ELF64_WRITER_H

#include "utility_portable.h"
#include "utility_defensive.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ELF64 Section Indices */
#define CCC_ELF_SEC_UNDEF      0U
#define CCC_ELF_SEC_TEXT       1U
#define CCC_ELF_SEC_RODATA     2U
#define CCC_ELF_SEC_DATA       3U
#define CCC_ELF_SEC_BSS        4U
#define CCC_ELF_SEC_RELA_TEXT  5U
#define CCC_ELF_SEC_RELA_DATA  6U
#define CCC_ELF_SEC_SYMTAB     7U
#define CCC_ELF_SEC_STRTAB     8U
#define CCC_ELF_SEC_SHSTRTAB   9U
#define CCC_ELF_SEC_GNU_STACK  10U
#define CCC_ELF_SEC_COUNT      11U

/* x86_64 Relocation Types */
#define CCC_R_X86_64_64        ((utility_u32_t)1U)
#define CCC_R_X86_64_PC32      ((utility_u32_t)2U)
#define CCC_R_X86_64_PLT32     ((utility_u32_t)4U)

/* Symbol Binding & Type */
#define CCC_STB_LOCAL          0U
#define CCC_STB_GLOBAL         1U
#define CCC_STT_NOTYPE         0U
#define CCC_STT_OBJECT         1U
#define CCC_STT_FUNC           2U
#define CCC_STT_SECTION        3U

typedef struct {
    unsigned char *data;
    size_t         len;
    size_t         cap;
} ccc_elf_buf_t;

typedef struct {
    char          name[128];
    utility_u32_t sec_idx;   /* CCC_ELF_SEC_* or 0 (SHN_UNDEF) */
    utility_u32_t bind;      /* CCC_STB_LOCAL / CCC_STB_GLOBAL */
    utility_u32_t type;      /* CCC_STT_* */
    utility_u64_t value;     /* offset within section */
    utility_u64_t size;
    utility_u32_t final_idx; /* assigned during sorted write */
} ccc_elf_sym_t;

typedef struct {
    utility_u64_t offset;    /* byte offset in target section */
    utility_u32_t sym_handle;/* index into obj->syms[] before sorting */
    utility_u32_t rel_type;  /* CCC_R_X86_64_* */
    utility_i64_t addend;
} ccc_elf_reloc_t;

typedef struct {
    ccc_elf_buf_t    text;
    ccc_elf_buf_t    rodata;
    ccc_elf_buf_t    data;
    size_t           bss_size;
    ccc_elf_sym_t   *syms;
    size_t           sym_count;
    size_t           sym_cap;
    ccc_elf_reloc_t *rela_text;
    size_t           rela_text_count;
    size_t           rela_text_cap;
    ccc_elf_reloc_t *rela_data;
    size_t           rela_data_count;
    size_t           rela_data_cap;
} ccc_elf64_obj_t;

void            ccc_elf64_init(ccc_elf64_obj_t *obj);
void            ccc_elf64_destroy(ccc_elf64_obj_t *obj);

/* Buffer append & alignment helpers */
utility_error_t ccc_elf64_buf_append(ccc_elf_buf_t *b, const void *src, size_t n);
utility_error_t ccc_elf64_buf_append_u8(ccc_elf_buf_t *b, unsigned char v);
utility_error_t ccc_elf64_buf_append_u32(ccc_elf_buf_t *b, utility_u32_t v);
utility_error_t ccc_elf64_buf_append_u64(ccc_elf_buf_t *b, utility_u64_t v);
utility_error_t ccc_elf64_buf_align(ccc_elf_buf_t *b, size_t align, unsigned char fill);

/* Symbol & Relocation builders */
utility_u32_t   ccc_elf64_find_or_add_sym(ccc_elf64_obj_t *obj, const char *name);
utility_u32_t   ccc_elf64_define_sym(ccc_elf64_obj_t *obj, const char *name,
                                     utility_u32_t sec_idx, utility_u32_t bind,
                                     utility_u32_t type, utility_u64_t value,
                                     utility_u64_t size);
utility_error_t ccc_elf64_add_rela_text(ccc_elf64_obj_t *obj, utility_u64_t offset,
                                        const char *sym_name, utility_u32_t rel_type,
                                        utility_i64_t addend);
utility_error_t ccc_elf64_add_rela_data(ccc_elf64_obj_t *obj, utility_u64_t offset,
                                        const char *sym_name, utility_u32_t rel_type,
                                        utility_i64_t addend);

/* Serialize complete ELF64 relocatable object to disk */
utility_error_t ccc_elf64_write_file(ccc_elf64_obj_t *obj, const char *path);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_CCC_ELF64_WRITER_H */
