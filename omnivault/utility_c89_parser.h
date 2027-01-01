/******************************************************************************
- Filename:    utility_c89_parser.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Clean-Room ANSI C89 Frontend Parser, Scoped Typedef
               Resolver, Arena AST Builder, Semantic Validator, Constant
               Folder, Declaration Harvester (for ccc_xs), and ccc_c CLI.
               Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_C89_PARSER_H
#define ARCH_UTILS_UTILITY_C89_PARSER_H

#include "utility_c89_tokens.h"
#include "utility_c89_types.h"
#include "utility_symbol_table.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Symbol kinds stored in utility_symtab_t.kind */
#define C89_SYM_VAR     ((utility_u16_t)1U)
#define C89_SYM_FUNC    ((utility_u16_t)2U)
#define C89_SYM_TYPEDEF ((utility_u16_t)3U)
#define C89_SYM_ENUMVAL ((utility_u16_t)4U)
#define C89_SYM_TAG     ((utility_u16_t)5U)
#define C89_SYM_LABEL   ((utility_u16_t)6U)

/* Storage classes */
typedef enum {
    C89_SC_NONE = 0,
    C89_SC_TYPEDEF,
    C89_SC_EXTERN,
    C89_SC_STATIC,
    C89_SC_AUTO,
    C89_SC_REGISTER
} ccc_c89_sc_t;

typedef enum {
    C89_AST_TU = 0,
    C89_AST_DECL,
    C89_AST_FUNC_DEF,
    C89_AST_BLOCK,
    C89_AST_IF,
    C89_AST_WHILE,
    C89_AST_DO_WHILE,
    C89_AST_FOR,
    C89_AST_SWITCH,
    C89_AST_CASE,
    C89_AST_DEFAULT,
    C89_AST_BREAK,
    C89_AST_CONTINUE,
    C89_AST_RETURN,
    C89_AST_GOTO,
    C89_AST_LABEL,
    C89_AST_EXPR_STMT,
    C89_AST_EMPTY_STMT,
    C89_AST_INT_LIT,
    C89_AST_FLOAT_LIT,
    C89_AST_STR_LIT,
    C89_AST_IDENT,
    C89_AST_UNARY,
    C89_AST_BINARY,
    C89_AST_TERNARY,
    C89_AST_CAST,
    C89_AST_SIZEOF,
    C89_AST_CALL,
    C89_AST_MEMBER,
    C89_AST_INDEX,
    C89_AST_INIT_LIST
} ccc_c89_ast_kind_t;

typedef struct ccc_c89_ast_s ccc_c89_ast_t;

struct ccc_c89_ast_s {
    ccc_c89_ast_kind_t kind;
    utility_sym_id_t   name_id;
    utility_slice_t    op;
    utility_u32_t      line;
    utility_u32_t      col;
    ccc_c89_sc_t       sc;
    ccc_c89_type_t    *type;       /* Resolved canonical C89 type */
    int                is_lvalue;
    int                is_ice;     /* 1 if folded integer constant expression */
    utility_i64_t      ice_i64;
    utility_u64_t      ice_u64;
    int                ice_unsigned;
    double             fval;
    ccc_c89_ast_t     *a;
    ccc_c89_ast_t     *b;
    ccc_c89_ast_t     *c;
    ccc_c89_ast_t     *d;
    ccc_c89_ast_t     *next;       /* Sibling chain (statements, args, decls) */
};

typedef struct {
    ccc_c89_ast_t *root;
    size_t         decl_count;
    size_t         func_count;
} ccc_c89_tu_t;

typedef struct {
    utility_sym_id_t label_id;
    utility_u32_t    line;
    utility_u32_t    col;
    int              defined;
    int              referenced;
} ccc_c89_label_rec_t;

typedef struct {
    utility_i64_t *values;
    size_t         count;
    size_t         cap;
    int            has_default;
} ccc_c89_switch_ctx_t;

typedef struct {
    utility_arena_t     *arena;
    utility_intern_t    *intern;
    utility_diag_bag_t  *diag;
    utility_symtab_t     symtab;
    ccc_c89_kw_table_t   kw;
    ccc_c89_tokvec_t     toks;
    size_t               pos;
    int                  loop_depth;
    int                  switch_depth;
    ccc_c89_switch_ctx_t switch_stack[32];
    ccc_c89_label_rec_t  labels[128];
    size_t               label_count;
    ccc_c89_type_t      *cur_func_ret;
    int                  header_tolerant; /* Non-zero when harvesting .xs preambles */
    int                  had_error;
    utility_u32_t        expr_depth;
} ccc_c89_ctx_t;

/* Lifecycle (borrows arena/intern/diag from caller, e.g. ccc_pp_ctx_t) */
utility_error_t ccc_c89_init(
    ccc_c89_ctx_t *ctx,
    utility_arena_t *arena,
    utility_intern_t *intern,
    utility_diag_bag_t *diag
);
void ccc_c89_destroy(ccc_c89_ctx_t *ctx);

/* Parse a Phase 4 pp-token stream into a validated, typed arena AST */
utility_error_t ccc_c89_parse_pp_stream(
    ccc_c89_ctx_t *ctx,
    const ccc_pp_tok_t *pp_toks,
    size_t pp_count,
    ccc_c89_tu_t *out_tu
);

/* Harvest declarations/typedefs/structs/enums into ctx->symtab (used by ccc_xs) */
utility_error_t ccc_c89_harvest_decls(
    ccc_c89_ctx_t *ctx,
    const ccc_pp_tok_t *pp_toks,
    size_t pp_count
);

/*
 * Parse a single C89 declaration/signature (e.g. from an `.xs` Mode B signature)
 * using the active `ctx->symtab` (populated by preamble harvesting).
 */
utility_error_t ccc_c89_parse_single_decl_from_pp(
    ccc_c89_ctx_t *ctx,
    const ccc_pp_tok_t *pp_toks,
    size_t pp_count,
    utility_sym_id_t *out_name_id,
    ccc_c89_type_t **out_type
);

/* Query active scoped typedef or tag in ctx->symtab */
int ccc_c89_is_typedef_name(const ccc_c89_ctx_t *ctx, utility_sym_id_t sym_id);
const ccc_c89_type_t *ccc_c89_lookup_type_by_name(const ccc_c89_ctx_t *ctx, const char *name);
const ccc_c89_type_t *ccc_c89_lookup_tag_by_name(const ccc_c89_ctx_t *ctx, const char *tag_name);

/* Type queries */
size_t ccc_c89_type_sizeof(const ccc_c89_type_t *t);
size_t ccc_c89_type_alignof(const ccc_c89_type_t *t);

/* Diagnostics & inspection dumps */
void ccc_c89_dump_ast(const ccc_c89_ctx_t *ctx, const ccc_c89_tu_t *tu, FILE *out);

/* Standalone CLI entrypoint for `ccc_c` */
int ccc_c89_cmd_main(int argc, char **argv);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_C89_PARSER_H */
