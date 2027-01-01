/******************************************************************************
- Filename:    utility_ccc_elf64_writer.c
- Author:      <michkochris@gmail.com>
- Date:        2027-01-01
- Description: Layer 0 Clean-Room x86_64 Relocatable ELF64 (`.o`) Emitter.
               - Strict little-endian serialization (no host struct padding UB)
               - `.rela.data` with R_X86_64_64 for PIE/musl-safe pointers
               - Empty SHT_PROGBITS `.note.GNU-stack` (sh_flags=0, NX stack)
               - STB_LOCAL symbols strictly sorted before STB_GLOBAL symbols
               Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_ccc_elf64_writer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ============================================================================
 * Buffer & Little-Endian Serialization Helpers
 * ============================================================================ */

static utility_error_t elf_buf_reserve(ccc_elf_buf_t *b, size_t need) {
    size_t nc;
    unsigned char *nd;
    if (need <= b->cap) return UTILITY_SUCCESS;
    nc = (b->cap == 0U) ? 256U : b->cap;
    while (nc < need) nc *= 2U;
    nd = (unsigned char *)realloc(b->data, nc);
    if (!nd) return UTILITY_ERROR_MEMORY_ALLOCATION;
    b->data = nd;
    b->cap = nc;
    return UTILITY_SUCCESS;
}

utility_error_t ccc_elf64_buf_append(ccc_elf_buf_t *b, const void *src, size_t n) {
    utility_error_t rc;
    if (!b) return UTILITY_ERROR_INVALID_INPUT;
    if (n == 0U) return UTILITY_SUCCESS;
    rc = elf_buf_reserve(b, b->len + n);
    if (rc != UTILITY_SUCCESS) return rc;
    if (src) {
        memcpy(b->data + b->len, src, n);
    } else {
        memset(b->data + b->len, 0, n);
    }
    b->len += n;
    return UTILITY_SUCCESS;
}

utility_error_t ccc_elf64_buf_append_u8(ccc_elf_buf_t *b, unsigned char v) {
    return ccc_elf64_buf_append(b, &v, 1U);
}

static utility_error_t elf_put_u16(ccc_elf_buf_t *b, utility_u16_t v) {
    unsigned char le[2];
    le[0] = (unsigned char)(v & 0xFFU);
    le[1] = (unsigned char)((v >> 8) & 0xFFU);
    return ccc_elf64_buf_append(b, le, 2U);
}

utility_error_t ccc_elf64_buf_append_u32(ccc_elf_buf_t *b, utility_u32_t v) {
    unsigned char le[4];
    le[0] = (unsigned char)(v & 0xFFU);
    le[1] = (unsigned char)((v >> 8) & 0xFFU);
    le[2] = (unsigned char)((v >> 16) & 0xFFU);
    le[3] = (unsigned char)((v >> 24) & 0xFFU);
    return ccc_elf64_buf_append(b, le, 4U);
}

utility_error_t ccc_elf64_buf_append_u64(ccc_elf_buf_t *b, utility_u64_t v) {
    unsigned char le[8];
    le[0] = (unsigned char)(v & 0xFFUL);
    le[1] = (unsigned char)((v >> 8) & 0xFFUL);
    le[2] = (unsigned char)((v >> 16) & 0xFFUL);
    le[3] = (unsigned char)((v >> 24) & 0xFFUL);
    le[4] = (unsigned char)((v >> 32) & 0xFFUL);
    le[5] = (unsigned char)((v >> 40) & 0xFFUL);
    le[6] = (unsigned char)((v >> 48) & 0xFFUL);
    le[7] = (unsigned char)((v >> 56) & 0xFFUL);
    return ccc_elf64_buf_append(b, le, 8U);
}

utility_error_t ccc_elf64_buf_align(ccc_elf_buf_t *b, size_t align, unsigned char fill) {
    size_t rem, pad, i;
    if (!b || align <= 1U) return UTILITY_SUCCESS;
    rem = b->len % align;
    if (rem == 0U) return UTILITY_SUCCESS;
    pad = align - rem;
    for (i = 0U; i < pad; i++) {
        utility_error_t rc = ccc_elf64_buf_append_u8(b, fill);
        if (rc != UTILITY_SUCCESS) return rc;
    }
    return UTILITY_SUCCESS;
}

/* ============================================================================
 * Lifecycle, Symbols & Relocations
 * ============================================================================ */

void ccc_elf64_init(ccc_elf64_obj_t *obj) {
    if (!obj) return;
    memset(obj, 0, sizeof(*obj));
}

void ccc_elf64_destroy(ccc_elf64_obj_t *obj) {
    if (!obj) return;
    free(obj->text.data);
    free(obj->rodata.data);
    free(obj->data.data);
    free(obj->syms);
    free(obj->rela_text);
    free(obj->rela_data);
    memset(obj, 0, sizeof(*obj));
}

utility_u32_t ccc_elf64_find_or_add_sym(ccc_elf64_obj_t *obj, const char *name) {
    size_t i;
    ccc_elf_sym_t *s;
    if (!obj || !name) return 0U;
    for (i = 0U; i < obj->sym_count; i++) {
        if (strcmp(obj->syms[i].name, name) == 0) {
            return (utility_u32_t)i;
        }
    }
    if (obj->sym_count >= obj->sym_cap) {
        size_t nc = (obj->sym_cap == 0U) ? 32U : (obj->sym_cap * 2U);
        ccc_elf_sym_t *ns = (ccc_elf_sym_t *)realloc(obj->syms, nc * sizeof(ccc_elf_sym_t));
        if (!ns) return 0U;
        obj->syms = ns;
        obj->sym_cap = nc;
    }
    s = &obj->syms[obj->sym_count];
    memset(s, 0, sizeof(*s));
    utility_defensive_secure_strcpy(s->name, sizeof(s->name), name);
    s->sec_idx = CCC_ELF_SEC_UNDEF;
    s->bind = CCC_STB_GLOBAL;
    s->type = CCC_STT_NOTYPE;
    return (utility_u32_t)(obj->sym_count++);
}

utility_u32_t ccc_elf64_define_sym(ccc_elf64_obj_t *obj, const char *name,
                                   utility_u32_t sec_idx, utility_u32_t bind,
                                   utility_u32_t type, utility_u64_t value,
                                   utility_u64_t size) {
    utility_u32_t idx = ccc_elf64_find_or_add_sym(obj, name);
    if (idx < obj->sym_count) {
        ccc_elf_sym_t *s = &obj->syms[idx];
        s->sec_idx = sec_idx;
        s->bind = bind;
        s->type = type;
        s->value = value;
        s->size = size;
    }
    return idx;
}

utility_error_t ccc_elf64_add_rela_text(ccc_elf64_obj_t *obj, utility_u64_t offset,
                                        const char *sym_name, utility_u32_t rel_type,
                                        utility_i64_t addend) {
    ccc_elf_reloc_t *r;
    utility_u32_t sh;
    if (!obj || !sym_name) return UTILITY_ERROR_INVALID_INPUT;
    sh = ccc_elf64_find_or_add_sym(obj, sym_name);
    if (obj->rela_text_count >= obj->rela_text_cap) {
        size_t nc = (obj->rela_text_cap == 0U) ? 32U : (obj->rela_text_cap * 2U);
        ccc_elf_reloc_t *nr = (ccc_elf_reloc_t *)realloc(obj->rela_text, nc * sizeof(ccc_elf_reloc_t));
        if (!nr) return UTILITY_ERROR_MEMORY_ALLOCATION;
        obj->rela_text = nr;
        obj->rela_text_cap = nc;
    }
    r = &obj->rela_text[obj->rela_text_count++];
    r->offset = offset;
    r->sym_handle = sh;
    r->rel_type = rel_type;
    r->addend = addend;
    return UTILITY_SUCCESS;
}

utility_error_t ccc_elf64_add_rela_data(ccc_elf64_obj_t *obj, utility_u64_t offset,
                                        const char *sym_name, utility_u32_t rel_type,
                                        utility_i64_t addend) {
    ccc_elf_reloc_t *r;
    utility_u32_t sh;
    if (!obj || !sym_name) return UTILITY_ERROR_INVALID_INPUT;
    sh = ccc_elf64_find_or_add_sym(obj, sym_name);
    if (obj->rela_data_count >= obj->rela_data_cap) {
        size_t nc = (obj->rela_data_cap == 0U) ? 32U : (obj->rela_data_cap * 2U);
        ccc_elf_reloc_t *nr = (ccc_elf_reloc_t *)realloc(obj->rela_data, nc * sizeof(ccc_elf_reloc_t));
        if (!nr) return UTILITY_ERROR_MEMORY_ALLOCATION;
        obj->rela_data = nr;
        obj->rela_data_cap = nc;
    }
    r = &obj->rela_data[obj->rela_data_count++];
    r->offset = offset;
    r->sym_handle = sh;
    r->rel_type = rel_type;
    r->addend = addend;
    return UTILITY_SUCCESS;
}

/* ============================================================================
 * ELF64 Binary Serializer
 * ============================================================================ */

static utility_u32_t elf_strtab_add(ccc_elf_buf_t *st, const char *s) {
    utility_u32_t off = (utility_u32_t)st->len;
    size_t n = strlen(s);
    (void)ccc_elf64_buf_append(st, s, n + 1U);
    return off;
}

static void elf_emit_sym_entry(ccc_elf_buf_t *buf, utility_u32_t name_off,
                               unsigned char info, unsigned char other,
                               utility_u16_t shndx, utility_u64_t val, utility_u64_t sz) {
    (void)ccc_elf64_buf_append_u32(buf, name_off);
    (void)ccc_elf64_buf_append_u8(buf, info);
    (void)ccc_elf64_buf_append_u8(buf, other);
    (void)elf_put_u16(buf, shndx);
    (void)ccc_elf64_buf_append_u64(buf, val);
    (void)ccc_elf64_buf_append_u64(buf, sz);
}

static void elf_emit_shdr(ccc_elf_buf_t *buf, utility_u32_t name_off,
                          utility_u32_t type, utility_u64_t flags,
                          utility_u64_t offset, utility_u64_t size,
                          utility_u32_t link, utility_u32_t info,
                          utility_u64_t align, utility_u64_t entsize) {
    (void)ccc_elf64_buf_append_u32(buf, name_off);
    (void)ccc_elf64_buf_append_u32(buf, type);
    (void)ccc_elf64_buf_append_u64(buf, flags);
    (void)ccc_elf64_buf_append_u64(buf, 0UL); /* sh_addr */
    (void)ccc_elf64_buf_append_u64(buf, offset);
    (void)ccc_elf64_buf_append_u64(buf, size);
    (void)ccc_elf64_buf_append_u32(buf, link);
    (void)ccc_elf64_buf_append_u32(buf, info);
    (void)ccc_elf64_buf_append_u64(buf, align);
    (void)ccc_elf64_buf_append_u64(buf, entsize);
}

utility_error_t ccc_elf64_write_file(ccc_elf64_obj_t *obj, const char *path) {
    ccc_elf_buf_t out, shstrtab, strtab, symtab, rela_text_buf, rela_data_buf;
    utility_u32_t sh_names[CCC_ELF_SEC_COUNT];
    utility_u64_t sec_offs[CCC_ELF_SEC_COUNT];
    utility_u64_t shoff;
    utility_u32_t sym_idx = 0U;
    utility_u32_t first_global;
    size_t i;
    FILE *fp;
    static const unsigned char ident[16] = {
        0x7FU, 'E', 'L', 'F',
        2U,    /* ELFCLASS64 */
        1U,    /* ELFDATA2LSB */
        1U,    /* EV_CURRENT */
        0U,    /* ELFOSABI_NONE */
        0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U
    };

    if (!obj || !path) return UTILITY_ERROR_INVALID_INPUT;

    memset(&out, 0, sizeof(out));
    memset(&shstrtab, 0, sizeof(shstrtab));
    memset(&strtab, 0, sizeof(strtab));
    memset(&symtab, 0, sizeof(symtab));
    memset(&rela_text_buf, 0, sizeof(rela_text_buf));
    memset(&rela_data_buf, 0, sizeof(rela_data_buf));
    memset(sec_offs, 0, sizeof(sec_offs));

    /* Build .shstrtab */
    (void)ccc_elf64_buf_append_u8(&shstrtab, 0U);
    sh_names[CCC_ELF_SEC_UNDEF]     = 0U;
    sh_names[CCC_ELF_SEC_TEXT]      = elf_strtab_add(&shstrtab, ".text");
    sh_names[CCC_ELF_SEC_RODATA]    = elf_strtab_add(&shstrtab, ".rodata");
    sh_names[CCC_ELF_SEC_DATA]      = elf_strtab_add(&shstrtab, ".data");
    sh_names[CCC_ELF_SEC_BSS]       = elf_strtab_add(&shstrtab, ".bss");
    sh_names[CCC_ELF_SEC_RELA_TEXT] = elf_strtab_add(&shstrtab, ".rela.text");
    sh_names[CCC_ELF_SEC_RELA_DATA] = elf_strtab_add(&shstrtab, ".rela.data");
    sh_names[CCC_ELF_SEC_SYMTAB]    = elf_strtab_add(&shstrtab, ".symtab");
    sh_names[CCC_ELF_SEC_STRTAB]    = elf_strtab_add(&shstrtab, ".strtab");
    sh_names[CCC_ELF_SEC_SHSTRTAB]  = elf_strtab_add(&shstrtab, ".shstrtab");
    sh_names[CCC_ELF_SEC_GNU_STACK] = elf_strtab_add(&shstrtab, ".note.GNU-stack");

    /* Build .strtab + .symtab (NULL sym, section syms, STB_LOCAL syms, then STB_GLOBAL syms) */
    (void)ccc_elf64_buf_append_u8(&strtab, 0U);
    elf_emit_sym_entry(&symtab, 0U, 0U, 0U, 0U, 0UL, 0UL); /* sym 0 = STN_UNDEF */
    sym_idx = 1U;

    /* Emit STB_LOCAL symbols first */
    for (i = 0U; i < obj->sym_count; i++) {
        if (obj->syms[i].bind == CCC_STB_LOCAL) {
            utility_u32_t noff = elf_strtab_add(&strtab, obj->syms[i].name);
            unsigned char info = (unsigned char)((CCC_STB_LOCAL << 4) | (obj->syms[i].type & 0x0FU));
            obj->syms[i].final_idx = sym_idx++;
            elf_emit_sym_entry(&symtab, noff, info, 0U, (utility_u16_t)obj->syms[i].sec_idx,
                               obj->syms[i].value, obj->syms[i].size);
        }
    }
    first_global = sym_idx;

    /* Emit STB_GLOBAL symbols second */
    for (i = 0U; i < obj->sym_count; i++) {
        if (obj->syms[i].bind != CCC_STB_LOCAL) {
            utility_u32_t noff = elf_strtab_add(&strtab, obj->syms[i].name);
            unsigned char info = (unsigned char)((CCC_STB_GLOBAL << 4) | (obj->syms[i].type & 0x0FU));
            obj->syms[i].final_idx = sym_idx++;
            elf_emit_sym_entry(&symtab, noff, info, 0U, (utility_u16_t)obj->syms[i].sec_idx,
                               obj->syms[i].value, obj->syms[i].size);
        }
    }

    /* Build .rela.text */
    for (i = 0U; i < obj->rela_text_count; i++) {
        const ccc_elf_reloc_t *r = &obj->rela_text[i];
        utility_u32_t fidx = (r->sym_handle < obj->sym_count) ? obj->syms[r->sym_handle].final_idx : 0U;
        utility_u64_t r_info = (((utility_u64_t)fidx) << 32) | ((utility_u64_t)r->rel_type);
        (void)ccc_elf64_buf_append_u64(&rela_text_buf, r->offset);
        (void)ccc_elf64_buf_append_u64(&rela_text_buf, r_info);
        (void)ccc_elf64_buf_append_u64(&rela_text_buf, (utility_u64_t)r->addend);
    }

    /* Build .rela.data */
    for (i = 0U; i < obj->rela_data_count; i++) {
        const ccc_elf_reloc_t *r = &obj->rela_data[i];
        utility_u32_t fidx = (r->sym_handle < obj->sym_count) ? obj->syms[r->sym_handle].final_idx : 0U;
        utility_u64_t r_info = (((utility_u64_t)fidx) << 32) | ((utility_u64_t)r->rel_type);
        (void)ccc_elf64_buf_append_u64(&rela_data_buf, r->offset);
        (void)ccc_elf64_buf_append_u64(&rela_data_buf, r_info);
        (void)ccc_elf64_buf_append_u64(&rela_data_buf, (utility_u64_t)r->addend);
    }

    /* Reserve 64-byte Elf64_Ehdr at offset 0 (patched once shoff is known) */
    (void)ccc_elf64_buf_append(&out, NULL, 64U);

    /* .text */
    (void)ccc_elf64_buf_align(&out, 16U, 0U);
    sec_offs[CCC_ELF_SEC_TEXT] = (utility_u64_t)out.len;
    (void)ccc_elf64_buf_append(&out, obj->text.data, obj->text.len);

    /* .rodata */
    (void)ccc_elf64_buf_align(&out, 8U, 0U);
    sec_offs[CCC_ELF_SEC_RODATA] = (utility_u64_t)out.len;
    (void)ccc_elf64_buf_append(&out, obj->rodata.data, obj->rodata.len);

    /* .data */
    (void)ccc_elf64_buf_align(&out, 8U, 0U);
    sec_offs[CCC_ELF_SEC_DATA] = (utility_u64_t)out.len;
    (void)ccc_elf64_buf_append(&out, obj->data.data, obj->data.len);

    /* .bss (SHT_NOBITS — takes 0 bytes in file) */
    (void)ccc_elf64_buf_align(&out, 8U, 0U);
    sec_offs[CCC_ELF_SEC_BSS] = (utility_u64_t)out.len;

    /* .rela.text */
    (void)ccc_elf64_buf_align(&out, 8U, 0U);
    sec_offs[CCC_ELF_SEC_RELA_TEXT] = (utility_u64_t)out.len;
    (void)ccc_elf64_buf_append(&out, rela_text_buf.data, rela_text_buf.len);

    /* .rela.data */
    (void)ccc_elf64_buf_align(&out, 8U, 0U);
    sec_offs[CCC_ELF_SEC_RELA_DATA] = (utility_u64_t)out.len;
    (void)ccc_elf64_buf_append(&out, rela_data_buf.data, rela_data_buf.len);

    /* .symtab */
    (void)ccc_elf64_buf_align(&out, 8U, 0U);
    sec_offs[CCC_ELF_SEC_SYMTAB] = (utility_u64_t)out.len;
    (void)ccc_elf64_buf_append(&out, symtab.data, symtab.len);

    /* .strtab */
    sec_offs[CCC_ELF_SEC_STRTAB] = (utility_u64_t)out.len;
    (void)ccc_elf64_buf_append(&out, strtab.data, strtab.len);

    /* .shstrtab */
    sec_offs[CCC_ELF_SEC_SHSTRTAB] = (utility_u64_t)out.len;
    (void)ccc_elf64_buf_append(&out, shstrtab.data, shstrtab.len);

    /* .note.GNU-stack (0 bytes, sh_flags=0 -> strict NX stack) */
    sec_offs[CCC_ELF_SEC_GNU_STACK] = (utility_u64_t)out.len;

    /* Section Header Table */
    (void)ccc_elf64_buf_align(&out, 8U, 0U);
    shoff = (utility_u64_t)out.len;

    /* [0] NULL */
    elf_emit_shdr(&out, 0U, 0U, 0UL, 0UL, 0UL, 0U, 0U, 0UL, 0UL);
    /* [1] .text: SHT_PROGBITS (1), SHF_ALLOC|SHF_EXECINSTR (6) */
    elf_emit_shdr(&out, sh_names[CCC_ELF_SEC_TEXT], 1U, 6UL,
                  sec_offs[CCC_ELF_SEC_TEXT], (utility_u64_t)obj->text.len, 0U, 0U, 16UL, 0UL);
    /* [2] .rodata: SHT_PROGBITS (1), SHF_ALLOC (2) */
    elf_emit_shdr(&out, sh_names[CCC_ELF_SEC_RODATA], 1U, 2UL,
                  sec_offs[CCC_ELF_SEC_RODATA], (utility_u64_t)obj->rodata.len, 0U, 0U, 8UL, 0UL);
    /* [3] .data: SHT_PROGBITS (1), SHF_WRITE|SHF_ALLOC (3) */
    elf_emit_shdr(&out, sh_names[CCC_ELF_SEC_DATA], 1U, 3UL,
                  sec_offs[CCC_ELF_SEC_DATA], (utility_u64_t)obj->data.len, 0U, 0U, 8UL, 0UL);
    /* [4] .bss: SHT_NOBITS (8), SHF_WRITE|SHF_ALLOC (3) */
    elf_emit_shdr(&out, sh_names[CCC_ELF_SEC_BSS], 8U, 3UL,
                  sec_offs[CCC_ELF_SEC_BSS], (utility_u64_t)obj->bss_size, 0U, 0U, 8UL, 0UL);
    /* [5] .rela.text: SHT_RELA (4), SHF_INFO_LINK (0x40) */
    elf_emit_shdr(&out, sh_names[CCC_ELF_SEC_RELA_TEXT], 4U, 0x40UL,
                  sec_offs[CCC_ELF_SEC_RELA_TEXT], (utility_u64_t)rela_text_buf.len,
                  CCC_ELF_SEC_SYMTAB, CCC_ELF_SEC_TEXT, 8UL, 24UL);
    /* [6] .rela.data: SHT_RELA (4), SHF_INFO_LINK (0x40) */
    elf_emit_shdr(&out, sh_names[CCC_ELF_SEC_RELA_DATA], 4U, 0x40UL,
                  sec_offs[CCC_ELF_SEC_RELA_DATA], (utility_u64_t)rela_data_buf.len,
                  CCC_ELF_SEC_SYMTAB, CCC_ELF_SEC_DATA, 8UL, 24UL);
    /* [7] .symtab: SHT_SYMTAB (2) */
    elf_emit_shdr(&out, sh_names[CCC_ELF_SEC_SYMTAB], 2U, 0UL,
                  sec_offs[CCC_ELF_SEC_SYMTAB], (utility_u64_t)symtab.len,
                  CCC_ELF_SEC_STRTAB, first_global, 8UL, 24UL);
    /* [8] .strtab: SHT_STRTAB (3) */
    elf_emit_shdr(&out, sh_names[CCC_ELF_SEC_STRTAB], 3U, 0UL,
                  sec_offs[CCC_ELF_SEC_STRTAB], (utility_u64_t)strtab.len, 0U, 0U, 1UL, 0UL);
    /* [9] .shstrtab: SHT_STRTAB (3) */
    elf_emit_shdr(&out, sh_names[CCC_ELF_SEC_SHSTRTAB], 3U, 0UL,
                  sec_offs[CCC_ELF_SEC_SHSTRTAB], (utility_u64_t)shstrtab.len, 0U, 0U, 1UL, 0UL);
    /* [10] .note.GNU-stack: SHT_PROGBITS (1), sh_flags=0 (NX stack!) */
    elf_emit_shdr(&out, sh_names[CCC_ELF_SEC_GNU_STACK], 1U, 0UL,
                  sec_offs[CCC_ELF_SEC_GNU_STACK], 0UL, 0U, 0U, 1UL, 0UL);

    /* Patch 64-byte Elf64_Ehdr at offset 0 */
    {
        ccc_elf_buf_t ehdr;
        memset(&ehdr, 0, sizeof(ehdr));
        (void)ccc_elf64_buf_append(&ehdr, ident, 16U);
        (void)elf_put_u16(&ehdr, 1U);                   /* e_type = ET_REL */
        (void)elf_put_u16(&ehdr, 62U);                  /* e_machine = EM_X86_64 */
        (void)ccc_elf64_buf_append_u32(&ehdr, 1U);      /* e_version = EV_CURRENT */
        (void)ccc_elf64_buf_append_u64(&ehdr, 0UL);     /* e_entry */
        (void)ccc_elf64_buf_append_u64(&ehdr, 0UL);     /* e_phoff */
        (void)ccc_elf64_buf_append_u64(&ehdr, shoff);   /* e_shoff */
        (void)ccc_elf64_buf_append_u32(&ehdr, 0U);      /* e_flags */
        (void)elf_put_u16(&ehdr, 64U);                  /* e_ehsize */
        (void)elf_put_u16(&ehdr, 0U);                   /* e_phentsize */
        (void)elf_put_u16(&ehdr, 0U);                   /* e_phnum */
        (void)elf_put_u16(&ehdr, 64U);                  /* e_shentsize */
        (void)elf_put_u16(&ehdr, CCC_ELF_SEC_COUNT);    /* e_shnum */
        (void)elf_put_u16(&ehdr, CCC_ELF_SEC_SHSTRTAB); /* e_shstrndx */
        memcpy(out.data, ehdr.data, 64U);
        free(ehdr.data);
    }

    fp = fopen(path, "wb");
    if (!fp) {
        free(out.data); free(shstrtab.data); free(strtab.data);
        free(symtab.data); free(rela_text_buf.data); free(rela_data_buf.data);
        return UTILITY_ERROR;
    }
    if (out.len > 0U && fwrite(out.data, 1U, out.len, fp) != out.len) {
        fclose(fp);
        free(out.data); free(shstrtab.data); free(strtab.data);
        free(symtab.data); free(rela_text_buf.data); free(rela_data_buf.data);
        return UTILITY_ERROR;
    }
    fclose(fp);

    free(out.data);
    free(shstrtab.data);
    free(strtab.data);
    free(symtab.data);
    free(rela_text_buf.data);
    free(rela_data_buf.data);
    return UTILITY_SUCCESS;
}
