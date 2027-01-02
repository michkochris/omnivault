/******************************************************************************
- Filename:    compiler_frontend.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-30
- Description: CCC (Clean C89 Compiler Collection) Layer 0 Multi-Language
               Lexing, Parsing, Preprocessor-#if Evaluation & Arena AST Engine:
                 ccc_c       (Clean ANSI C89/C)
                 ccc_cc      (C++20 / C89 FFI Boundary Hygiene)
                 ccc_java    (Java AOT / GNU Java resurrection; alias: ccc_gcj)
                 ccc_fortran (Fortran 90/95/2008 scientific computing)
                 ccc_go      (Go packages, types, methods & funcs)
                 ccc_rust    (Rust mods, traits, impls, fns & extern "C" FFI)
                 ccc_zig     (Zig @import, structs, pub/export/extern fns)
                 ccc_ada     (Ada packages, procedures, functions & tasks)
                 ccc_cobol   (COBOL divisions, program-id & sections)
               Built directly atop arch-utils utility_lexer, utility_expr,
               utility_slice, and utility_arena (Pure ANSI C89, Zero External
               Libs, Zero Leaks).
- LICENSE:     GPLv3
 ******************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "compiler_frontend.h"
#include "compiler_ccc_xs.h"
#include "utility_slice.h"
#include "utility_arena.h"
#include "utility_lexer.h"
#include "utility_expression.h"
#include "utility_preproc_engine.h"
#include "utility_c89_parser.h"
#include "utility_ccc_ir.h"
#include "utility_ccc_codegen_x64.h"

/* --- Hard Safety Caps --- */
#define CCC_MAX_FILE_BYTES  ((size_t)(16U * 1024U * 1024U))
#define CCC_MAX_TOKENS      ((size_t)2000000U)
#define CCC_MAX_AST_NODES   ((size_t)65536U)

/* --- Unified AST Node Kinds (Arena-Allocated, Zero Individual free()) --- */
typedef enum {
    CCC_AST_INCLUDE   = 0,
    CCC_AST_DEFINE    = 1,
    CCC_AST_PP_IF     = 2,
    CCC_AST_TYPEDEF   = 3,
    CCC_AST_RECORD    = 4,  /* struct/union/enum/class/interface/trait/type */
    CCC_AST_NAMESPACE = 5,  /* namespace / module / program / impl */
    CCC_AST_EXTERN_C  = 6,  /* extern "C" FFI boundary */
    CCC_AST_PACKAGE   = 7,  /* package / program-id / division */
    CCC_AST_IMPORT    = 8,  /* import / use / with / @import */
    CCC_AST_FUNC      = 9,  /* function / subroutine / procedure / fn */
    CCC_AST_PROTO     = 10, /* forward declaration / prototype */
    CCC_AST_METHOD    = 11, /* class/receiver/impl method */
    CCC_AST_SECTION   = 12  /* COBOL division / section / paragraph */
} ccc_ast_kind_t;

typedef struct ccc_ast_node {
    ccc_ast_kind_t       kind;
    utility_slice_t      name;
    utility_slice_t      detail;
    size_t               line;
    size_t               col;
    int                  has_eval;
    utility_i64_t        eval_val;
    int                  param_count;
    struct ccc_ast_node *next;
} ccc_ast_node_t;

typedef struct {
    ccc_lang_t       lang;
    const char      *filename;
    utility_arena_t  ast_arena;
    ccc_ast_node_t  *head;
    ccc_ast_node_t  *tail;
    size_t           node_count;
    size_t           token_count;
    size_t           kw_count;
    size_t           ident_count;
    size_t           pp_count;
    size_t           ffi_blocks;
    size_t           error_count;
} ccc_parse_unit_t;

const char *ccc_lang_name(ccc_lang_t lang) {
    switch (lang) {
        case CCC_LANG_CXX:     return "ccc_cc";
        case CCC_LANG_JAVA:    return "ccc_java";
        case CCC_LANG_FORTRAN: return "ccc_fortran";
        case CCC_LANG_GO:      return "ccc_go";
        case CCC_LANG_RUST:    return "ccc_rust";
        case CCC_LANG_ZIG:     return "ccc_zig";
        case CCC_LANG_ADA:     return "ccc_ada";
        case CCC_LANG_COBOL:   return "ccc_cobol";
        case CCC_LANG_XS:      return "ccc_xs";
        case CCC_LANG_C89:
        default:               return "ccc_c";
    }
}

int ccc_parse_subcmd(const char *tok, ccc_lang_t *out_lang) {
    if (!tok || !out_lang) {
        return 0;
    }
    if (strcmp(tok, "ccc_c") == 0 || strcmp(tok, "c89") == 0) {
        *out_lang = CCC_LANG_C89;
        return 1;
    }
    if (strcmp(tok, "ccc_cc") == 0) {
        *out_lang = CCC_LANG_CXX;
        return 1;
    }
    if (strcmp(tok, "ccc_java") == 0 || strcmp(tok, "ccc_gcj") == 0) {
        *out_lang = CCC_LANG_JAVA;
        return 1;
    }
    if (strcmp(tok, "ccc_fortran") == 0) {
        *out_lang = CCC_LANG_FORTRAN;
        return 1;
    }
    if (strcmp(tok, "ccc_go") == 0) {
        *out_lang = CCC_LANG_GO;
        return 1;
    }
    if (strcmp(tok, "ccc_rust") == 0) {
        *out_lang = CCC_LANG_RUST;
        return 1;
    }
    if (strcmp(tok, "ccc_zig") == 0) {
        *out_lang = CCC_LANG_ZIG;
        return 1;
    }
    if (strcmp(tok, "ccc_ada") == 0) {
        *out_lang = CCC_LANG_ADA;
        return 1;
    }
    if (strcmp(tok, "ccc_cobol") == 0) {
        *out_lang = CCC_LANG_COBOL;
        return 1;
    }
    if (strcmp(tok, "ccc_xs") == 0) {
        *out_lang = CCC_LANG_XS;
        return 1;
    }
    return 0;
}

static unsigned char ccc_to_lower_ascii(unsigned char c) {
    if (c >= (unsigned char)'A' && c <= (unsigned char)'Z') {
        return (unsigned char)(c + ((unsigned char)'a' - (unsigned char)'A'));
    }
    return c;
}

static int ccc_slice_eq_cstr(utility_slice_t s, const char *lit) {
    size_t llen;
    if (!lit) {
        return 0;
    }
    llen = strlen(lit);
    if (s.len != llen) {
        return 0;
    }
    if (llen == 0U) {
        return 1;
    }
    return (memcmp(s.data, lit, llen) == 0) ? 1 : 0;
}

static int ccc_slice_ieq_cstr(utility_slice_t s, const char *lit) {
    size_t llen;
    size_t i;
    if (!lit) {
        return 0;
    }
    llen = strlen(lit);
    if (s.len != llen) {
        return 0;
    }
    for (i = 0U; i < llen; i++) {
        if (ccc_to_lower_ascii((unsigned char)s.data[i]) !=
            ccc_to_lower_ascii((unsigned char)lit[i])) {
            return 0;
        }
    }
    return 1;
}

static int ccc_is_keyword(ccc_lang_t lang, utility_slice_t s) {
    static const char *const c89_kws[] = {
        "auto", "break", "case", "char", "const", "continue", "default", "do",
        "double", "else", "enum", "extern", "float", "for", "goto", "if",
        "int", "long", "register", "return", "short", "signed", "sizeof",
        "static", "struct", "switch", "typedef", "union", "unsigned", "void",
        "volatile", "while", NULL
    };
    static const char *const cxx_extra_kws[] = {
        "alignas", "alignof", "bool", "catch", "class", "concept", "constexpr",
        "const_cast", "decltype", "delete", "dynamic_cast", "explicit", "false",
        "friend", "inline", "mutable", "namespace", "new", "noexcept", "nullptr",
        "operator", "private", "protected", "public", "reinterpret_cast",
        "requires", "static_assert", "static_cast", "template", "this", "throw",
        "true", "try", "typename", "using", "virtual", NULL
    };
    static const char *const java_kws[] = {
        "abstract", "assert", "boolean", "break", "byte", "case", "catch",
        "char", "class", "const", "continue", "default", "do", "double", "else",
        "enum", "extends", "false", "final", "finally", "float", "for", "if",
        "implements", "import", "instanceof", "int", "interface", "long",
        "native", "new", "null", "package", "private", "protected", "public",
        "return", "short", "static", "strictfp", "super", "switch",
        "synchronized", "this", "throw", "throws", "transient", "true", "try",
        "void", "volatile", "while", NULL
    };
    static const char *const fortran_kws[] = {
        "allocatable", "allocate", "call", "character", "close", "common",
        "complex", "contains", "continue", "cycle", "data", "deallocate",
        "dimension", "do", "double", "else", "elseif", "end", "enddo", "endif",
        "endfunction", "endmodule", "endprogram", "endsubroutine", "endtype",
        "exit", "external", "function", "goto", "if", "implicit", "in",
        "inout", "integer", "intent", "interface", "intrinsic", "kind",
        "logical", "module", "none", "only", "open", "optional", "out",
        "parameter", "pointer", "precision", "print", "private", "procedure",
        "program", "public", "pure", "read", "real", "recursive", "result",
        "return", "save", "select", "stop", "subroutine", "target", "then",
        "type", "use", "where", "while", "write", NULL
    };
    static const char *const go_kws[] = {
        "break", "case", "chan", "const", "continue", "default", "defer",
        "else", "fallthrough", "for", "func", "go", "goto", "if", "import",
        "interface", "map", "package", "range", "return", "select", "struct",
        "switch", "type", "var", NULL
    };
    static const char *const rust_kws[] = {
        "as", "async", "await", "break", "const", "continue", "crate", "dyn",
        "else", "enum", "extern", "false", "fn", "for", "if", "impl", "in",
        "let", "loop", "match", "mod", "move", "mut", "pub", "ref", "return",
        "self", "Self", "static", "struct", "super", "trait", "true", "type",
        "unsafe", "use", "where", "while", NULL
    };
    static const char *const zig_kws[] = {
        "align", "allowzero", "and", "anyframe", "anytype", "asm", "async",
        "await", "break", "callconv", "catch", "comptime", "const", "continue",
        "defer", "else", "enum", "errdefer", "error", "export", "extern", "fn",
        "for", "if", "inline", "noalias", "nosuspend", "or", "orelse", "packed",
        "pub", "resume", "return", "struct", "suspend", "switch", "test",
        "threadlocal", "try", "union", "unreachable", "var", "volatile",
        "while", NULL
    };
    static const char *const ada_kws[] = {
        "abort", "abs", "abstract", "accept", "access", "aliased", "all", "and",
        "array", "at", "begin", "body", "case", "constant", "declare", "delay",
        "delta", "digits", "do", "else", "elsif", "end", "entry", "exception",
        "exit", "for", "function", "generic", "goto", "if", "in", "interface",
        "is", "limited", "loop", "mod", "new", "not", "null", "of", "or",
        "others", "out", "overriding", "package", "pragma", "private",
        "procedure", "protected", "raise", "range", "record", "rem", "renames",
        "requeue", "return", "reverse", "select", "separate", "some", "subtype",
        "synchronized", "tagged", "task", "terminate", "then", "type", "until",
        "use", "when", "while", "with", "xor", NULL
    };
    static const char *const cobol_kws[] = {
        "accept", "add", "call", "compute", "configuration", "copy", "data",
        "display", "divide", "division", "else", "end", "environment", "exit",
        "fd", "file", "goback", "identification", "if", "linkage", "move",
        "multiply", "open", "perform", "pic", "picture", "procedure",
        "program", "read", "return", "run", "section", "select", "set", "stop",
        "storage", "subtract", "then", "until", "using", "value", "varying",
        "when", "working", "write", NULL
    };
    const char *const *tbl = NULL;
    int case_insens = 0;
    size_t i;

    switch (lang) {
        case CCC_LANG_JAVA:    tbl = java_kws;    break;
        case CCC_LANG_FORTRAN: tbl = fortran_kws; case_insens = 1; break;
        case CCC_LANG_GO:      tbl = go_kws;      break;
        case CCC_LANG_RUST:    tbl = rust_kws;    break;
        case CCC_LANG_ZIG:     tbl = zig_kws;     break;
        case CCC_LANG_ADA:     tbl = ada_kws;     case_insens = 1; break;
        case CCC_LANG_COBOL:   tbl = cobol_kws;   case_insens = 1; break;
        case CCC_LANG_C89:
        case CCC_LANG_CXX:
        default:
            for (i = 0U; c89_kws[i] != NULL; i++) {
                if (ccc_slice_eq_cstr(s, c89_kws[i])) return 1;
            }
            if (lang == CCC_LANG_CXX) {
                for (i = 0U; cxx_extra_kws[i] != NULL; i++) {
                    if (ccc_slice_eq_cstr(s, cxx_extra_kws[i])) return 1;
                }
            }
            return 0;
    }

    for (i = 0U; tbl[i] != NULL; i++) {
        if (case_insens ? ccc_slice_ieq_cstr(s, tbl[i]) : ccc_slice_eq_cstr(s, tbl[i])) {
            return 1;
        }
    }
    return 0;
}

static const char *ccc_tok_kind_name(utility_token_kind_t k) {
    switch (k) {
        case UTILITY_TOK_EOF:        return "EOF";
        case UTILITY_TOK_ERROR:      return "ERROR";
        case UTILITY_TOK_WHITESPACE: return "WS";
        case UTILITY_TOK_NEWLINE:    return "NL";
        case UTILITY_TOK_COMMENT:    return "COMMENT";
        case UTILITY_TOK_IDENT:      return "IDENT";
        case UTILITY_TOK_NUMBER:     return "NUMBER";
        case UTILITY_TOK_STRING:     return "STRING";
        case UTILITY_TOK_CHAR:       return "CHAR";
        case UTILITY_TOK_QUOTED:     return "QUOTED";
        case UTILITY_TOK_WORD:       return "WORD";
        case UTILITY_TOK_OP:         return "OP";
        case UTILITY_TOK_LPAREN:     return "LPAREN";
        case UTILITY_TOK_RPAREN:     return "RPAREN";
        case UTILITY_TOK_LBRACKET:   return "LBRACKET";
        case UTILITY_TOK_RBRACKET:   return "RBRACKET";
        case UTILITY_TOK_LBRACE:     return "LBRACE";
        case UTILITY_TOK_RBRACE:     return "RBRACE";
        case UTILITY_TOK_PUNCT:      return "PUNCT";
        default:                     return "UNKNOWN";
    }
}

static const char *ccc_ast_kind_name(ccc_ast_kind_t k) {
    switch (k) {
        case CCC_AST_INCLUDE:   return "INCLUDE";
        case CCC_AST_DEFINE:    return "DEFINE";
        case CCC_AST_PP_IF:     return "PP_IF";
        case CCC_AST_TYPEDEF:   return "TYPEDEF";
        case CCC_AST_RECORD:    return "RECORD";
        case CCC_AST_NAMESPACE: return "MODULE";
        case CCC_AST_EXTERN_C:  return "EXTERN_C";
        case CCC_AST_PACKAGE:   return "PACKAGE";
        case CCC_AST_IMPORT:    return "IMPORT";
        case CCC_AST_FUNC:      return "FUNC_DEF";
        case CCC_AST_PROTO:     return "FUNC_PROTO";
        case CCC_AST_METHOD:    return "METHOD";
        case CCC_AST_SECTION:   return "SECTION";
        default:                return "NODE";
    }
}

static int ccc_read_file_all(const char *path, char **out_buf, size_t *out_len) {
    FILE *fp;
    long sz;
    char *buf;
    size_t got;

    if (!path || !out_buf || !out_len) {
        return -1;
    }
    *out_buf = NULL;
    *out_len = 0U;

    fp = fopen(path, "rb");
    if (!fp) {
        return -1;
    }
    if (fseek(fp, 0L, SEEK_END) != 0) {
        fclose(fp);
        return -1;
    }
    sz = ftell(fp);
    if (sz < 0L || (size_t)sz > CCC_MAX_FILE_BYTES) {
        fclose(fp);
        return -1;
    }
    rewind(fp);

    buf = (char *)malloc((size_t)sz + 1U);
    if (!buf) {
        fclose(fp);
        return -1;
    }
    got = 0U;
    if (sz > 0L) {
        got = fread(buf, 1U, (size_t)sz, fp);
        if (got != (size_t)sz) {
            free(buf);
            fclose(fp);
            return -1;
        }
    }
    buf[got] = '\0';
    fclose(fp);

    *out_buf = buf;
    *out_len = got;
    return 0;
}

static void ccc_print_slice_escaped(FILE *out, utility_slice_t s, size_t max_chars) {
    size_t i;
    size_t lim = (max_chars > 0U && s.len > max_chars) ? max_chars : s.len;
    for (i = 0U; i < lim; i++) {
        unsigned char c = (unsigned char)s.data[i];
        if (c == '\n') {
            fputs("\\n", out);
        } else if (c == '\r') {
            fputs("\\r", out);
        } else if (c == '\t') {
            fputs("\\t", out);
        } else if (c < 0x20U || c == 0x7FU) {
            fprintf(out, "\\x%02x", (unsigned int)c);
        } else {
            fputc((int)c, out);
        }
    }
    if (max_chars > 0U && s.len > max_chars) {
        fputs("...", out);
    }
}

static ccc_ast_node_t *ccc_ast_push(
    ccc_parse_unit_t *u,
    ccc_ast_kind_t kind,
    utility_slice_t name,
    utility_slice_t detail,
    size_t line,
    size_t col
) {
    void *mem = NULL;
    ccc_ast_node_t *node;

    if (!u || u->node_count >= CCC_MAX_AST_NODES) {
        return NULL;
    }
    if (utility_arena_calloc(&u->ast_arena, 1U, sizeof(ccc_ast_node_t), &mem) != UTILITY_SUCCESS) {
        return NULL;
    }
    node = (ccc_ast_node_t *)mem;
    node->kind = kind;
    node->name = name;
    node->detail = detail;
    node->line = line;
    node->col = col;
    node->next = NULL;

    if (!u->head) {
        u->head = node;
        u->tail = node;
    } else {
        u->tail->next = node;
        u->tail = node;
    }
    u->node_count++;
    return node;
}

static void ccc_skip_brace_block(utility_lexer_t *lex, ccc_parse_unit_t *u) {
    size_t depth = 1U;
    utility_token_t tok;
    utility_diag_t diag;

    while (depth > 0U && u->token_count < CCC_MAX_TOKENS) {
        if (utility_lexer_next(lex, &tok, &diag) != UTILITY_SUCCESS) {
            u->error_count++;
            break;
        }
        u->token_count++;
        if (tok.kind == UTILITY_TOK_EOF) {
            break;
        }
        if (tok.kind == UTILITY_TOK_LBRACE) {
            depth++;
        } else if (tok.kind == UTILITY_TOK_RBRACE) {
            depth--;
        }
    }
}

static int ccc_scan_param_list(utility_lexer_t *lex, ccc_parse_unit_t *u) {
    size_t depth = 1U;
    int saw_non_void = 0;
    int commas = 0;
    int tok_in_parens = 0;
    utility_token_t tok;
    utility_diag_t diag;

    while (depth > 0U && u->token_count < CCC_MAX_TOKENS) {
        if (utility_lexer_next(lex, &tok, &diag) != UTILITY_SUCCESS) {
            u->error_count++;
            return -1;
        }
        u->token_count++;
        if (tok.kind == UTILITY_TOK_EOF) {
            return -1;
        }
        if (tok.kind == UTILITY_TOK_NEWLINE) {
            continue;
        }
        if (tok.kind == UTILITY_TOK_LPAREN) {
            depth++;
            tok_in_parens++;
            saw_non_void = 1;
        } else if (tok.kind == UTILITY_TOK_RPAREN) {
            depth--;
        } else if (depth == 1U && tok.kind == UTILITY_TOK_PUNCT &&
                   (ccc_slice_eq_cstr(tok.lexeme, ",") ||
                    (u->lang == CCC_LANG_ADA && ccc_slice_eq_cstr(tok.lexeme, ";")))) {
            commas++;
            saw_non_void = 1;
        } else {
            tok_in_parens++;
            if (!(tok_in_parens == 1 && tok.kind == UTILITY_TOK_IDENT &&
                  ccc_slice_eq_cstr(tok.lexeme, "void"))) {
                saw_non_void = 1;
            }
        }
    }
    if (!saw_non_void) {
        return 0;
    }
    return commas + 1;
}

static void ccc_parse_pp_directive(
    utility_lexer_t *lex,
    ccc_parse_unit_t *u,
    const char *src_buf,
    size_t src_len,
    size_t hash_line,
    size_t hash_col
) {
    utility_token_t dir;
    utility_token_t tok;
    utility_diag_t diag;
    size_t rest_start = 0U;
    size_t rest_end = 0U;
    int have_rest = 0;

    if (utility_lexer_next(lex, &dir, &diag) != UTILITY_SUCCESS) {
        u->error_count++;
        return;
    }
    u->token_count++;
    u->pp_count++;
    if (dir.kind == UTILITY_TOK_EOF || dir.kind == UTILITY_TOK_NEWLINE) {
        return;
    }

    while (u->token_count < CCC_MAX_TOKENS) {
        if (utility_lexer_next(lex, &tok, &diag) != UTILITY_SUCCESS) {
            u->error_count++;
            break;
        }
        u->token_count++;
        if (tok.kind == UTILITY_TOK_EOF || tok.kind == UTILITY_TOK_NEWLINE) {
            break;
        }
        if (!have_rest) {
            rest_start = tok.offset;
            have_rest = 1;
        }
        rest_end = tok.offset + tok.lexeme.len;
    }

    {
        utility_slice_t detail;
        detail.data = (have_rest && rest_start <= src_len) ? (src_buf + rest_start) : "";
        detail.len = (have_rest && rest_end >= rest_start && rest_end <= src_len)
                         ? (rest_end - rest_start)
                         : 0U;

        if (ccc_slice_eq_cstr(dir.lexeme, "include")) {
            (void)ccc_ast_push(u, CCC_AST_INCLUDE, dir.lexeme, detail, hash_line, hash_col);
        } else if (ccc_slice_eq_cstr(dir.lexeme, "define")) {
            utility_slice_t mname = detail;
            size_t k = 0U;
            while (k < detail.len &&
                   detail.data[k] != ' ' && detail.data[k] != '\t' && detail.data[k] != '(') {
                k++;
            }
            mname.len = k;
            (void)ccc_ast_push(u, CCC_AST_DEFINE, mname, detail, hash_line, hash_col);
        } else if (ccc_slice_eq_cstr(dir.lexeme, "if") || ccc_slice_eq_cstr(dir.lexeme, "elif")) {
            ccc_ast_node_t *n = ccc_ast_push(u, CCC_AST_PP_IF, dir.lexeme, detail, hash_line, hash_col);
            if (n && detail.len > 0U) {
                utility_expr_cfg_t ecfg = utility_expr_cfg_default();
                utility_expr_result_t eres;
                utility_diag_t ediag;
                ecfg.mode = UTILITY_EXPR_WRAP64_UNSIGNED;
                if (utility_expr_eval(detail, &ecfg, &eres, &ediag) == UTILITY_SUCCESS) {
                    n->has_eval = 1;
                    n->eval_val = eres.i64;
                }
            }
        }
    }
}

/* --- C89 / C++20 Parser --- */
static void ccc_parse_c_family_unit(
    utility_lexer_t *lex,
    ccc_parse_unit_t *u,
    const char *src_buf,
    size_t src_len
) {
    utility_token_t tok;
    utility_diag_t diag;
    utility_slice_t last_ident;
    utility_slice_t typedef_fn_name;
    size_t last_line = 0U;
    size_t last_col = 0U;
    size_t typedef_fn_line = 0U;
    size_t typedef_fn_col = 0U;
    int at_line_start = 1;
    int in_typedef = 0;

    last_ident.data = "";
    last_ident.len = 0U;
    typedef_fn_name.data = "";
    typedef_fn_name.len = 0U;

    while (u->token_count < CCC_MAX_TOKENS) {
        if (utility_lexer_next(lex, &tok, &diag) != UTILITY_SUCCESS) {
            u->error_count++;
            break;
        }
        u->token_count++;
        if (tok.kind == UTILITY_TOK_EOF) {
            break;
        }
        if (tok.kind == UTILITY_TOK_NEWLINE) {
            at_line_start = 1;
            continue;
        }

        if (at_line_start &&
            (tok.kind == UTILITY_TOK_PUNCT || tok.kind == UTILITY_TOK_OP) &&
            ccc_slice_eq_cstr(tok.lexeme, "#")) {
            ccc_parse_pp_directive(lex, u, src_buf, src_len, tok.line, tok.col);
            at_line_start = 1;
            continue;
        }
        at_line_start = 0;

        if (tok.kind == UTILITY_TOK_IDENT) {
            if (ccc_is_keyword(u->lang, tok.lexeme)) {
                u->kw_count++;
            } else {
                u->ident_count++;
            }

            if (ccc_slice_eq_cstr(tok.lexeme, "typedef")) {
                in_typedef = 1;
                last_ident.len = 0U;
                typedef_fn_name.len = 0U;
                continue;
            }

            if (ccc_slice_eq_cstr(tok.lexeme, "extern")) {
                utility_token_t nxt;
                if (utility_lexer_peek(lex, &nxt, &diag) == UTILITY_SUCCESS &&
                    nxt.kind == UTILITY_TOK_STRING &&
                    ccc_slice_eq_cstr(nxt.payload, "C")) {
                    size_t eline = tok.line;
                    size_t ecol = tok.col;
                    utility_token_t after;
                    (void)utility_lexer_next(lex, &nxt, &diag);
                    u->token_count++;
                    u->ffi_blocks++;
                    (void)ccc_ast_push(u, CCC_AST_EXTERN_C,
                                       utility_slice_from_cstr("extern \"C\""),
                                       utility_slice_from_cstr("C89<->C++ FFI boundary"),
                                       eline, ecol);
                    while (utility_lexer_peek(lex, &after, &diag) == UTILITY_SUCCESS &&
                           after.kind == UTILITY_TOK_NEWLINE) {
                        (void)utility_lexer_next(lex, &after, &diag);
                        u->token_count++;
                    }
                    if (utility_lexer_peek(lex, &after, &diag) == UTILITY_SUCCESS &&
                        after.kind == UTILITY_TOK_LBRACE) {
                        (void)utility_lexer_next(lex, &after, &diag);
                        u->token_count++;
                    }
                    last_ident.len = 0U;
                    continue;
                }
            }

            if (u->lang == CCC_LANG_CXX && ccc_slice_eq_cstr(tok.lexeme, "namespace")) {
                size_t nline = tok.line;
                size_t ncol = tok.col;
                utility_token_t nxt;
                if (utility_lexer_peek(lex, &nxt, &diag) == UTILITY_SUCCESS &&
                    nxt.kind == UTILITY_TOK_IDENT) {
                    (void)utility_lexer_next(lex, &nxt, &diag);
                    u->token_count++;
                    (void)ccc_ast_push(u, CCC_AST_NAMESPACE, nxt.lexeme,
                                       utility_slice_from_cstr("namespace"), nline, ncol);
                }
                last_ident.len = 0U;
                continue;
            }

            if (ccc_slice_eq_cstr(tok.lexeme, "struct") ||
                ccc_slice_eq_cstr(tok.lexeme, "union") ||
                ccc_slice_eq_cstr(tok.lexeme, "enum") ||
                (u->lang == CCC_LANG_CXX && ccc_slice_eq_cstr(tok.lexeme, "class"))) {
                utility_slice_t kw_s = tok.lexeme;
                size_t rline = tok.line;
                size_t rcol = tok.col;
                utility_token_t nxt;
                if (utility_lexer_peek(lex, &nxt, &diag) == UTILITY_SUCCESS &&
                    nxt.kind == UTILITY_TOK_IDENT) {
                    utility_token_t after;
                    (void)utility_lexer_next(lex, &nxt, &diag);
                    u->token_count++;
                    u->ident_count++;
                    if (utility_lexer_peek(lex, &after, &diag) == UTILITY_SUCCESS &&
                        after.kind == UTILITY_TOK_LBRACE) {
                        (void)ccc_ast_push(u, CCC_AST_RECORD, nxt.lexeme, kw_s, rline, rcol);
                        (void)utility_lexer_next(lex, &after, &diag);
                        u->token_count++;
                        ccc_skip_brace_block(lex, u);
                    }
                    last_ident = nxt.lexeme;
                    last_line = nxt.line;
                    last_col = nxt.col;
                } else if (utility_lexer_peek(lex, &nxt, &diag) == UTILITY_SUCCESS &&
                           nxt.kind == UTILITY_TOK_LBRACE) {
                    (void)utility_lexer_next(lex, &nxt, &diag);
                    u->token_count++;
                    ccc_skip_brace_block(lex, u);
                }
                continue;
            }

            if (!ccc_is_keyword(u->lang, tok.lexeme)) {
                last_ident = tok.lexeme;
                last_line = tok.line;
                last_col = tok.col;
            }
            continue;
        }

        if (tok.kind == UTILITY_TOK_LPAREN && in_typedef) {
            utility_token_t nxt;
            if (utility_lexer_peek(lex, &nxt, &diag) == UTILITY_SUCCESS &&
                (nxt.kind == UTILITY_TOK_OP || nxt.kind == UTILITY_TOK_PUNCT) &&
                ccc_slice_eq_cstr(nxt.lexeme, "*")) {
                size_t pdepth = 1U;
                while (pdepth > 0U && u->token_count < CCC_MAX_TOKENS) {
                    utility_token_t pt;
                    if (utility_lexer_next(lex, &pt, &diag) != UTILITY_SUCCESS) {
                        u->error_count++;
                        break;
                    }
                    u->token_count++;
                    if (pt.kind == UTILITY_TOK_EOF) break;
                    if (pt.kind == UTILITY_TOK_LPAREN) pdepth++;
                    else if (pt.kind == UTILITY_TOK_RPAREN) pdepth--;
                    else if (pt.kind == UTILITY_TOK_IDENT && !ccc_is_keyword(u->lang, pt.lexeme) &&
                             typedef_fn_name.len == 0U) {
                        typedef_fn_name = pt.lexeme;
                        typedef_fn_line = pt.line;
                        typedef_fn_col  = pt.col;
                    }
                }
            } else {
                (void)ccc_scan_param_list(lex, u);
            }
            continue;
        }

        if (tok.kind == UTILITY_TOK_LPAREN && !in_typedef && last_ident.len > 0U) {
            int pcnt = ccc_scan_param_list(lex, u);
            utility_token_t nxt;
            while (utility_lexer_peek(lex, &nxt, &diag) == UTILITY_SUCCESS &&
                   nxt.kind == UTILITY_TOK_NEWLINE) {
                (void)utility_lexer_next(lex, &nxt, &diag);
                u->token_count++;
            }
            if (utility_lexer_peek(lex, &nxt, &diag) == UTILITY_SUCCESS) {
                if (nxt.kind == UTILITY_TOK_LBRACE) {
                    ccc_ast_node_t *fn = ccc_ast_push(u, CCC_AST_FUNC, last_ident,
                                                      utility_slice_from_cstr(ccc_lang_name(u->lang)),
                                                      last_line, last_col);
                    if (fn) fn->param_count = pcnt;
                    (void)utility_lexer_next(lex, &nxt, &diag);
                    u->token_count++;
                    ccc_skip_brace_block(lex, u);
                } else if (nxt.kind == UTILITY_TOK_PUNCT && ccc_slice_eq_cstr(nxt.lexeme, ";")) {
                    ccc_ast_node_t *pr = ccc_ast_push(u, CCC_AST_PROTO, last_ident,
                                                      utility_slice_from_cstr(ccc_lang_name(u->lang)),
                                                      last_line, last_col);
                    if (pr) pr->param_count = pcnt;
                }
            }
            last_ident.len = 0U;
            continue;
        }

        if (tok.kind == UTILITY_TOK_LBRACE) {
            ccc_skip_brace_block(lex, u);
            continue;
        }

        if (tok.kind == UTILITY_TOK_PUNCT && ccc_slice_eq_cstr(tok.lexeme, ";")) {
            if (in_typedef) {
                if (typedef_fn_name.len > 0U) {
                    (void)ccc_ast_push(u, CCC_AST_TYPEDEF, typedef_fn_name,
                                       utility_slice_from_cstr("typedef"),
                                       typedef_fn_line, typedef_fn_col);
                } else if (last_ident.len > 0U) {
                    (void)ccc_ast_push(u, CCC_AST_TYPEDEF, last_ident,
                                       utility_slice_from_cstr("typedef"),
                                       last_line, last_col);
                }
            }
            in_typedef = 0;
            last_ident.len = 0U;
            typedef_fn_name.len = 0U;
        }
    }
}

/* --- Java (ccc_java) Parser --- */
static void ccc_parse_java_unit(
    utility_lexer_t *lex,
    ccc_parse_unit_t *u,
    const char *src_buf,
    size_t src_len
) {
    utility_token_t tok;
    utility_diag_t diag;
    utility_slice_t last_ident;
    size_t last_line = 0U;
    size_t last_col = 0U;
    int brace_depth = 0;

    last_ident.data = "";
    last_ident.len = 0U;

    while (u->token_count < CCC_MAX_TOKENS) {
        if (utility_lexer_next(lex, &tok, &diag) != UTILITY_SUCCESS) {
            u->error_count++;
            break;
        }
        u->token_count++;
        if (tok.kind == UTILITY_TOK_EOF) break;
        if (tok.kind == UTILITY_TOK_NEWLINE) continue;
        if (tok.kind == UTILITY_TOK_LBRACE) { brace_depth++; continue; }
        if (tok.kind == UTILITY_TOK_RBRACE) { if (brace_depth > 0) brace_depth--; continue; }

        if (tok.kind == UTILITY_TOK_IDENT) {
            if (ccc_is_keyword(CCC_LANG_JAVA, tok.lexeme)) u->kw_count++;
            else u->ident_count++;

            if (ccc_slice_eq_cstr(tok.lexeme, "package") ||
                ccc_slice_eq_cstr(tok.lexeme, "import")) {
                ccc_ast_kind_t ak = ccc_slice_eq_cstr(tok.lexeme, "package")
                                        ? CCC_AST_PACKAGE : CCC_AST_IMPORT;
                size_t pstart = 0U, pend = 0U;
                int have = 0;
                size_t kline = tok.line, kcol = tok.col;
                utility_slice_t kw_s = tok.lexeme;

                while (u->token_count < CCC_MAX_TOKENS) {
                    if (utility_lexer_next(lex, &tok, &diag) != UTILITY_SUCCESS) {
                        u->error_count++;
                        break;
                    }
                    u->token_count++;
                    if (tok.kind == UTILITY_TOK_EOF ||
                        (tok.kind == UTILITY_TOK_PUNCT && ccc_slice_eq_cstr(tok.lexeme, ";"))) {
                        break;
                    }
                    if (tok.kind == UTILITY_TOK_NEWLINE) continue;
                    if (!have) { pstart = tok.offset; have = 1; }
                    pend = tok.offset + tok.lexeme.len;
                }
                {
                    utility_slice_t qname;
                    qname.data = (have && pstart <= src_len) ? (src_buf + pstart) : "";
                    qname.len = (have && pend >= pstart && pend <= src_len) ? (pend - pstart) : 0U;
                    (void)ccc_ast_push(u, ak, qname, kw_s, kline, kcol);
                }
                last_ident.len = 0U;
                continue;
            }

            if (ccc_slice_eq_cstr(tok.lexeme, "class") ||
                ccc_slice_eq_cstr(tok.lexeme, "interface") ||
                ccc_slice_eq_cstr(tok.lexeme, "enum")) {
                utility_slice_t kw_s = tok.lexeme;
                size_t kline = tok.line, kcol = tok.col;
                if (utility_lexer_next(lex, &tok, &diag) == UTILITY_SUCCESS &&
                    tok.kind == UTILITY_TOK_IDENT) {
                    u->token_count++;
                    u->ident_count++;
                    (void)ccc_ast_push(u, CCC_AST_RECORD, tok.lexeme, kw_s, kline, kcol);
                }
                last_ident.len = 0U;
                continue;
            }

            if (!ccc_is_keyword(CCC_LANG_JAVA, tok.lexeme)) {
                last_ident = tok.lexeme;
                last_line = tok.line;
                last_col = tok.col;
            }
            continue;
        }

        if (tok.kind == UTILITY_TOK_LPAREN && brace_depth == 1 && last_ident.len > 0U) {
            int pcnt = ccc_scan_param_list(lex, u);
            utility_token_t nxt;
            while (utility_lexer_peek(lex, &nxt, &diag) == UTILITY_SUCCESS &&
                   nxt.kind == UTILITY_TOK_NEWLINE) {
                (void)utility_lexer_next(lex, &nxt, &diag);
                u->token_count++;
            }
            if (utility_lexer_peek(lex, &nxt, &diag) == UTILITY_SUCCESS &&
                (nxt.kind == UTILITY_TOK_LBRACE ||
                 (nxt.kind == UTILITY_TOK_IDENT && ccc_slice_eq_cstr(nxt.lexeme, "throws")) ||
                 (nxt.kind == UTILITY_TOK_PUNCT && ccc_slice_eq_cstr(nxt.lexeme, ";")))) {
                ccc_ast_node_t *m = ccc_ast_push(u, CCC_AST_METHOD, last_ident,
                                                 utility_slice_from_cstr("java"),
                                                 last_line, last_col);
                if (m) m->param_count = pcnt;
                if (nxt.kind == UTILITY_TOK_LBRACE) {
                    (void)utility_lexer_next(lex, &nxt, &diag);
                    u->token_count++;
                    ccc_skip_brace_block(lex, u);
                }
            }
            last_ident.len = 0U;
        } else if (tok.kind == UTILITY_TOK_PUNCT && ccc_slice_eq_cstr(tok.lexeme, ";")) {
            last_ident.len = 0U;
        }
    }
}

/* --- Fortran 90+ (ccc_fortran) Parser --- */
static void ccc_parse_fortran_unit(utility_lexer_t *lex, ccc_parse_unit_t *u) {
    utility_token_t tok;
    utility_diag_t diag;
    int prev_was_end = 0;

    while (u->token_count < CCC_MAX_TOKENS) {
        if (utility_lexer_next(lex, &tok, &diag) != UTILITY_SUCCESS) {
            u->error_count++;
            break;
        }
        u->token_count++;
        if (tok.kind == UTILITY_TOK_EOF) break;
        if (tok.kind == UTILITY_TOK_NEWLINE) { prev_was_end = 0; continue; }
        if (tok.kind != UTILITY_TOK_IDENT) { prev_was_end = 0; continue; }

        if (ccc_is_keyword(CCC_LANG_FORTRAN, tok.lexeme)) u->kw_count++;
        else u->ident_count++;

        if (ccc_slice_ieq_cstr(tok.lexeme, "end")) {
            prev_was_end = 1;
            continue;
        }
        if (prev_was_end) {
            prev_was_end = 0;
            continue;
        }

        if (ccc_slice_ieq_cstr(tok.lexeme, "program") ||
            ccc_slice_ieq_cstr(tok.lexeme, "module")) {
            utility_slice_t kw_s = tok.lexeme;
            size_t kline = tok.line, kcol = tok.col;
            utility_token_t nxt;
            if (utility_lexer_peek(lex, &nxt, &diag) == UTILITY_SUCCESS &&
                nxt.kind == UTILITY_TOK_IDENT &&
                !ccc_slice_ieq_cstr(nxt.lexeme, "procedure")) {
                (void)utility_lexer_next(lex, &nxt, &diag);
                u->token_count++;
                u->ident_count++;
                (void)ccc_ast_push(u, ccc_slice_ieq_cstr(kw_s, "program")
                                          ? CCC_AST_PACKAGE : CCC_AST_NAMESPACE,
                                   nxt.lexeme, kw_s, kline, kcol);
            }
        } else if (ccc_slice_ieq_cstr(tok.lexeme, "use")) {
            size_t kline = tok.line, kcol = tok.col;
            utility_token_t nxt;
            if (utility_lexer_peek(lex, &nxt, &diag) == UTILITY_SUCCESS &&
                nxt.kind == UTILITY_TOK_IDENT) {
                (void)utility_lexer_next(lex, &nxt, &diag);
                u->token_count++;
                u->ident_count++;
                (void)ccc_ast_push(u, CCC_AST_IMPORT, nxt.lexeme,
                                   utility_slice_from_cstr("use"), kline, kcol);
            }
        } else if (ccc_slice_ieq_cstr(tok.lexeme, "type")) {
            size_t kline = tok.line, kcol = tok.col;
            utility_token_t nxt;
            if (utility_lexer_peek(lex, &nxt, &diag) == UTILITY_SUCCESS &&
                (ccc_slice_eq_cstr(nxt.lexeme, "::") || ccc_slice_eq_cstr(nxt.lexeme, ":"))) {
                (void)utility_lexer_next(lex, &nxt, &diag);
                u->token_count++;
                if (ccc_slice_eq_cstr(nxt.lexeme, ":") &&
                    utility_lexer_peek(lex, &nxt, &diag) == UTILITY_SUCCESS &&
                    ccc_slice_eq_cstr(nxt.lexeme, ":")) {
                    (void)utility_lexer_next(lex, &nxt, &diag);
                    u->token_count++;
                }
                if (utility_lexer_peek(lex, &nxt, &diag) == UTILITY_SUCCESS &&
                    nxt.kind == UTILITY_TOK_IDENT) {
                    (void)utility_lexer_next(lex, &nxt, &diag);
                    u->token_count++;
                    u->ident_count++;
                    (void)ccc_ast_push(u, CCC_AST_RECORD, nxt.lexeme,
                                       utility_slice_from_cstr("type"), kline, kcol);
                }
            } else if (utility_lexer_peek(lex, &nxt, &diag) == UTILITY_SUCCESS &&
                       nxt.kind == UTILITY_TOK_IDENT) {
                (void)utility_lexer_next(lex, &nxt, &diag);
                u->token_count++;
                u->ident_count++;
                (void)ccc_ast_push(u, CCC_AST_RECORD, nxt.lexeme,
                                   utility_slice_from_cstr("type"), kline, kcol);
            }
        } else if (ccc_slice_ieq_cstr(tok.lexeme, "subroutine") ||
                   ccc_slice_ieq_cstr(tok.lexeme, "function")) {
            utility_slice_t kw_s = tok.lexeme;
            size_t kline = tok.line, kcol = tok.col;
            utility_token_t nxt;
            if (utility_lexer_peek(lex, &nxt, &diag) == UTILITY_SUCCESS &&
                nxt.kind == UTILITY_TOK_IDENT) {
                int pcnt = 0;
                utility_token_t lp;
                ccc_ast_node_t *fn;
                (void)utility_lexer_next(lex, &nxt, &diag);
                u->token_count++;
                u->ident_count++;
                if (utility_lexer_peek(lex, &lp, &diag) == UTILITY_SUCCESS &&
                    lp.kind == UTILITY_TOK_LPAREN) {
                    (void)utility_lexer_next(lex, &lp, &diag);
                    u->token_count++;
                    pcnt = ccc_scan_param_list(lex, u);
                }
                fn = ccc_ast_push(u, CCC_AST_FUNC, nxt.lexeme, kw_s, kline, kcol);
                if (fn) fn->param_count = pcnt;
            }
        }
    }
}

/* --- Go (ccc_go) Parser --- */
static void ccc_parse_go_unit(utility_lexer_t *lex, ccc_parse_unit_t *u) {
    utility_token_t tok;
    utility_diag_t diag;

    while (u->token_count < CCC_MAX_TOKENS) {
        if (utility_lexer_next(lex, &tok, &diag) != UTILITY_SUCCESS) {
            u->error_count++;
            break;
        }
        u->token_count++;
        if (tok.kind == UTILITY_TOK_EOF) break;
        if (tok.kind == UTILITY_TOK_NEWLINE) continue;
        if (tok.kind == UTILITY_TOK_LBRACE) { ccc_skip_brace_block(lex, u); continue; }
        if (tok.kind != UTILITY_TOK_IDENT) continue;

        if (ccc_is_keyword(CCC_LANG_GO, tok.lexeme)) u->kw_count++;
        else u->ident_count++;

        if (ccc_slice_eq_cstr(tok.lexeme, "package")) {
            size_t kline = tok.line, kcol = tok.col;
            utility_token_t nxt;
            if (utility_lexer_peek(lex, &nxt, &diag) == UTILITY_SUCCESS &&
                nxt.kind == UTILITY_TOK_IDENT) {
                (void)utility_lexer_next(lex, &nxt, &diag);
                u->token_count++;
                u->ident_count++;
                (void)ccc_ast_push(u, CCC_AST_PACKAGE, nxt.lexeme,
                                   utility_slice_from_cstr("package"), kline, kcol);
            }
        } else if (ccc_slice_eq_cstr(tok.lexeme, "import")) {
            utility_token_t nxt;
            if (utility_lexer_peek(lex, &nxt, &diag) == UTILITY_SUCCESS &&
                nxt.kind == UTILITY_TOK_STRING) {
                (void)utility_lexer_next(lex, &nxt, &diag);
                u->token_count++;
                (void)ccc_ast_push(u, CCC_AST_IMPORT, nxt.payload,
                                   utility_slice_from_cstr("import"), nxt.line, nxt.col);
            } else if (utility_lexer_peek(lex, &nxt, &diag) == UTILITY_SUCCESS &&
                       nxt.kind == UTILITY_TOK_LPAREN) {
                (void)utility_lexer_next(lex, &nxt, &diag);
                u->token_count++;
                while (u->token_count < CCC_MAX_TOKENS) {
                    if (utility_lexer_next(lex, &nxt, &diag) != UTILITY_SUCCESS) {
                        u->error_count++;
                        break;
                    }
                    u->token_count++;
                    if (nxt.kind == UTILITY_TOK_EOF || nxt.kind == UTILITY_TOK_RPAREN) break;
                    if (nxt.kind == UTILITY_TOK_STRING) {
                        (void)ccc_ast_push(u, CCC_AST_IMPORT, nxt.payload,
                                           utility_slice_from_cstr("import"), nxt.line, nxt.col);
                    }
                }
            }
        } else if (ccc_slice_eq_cstr(tok.lexeme, "type")) {
            size_t kline = tok.line, kcol = tok.col;
            utility_token_t name_tok, kind_tok;
            if (utility_lexer_peek(lex, &name_tok, &diag) == UTILITY_SUCCESS &&
                name_tok.kind == UTILITY_TOK_IDENT) {
                (void)utility_lexer_next(lex, &name_tok, &diag);
                u->token_count++;
                u->ident_count++;
                if (utility_lexer_peek(lex, &kind_tok, &diag) == UTILITY_SUCCESS &&
                    kind_tok.kind == UTILITY_TOK_IDENT) {
                    (void)utility_lexer_next(lex, &kind_tok, &diag);
                    u->token_count++;
                    (void)ccc_ast_push(u, CCC_AST_RECORD, name_tok.lexeme,
                                       kind_tok.lexeme, kline, kcol);
                }
            }
        } else if (ccc_slice_eq_cstr(tok.lexeme, "func")) {
            size_t kline = tok.line, kcol = tok.col;
            int is_method = 0;
            utility_token_t nxt;
            if (utility_lexer_peek(lex, &nxt, &diag) == UTILITY_SUCCESS &&
                nxt.kind == UTILITY_TOK_LPAREN) {
                /* Receiver: func (r *T) Name(...) */
                is_method = 1;
                (void)utility_lexer_next(lex, &nxt, &diag);
                u->token_count++;
                (void)ccc_scan_param_list(lex, u);
            }
            if (utility_lexer_peek(lex, &nxt, &diag) == UTILITY_SUCCESS &&
                nxt.kind == UTILITY_TOK_IDENT) {
                int pcnt = 0;
                utility_token_t lp;
                ccc_ast_node_t *fn;
                (void)utility_lexer_next(lex, &nxt, &diag);
                u->token_count++;
                u->ident_count++;
                if (utility_lexer_peek(lex, &lp, &diag) == UTILITY_SUCCESS &&
                    lp.kind == UTILITY_TOK_LPAREN) {
                    (void)utility_lexer_next(lex, &lp, &diag);
                    u->token_count++;
                    pcnt = ccc_scan_param_list(lex, u);
                }
                fn = ccc_ast_push(u, is_method ? CCC_AST_METHOD : CCC_AST_FUNC,
                                  nxt.lexeme,
                                  utility_slice_from_cstr(is_method ? "go-method" : "go-func"),
                                  kline, kcol);
                if (fn) fn->param_count = pcnt;
            }
        }
    }
}

/* --- Rust (ccc_rust) Parser --- */
static void ccc_parse_rust_unit(
    utility_lexer_t *lex,
    ccc_parse_unit_t *u,
    const char *src_buf,
    size_t src_len
) {
    utility_token_t tok;
    utility_diag_t diag;

    while (u->token_count < CCC_MAX_TOKENS) {
        if (utility_lexer_next(lex, &tok, &diag) != UTILITY_SUCCESS) {
            u->error_count++;
            break;
        }
        u->token_count++;
        if (tok.kind == UTILITY_TOK_EOF) break;
        if (tok.kind == UTILITY_TOK_NEWLINE) continue;
        if (tok.kind == UTILITY_TOK_LBRACE) { ccc_skip_brace_block(lex, u); continue; }
        if (tok.kind != UTILITY_TOK_IDENT) continue;

        if (ccc_is_keyword(CCC_LANG_RUST, tok.lexeme)) u->kw_count++;
        else u->ident_count++;

        if (ccc_slice_eq_cstr(tok.lexeme, "mod")) {
            size_t kline = tok.line, kcol = tok.col;
            utility_token_t nxt;
            if (utility_lexer_peek(lex, &nxt, &diag) == UTILITY_SUCCESS &&
                nxt.kind == UTILITY_TOK_IDENT) {
                (void)utility_lexer_next(lex, &nxt, &diag);
                u->token_count++;
                u->ident_count++;
                (void)ccc_ast_push(u, CCC_AST_NAMESPACE, nxt.lexeme,
                                   utility_slice_from_cstr("mod"), kline, kcol);
            }
        } else if (ccc_slice_eq_cstr(tok.lexeme, "use")) {
            size_t kline = tok.line, kcol = tok.col;
            size_t pstart = 0U, pend = 0U;
            int have = 0;
            while (u->token_count < CCC_MAX_TOKENS) {
                if (utility_lexer_next(lex, &tok, &diag) != UTILITY_SUCCESS) {
                    u->error_count++;
                    break;
                }
                u->token_count++;
                if (tok.kind == UTILITY_TOK_EOF ||
                    (tok.kind == UTILITY_TOK_PUNCT && ccc_slice_eq_cstr(tok.lexeme, ";"))) {
                    break;
                }
                if (tok.kind == UTILITY_TOK_NEWLINE) continue;
                if (!have) { pstart = tok.offset; have = 1; }
                pend = tok.offset + tok.lexeme.len;
            }
            {
                utility_slice_t path_s;
                path_s.data = (have && pstart <= src_len) ? (src_buf + pstart) : "";
                path_s.len = (have && pend >= pstart && pend <= src_len) ? (pend - pstart) : 0U;
                (void)ccc_ast_push(u, CCC_AST_IMPORT, path_s,
                                   utility_slice_from_cstr("use"), kline, kcol);
            }
        } else if (ccc_slice_eq_cstr(tok.lexeme, "extern")) {
            utility_token_t nxt;
            if (utility_lexer_peek(lex, &nxt, &diag) == UTILITY_SUCCESS &&
                (nxt.kind == UTILITY_TOK_STRING || nxt.kind == UTILITY_TOK_QUOTED) &&
                ccc_slice_eq_cstr(nxt.payload, "C")) {
                size_t eline = tok.line, ecol = tok.col;
                (void)utility_lexer_next(lex, &nxt, &diag);
                u->token_count++;
                u->ffi_blocks++;
                (void)ccc_ast_push(u, CCC_AST_EXTERN_C,
                                   utility_slice_from_cstr("extern \"C\""),
                                   utility_slice_from_cstr("Rust<->C89 FFI boundary"),
                                   eline, ecol);
            }
        } else if (ccc_slice_eq_cstr(tok.lexeme, "struct") ||
                   ccc_slice_eq_cstr(tok.lexeme, "enum") ||
                   ccc_slice_eq_cstr(tok.lexeme, "trait") ||
                   ccc_slice_eq_cstr(tok.lexeme, "impl")) {
            utility_slice_t kw_s = tok.lexeme;
            size_t kline = tok.line, kcol = tok.col;
            utility_token_t nxt;
            if (utility_lexer_peek(lex, &nxt, &diag) == UTILITY_SUCCESS &&
                nxt.kind == UTILITY_TOK_IDENT) {
                (void)utility_lexer_next(lex, &nxt, &diag);
                u->token_count++;
                u->ident_count++;
                (void)ccc_ast_push(u, CCC_AST_RECORD, nxt.lexeme, kw_s, kline, kcol);
            }
        } else if (ccc_slice_eq_cstr(tok.lexeme, "fn")) {
            size_t kline = tok.line, kcol = tok.col;
            utility_token_t nxt;
            if (utility_lexer_peek(lex, &nxt, &diag) == UTILITY_SUCCESS &&
                nxt.kind == UTILITY_TOK_IDENT) {
                int pcnt = 0;
                utility_token_t lp;
                ccc_ast_node_t *fn;
                (void)utility_lexer_next(lex, &nxt, &diag);
                u->token_count++;
                u->ident_count++;
                if (utility_lexer_peek(lex, &lp, &diag) == UTILITY_SUCCESS &&
                    lp.kind == UTILITY_TOK_LPAREN) {
                    (void)utility_lexer_next(lex, &lp, &diag);
                    u->token_count++;
                    pcnt = ccc_scan_param_list(lex, u);
                }
                fn = ccc_ast_push(u, CCC_AST_FUNC, nxt.lexeme,
                                  utility_slice_from_cstr("rust-fn"), kline, kcol);
                if (fn) fn->param_count = pcnt;
            }
        }
    }
}

/* --- Zig (ccc_zig) Parser --- */
static void ccc_parse_zig_unit(utility_lexer_t *lex, ccc_parse_unit_t *u) {
    utility_token_t tok;
    utility_diag_t diag;
    utility_slice_t last_const;
    size_t last_line = 0U, last_col = 0U;

    last_const.data = "";
    last_const.len = 0U;

    while (u->token_count < CCC_MAX_TOKENS) {
        if (utility_lexer_next(lex, &tok, &diag) != UTILITY_SUCCESS) {
            u->error_count++;
            break;
        }
        u->token_count++;
        if (tok.kind == UTILITY_TOK_EOF) break;
        if (tok.kind == UTILITY_TOK_NEWLINE) continue;
        if (tok.kind == UTILITY_TOK_LBRACE) { ccc_skip_brace_block(lex, u); continue; }

        if ((tok.kind == UTILITY_TOK_PUNCT || tok.kind == UTILITY_TOK_OP) &&
            ccc_slice_eq_cstr(tok.lexeme, "@")) {
            utility_token_t bname;
            if (utility_lexer_peek(lex, &bname, &diag) == UTILITY_SUCCESS &&
                bname.kind == UTILITY_TOK_IDENT && ccc_slice_eq_cstr(bname.lexeme, "import")) {
                utility_token_t lp, arg;
                (void)utility_lexer_next(lex, &bname, &diag);
                u->token_count++;
                if (utility_lexer_peek(lex, &lp, &diag) == UTILITY_SUCCESS &&
                    lp.kind == UTILITY_TOK_LPAREN) {
                    (void)utility_lexer_next(lex, &lp, &diag);
                    u->token_count++;
                    if (utility_lexer_peek(lex, &arg, &diag) == UTILITY_SUCCESS &&
                        arg.kind == UTILITY_TOK_STRING) {
                        (void)utility_lexer_next(lex, &arg, &diag);
                        u->token_count++;
                        (void)ccc_ast_push(u, CCC_AST_IMPORT, arg.payload,
                                           utility_slice_from_cstr("@import"),
                                           bname.line, bname.col);
                    }
                }
            }
            continue;
        }

        if (tok.kind != UTILITY_TOK_IDENT) continue;

        if (ccc_is_keyword(CCC_LANG_ZIG, tok.lexeme)) u->kw_count++;
        else u->ident_count++;

        if (ccc_slice_eq_cstr(tok.lexeme, "const")) {
            utility_token_t nxt;
            if (utility_lexer_peek(lex, &nxt, &diag) == UTILITY_SUCCESS &&
                nxt.kind == UTILITY_TOK_IDENT) {
                (void)utility_lexer_next(lex, &nxt, &diag);
                u->token_count++;
                u->ident_count++;
                last_const = nxt.lexeme;
                last_line = nxt.line;
                last_col = nxt.col;
            }
        } else if ((ccc_slice_eq_cstr(tok.lexeme, "struct") ||
                    ccc_slice_eq_cstr(tok.lexeme, "enum") ||
                    ccc_slice_eq_cstr(tok.lexeme, "union")) && last_const.len > 0U) {
            (void)ccc_ast_push(u, CCC_AST_RECORD, last_const, tok.lexeme, last_line, last_col);
            last_const.len = 0U;
        } else if (ccc_slice_eq_cstr(tok.lexeme, "fn")) {
            size_t kline = tok.line, kcol = tok.col;
            utility_token_t nxt;
            if (utility_lexer_peek(lex, &nxt, &diag) == UTILITY_SUCCESS &&
                nxt.kind == UTILITY_TOK_IDENT) {
                int pcnt = 0;
                utility_token_t lp;
                ccc_ast_node_t *fn;
                (void)utility_lexer_next(lex, &nxt, &diag);
                u->token_count++;
                u->ident_count++;
                if (utility_lexer_peek(lex, &lp, &diag) == UTILITY_SUCCESS &&
                    lp.kind == UTILITY_TOK_LPAREN) {
                    (void)utility_lexer_next(lex, &lp, &diag);
                    u->token_count++;
                    pcnt = ccc_scan_param_list(lex, u);
                }
                fn = ccc_ast_push(u, CCC_AST_FUNC, nxt.lexeme,
                                  utility_slice_from_cstr("zig-fn"), kline, kcol);
                if (fn) fn->param_count = pcnt;
            }
        }
    }
}

/* --- Ada (ccc_ada) Parser --- */
static void ccc_parse_ada_unit(
    utility_lexer_t *lex,
    ccc_parse_unit_t *u,
    const char *src_buf,
    size_t src_len
) {
    utility_token_t tok;
    utility_diag_t diag;

    while (u->token_count < CCC_MAX_TOKENS) {
        if (utility_lexer_next(lex, &tok, &diag) != UTILITY_SUCCESS) {
            u->error_count++;
            break;
        }
        u->token_count++;
        if (tok.kind == UTILITY_TOK_EOF) break;
        if (tok.kind == UTILITY_TOK_NEWLINE) continue;
        if (tok.kind != UTILITY_TOK_IDENT) continue;

        if (ccc_is_keyword(CCC_LANG_ADA, tok.lexeme)) u->kw_count++;
        else u->ident_count++;

        if (ccc_slice_ieq_cstr(tok.lexeme, "with")) {
            size_t kline = tok.line, kcol = tok.col;
            size_t pstart = 0U, pend = 0U;
            int have = 0;
            while (u->token_count < CCC_MAX_TOKENS) {
                if (utility_lexer_next(lex, &tok, &diag) != UTILITY_SUCCESS) {
                    u->error_count++;
                    break;
                }
                u->token_count++;
                if (tok.kind == UTILITY_TOK_EOF ||
                    (tok.kind == UTILITY_TOK_PUNCT && ccc_slice_eq_cstr(tok.lexeme, ";"))) {
                    break;
                }
                if (tok.kind == UTILITY_TOK_NEWLINE) continue;
                if (!have) { pstart = tok.offset; have = 1; }
                pend = tok.offset + tok.lexeme.len;
            }
            {
                utility_slice_t wname;
                wname.data = (have && pstart <= src_len) ? (src_buf + pstart) : "";
                wname.len = (have && pend >= pstart && pend <= src_len) ? (pend - pstart) : 0U;
                (void)ccc_ast_push(u, CCC_AST_IMPORT, wname,
                                   utility_slice_from_cstr("with"), kline, kcol);
            }
        } else if (ccc_slice_ieq_cstr(tok.lexeme, "package")) {
            size_t kline = tok.line, kcol = tok.col;
            utility_token_t nxt;
            if (utility_lexer_peek(lex, &nxt, &diag) == UTILITY_SUCCESS &&
                nxt.kind == UTILITY_TOK_IDENT) {
                (void)utility_lexer_next(lex, &nxt, &diag);
                u->token_count++;
                if (ccc_slice_ieq_cstr(nxt.lexeme, "body")) {
                    if (utility_lexer_peek(lex, &nxt, &diag) == UTILITY_SUCCESS &&
                        nxt.kind == UTILITY_TOK_IDENT) {
                        (void)utility_lexer_next(lex, &nxt, &diag);
                        u->token_count++;
                    }
                }
                (void)ccc_ast_push(u, CCC_AST_PACKAGE, nxt.lexeme,
                                   utility_slice_from_cstr("package"), kline, kcol);
            }
        } else if (ccc_slice_ieq_cstr(tok.lexeme, "type") ||
                   ccc_slice_ieq_cstr(tok.lexeme, "task")) {
            utility_slice_t kw_s = tok.lexeme;
            size_t kline = tok.line, kcol = tok.col;
            utility_token_t nxt;
            if (utility_lexer_peek(lex, &nxt, &diag) == UTILITY_SUCCESS &&
                nxt.kind == UTILITY_TOK_IDENT) {
                (void)utility_lexer_next(lex, &nxt, &diag);
                u->token_count++;
                (void)ccc_ast_push(u, CCC_AST_RECORD, nxt.lexeme, kw_s, kline, kcol);
            }
        } else if (ccc_slice_ieq_cstr(tok.lexeme, "procedure") ||
                   ccc_slice_ieq_cstr(tok.lexeme, "function")) {
            utility_slice_t kw_s = tok.lexeme;
            size_t kline = tok.line, kcol = tok.col;
            utility_token_t nxt;
            if (utility_lexer_peek(lex, &nxt, &diag) == UTILITY_SUCCESS &&
                nxt.kind == UTILITY_TOK_IDENT) {
                int pcnt = 0;
                utility_token_t lp;
                ccc_ast_node_t *fn;
                (void)utility_lexer_next(lex, &nxt, &diag);
                u->token_count++;
                u->ident_count++;
                if (utility_lexer_peek(lex, &lp, &diag) == UTILITY_SUCCESS &&
                    lp.kind == UTILITY_TOK_LPAREN) {
                    (void)utility_lexer_next(lex, &lp, &diag);
                    u->token_count++;
                    pcnt = ccc_scan_param_list(lex, u);
                }
                fn = ccc_ast_push(u, CCC_AST_FUNC, nxt.lexeme, kw_s, kline, kcol);
                if (fn) fn->param_count = pcnt;
            }
        }
    }
}

/* --- COBOL (ccc_cobol) Parser --- */
static void ccc_parse_cobol_unit(utility_lexer_t *lex, ccc_parse_unit_t *u) {
    utility_token_t tok;
    utility_diag_t diag;
    utility_slice_t prev_ident;
    size_t prev_line = 0U, prev_col = 0U;

    prev_ident.data = "";
    prev_ident.len = 0U;

    while (u->token_count < CCC_MAX_TOKENS) {
        if (utility_lexer_next(lex, &tok, &diag) != UTILITY_SUCCESS) {
            u->error_count++;
            break;
        }
        u->token_count++;
        if (tok.kind == UTILITY_TOK_EOF) break;
        if (tok.kind == UTILITY_TOK_NEWLINE) { prev_ident.len = 0U; continue; }

        if (tok.kind == UTILITY_TOK_IDENT) {
            if (ccc_is_keyword(CCC_LANG_COBOL, tok.lexeme)) u->kw_count++;
            else u->ident_count++;

            if (ccc_slice_ieq_cstr(tok.lexeme, "division") && prev_ident.len > 0U) {
                (void)ccc_ast_push(u, CCC_AST_SECTION, prev_ident,
                                   utility_slice_from_cstr("DIVISION"),
                                   prev_line, prev_col);
                prev_ident.len = 0U;
                continue;
            }
            if (ccc_slice_ieq_cstr(tok.lexeme, "section") && prev_ident.len > 0U) {
                (void)ccc_ast_push(u, CCC_AST_SECTION, prev_ident,
                                   utility_slice_from_cstr("SECTION"),
                                   prev_line, prev_col);
                prev_ident.len = 0U;
                continue;
            }
            if (ccc_slice_ieq_cstr(tok.lexeme, "id") &&
                ccc_slice_ieq_cstr(prev_ident, "program")) {
                utility_token_t dot, pname;
                if (utility_lexer_peek(lex, &dot, &diag) == UTILITY_SUCCESS &&
                    dot.kind == UTILITY_TOK_PUNCT && ccc_slice_eq_cstr(dot.lexeme, ".")) {
                    (void)utility_lexer_next(lex, &dot, &diag);
                    u->token_count++;
                }
                if (utility_lexer_peek(lex, &pname, &diag) == UTILITY_SUCCESS &&
                    pname.kind == UTILITY_TOK_IDENT) {
                    (void)utility_lexer_next(lex, &pname, &diag);
                    u->token_count++;
                    (void)ccc_ast_push(u, CCC_AST_PACKAGE, pname.lexeme,
                                       utility_slice_from_cstr("PROGRAM-ID"),
                                       pname.line, pname.col);
                }
                prev_ident.len = 0U;
                continue;
            }

            prev_ident = tok.lexeme;
            prev_line = tok.line;
            prev_col = tok.col;
        }
    }
}

static void ccc_print_usage(ccc_lang_t lang) {
    const char *name = ccc_lang_name(lang);
    const char *desc = "Clean ANSI C89/C Frontend";
    switch (lang) {
        case CCC_LANG_CXX:     desc = "C++20 / C89 FFI Frontend"; break;
        case CCC_LANG_JAVA:    desc = "Java AOT / GNU Java Frontend"; break;
        case CCC_LANG_FORTRAN: desc = "Fortran 90+ Scientific Frontend"; break;
        case CCC_LANG_GO:      desc = "Go Systems & Concurrency Frontend"; break;
        case CCC_LANG_RUST:    desc = "Rust Systems & C89 FFI Frontend"; break;
        case CCC_LANG_ZIG:     desc = "Zig Bare-Metal C-Interop Frontend"; break;
        case CCC_LANG_ADA:     desc = "Ada / GNAT High-Reliability Frontend"; break;
        case CCC_LANG_COBOL:   desc = "COBOL Divisions & Procedures Frontend"; break;
        case CCC_LANG_C89:
        default:               break;
    }
    printf("%s: CCC (Clean C89 Compiler Collection) — %s\n", name, desc);
    printf("Powered by Layer 0 arch-utils (utility_lexer, utility_expr, utility_arena, utility_slice)\n\n");
    printf("Usage:\n");
    printf("  arch-utils %s [--parse] [--stats] <source_file>\n", name);
    printf("  arch-utils %s --lex [--limit=N] <source_file>\n", name);
    printf("  arch-utils %s --eval <constant_expr>\n\n", name);
    printf("Options:\n");
    printf("  --parse         Parse top-level AST into utility_arena and print summary (default)\n");
    printf("  --lex           Dump zero-copy token stream with line:col spans and interned sym IDs\n");
    printf("  --limit=N       Limit --lex output to first N tokens (default: all)\n");
    printf("  --eval <expr>   Evaluate constant integer expression via Layer 0 utility_expr\n");
    printf("  --stats         Print token, interner, AST node, and arena byte footprint metrics\n");
    printf("  --emit-ir       (ccc_c) Lower ANSI C89 source to 3-address IR and dump plain text\n");
    printf("  -c -o <out.o>   (ccc_c) Compile ANSI C89 source directly to native ELF64 x86-64 .o\n");
    printf("  -I <dir>        (ccc_c) Add user include search path for --emit-ir / -c\n");
    printf("  -h, --help      Show this help message\n");
}

static void ccc_configure_lexer_for_lang(utility_lexer_t *lex, ccc_lang_t lang) {
    if (lang == CCC_LANG_FORTRAN) {
        (void)utility_lexer_set_comments(lex, utility_slice_from_cstr("!"), utility_slice_empty());
    } else if (lang == CCC_LANG_ADA) {
        (void)utility_lexer_set_comments(lex, utility_slice_from_cstr("--"), utility_slice_empty());
    } else if (lang == CCC_LANG_COBOL) {
        (void)utility_lexer_set_comments(lex, utility_slice_from_cstr("*>"), utility_slice_empty());
    }
}

int ccc_cmd_main(ccc_lang_t lang, int argc, char **argv) {
    int mode_lex = 0;
    int mode_stats = 0;
    int mode_emit_ir = 0;
    int mode_compile_obj = 0;
    const char *out_obj_path = NULL;
    const char *inc_dirs[16];
    int n_inc_dirs = 0;
    const char *eval_expr = NULL;
    const char *file_path = NULL;
    size_t lex_limit = 0U;
    int i;

    if (lang == CCC_LANG_XS) {
        return ccc_xs_cmd_main(argc, argv);
    }

    for (i = 0; i < argc; i++) {
        const char *a = argv[i];
        if (!a) continue;
        if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            ccc_print_usage(lang);
            return 0;
        } else if (strcmp(a, "--lex") == 0) {
            mode_lex = 1;
        } else if (strcmp(a, "--parse") == 0) {
            mode_lex = 0;
        } else if (strcmp(a, "--stats") == 0) {
            mode_stats = 1;
        } else if (strcmp(a, "--emit-ir") == 0) {
            mode_emit_ir = 1;
        } else if (strcmp(a, "-c") == 0) {
            mode_compile_obj = 1;
        } else if (strcmp(a, "-o") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "%s: -o requires an output path\n", ccc_lang_name(lang));
                return 2;
            }
            out_obj_path = argv[++i];
        } else if (strcmp(a, "-I") == 0 || strcmp(a, "-isystem") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "%s: %s requires a directory\n", ccc_lang_name(lang), a);
                return 2;
            }
            if (n_inc_dirs < 16) inc_dirs[n_inc_dirs++] = argv[++i];
            else i++;
        } else if (strncmp(a, "-I", 2) == 0 && a[2] != '\0') {
            if (n_inc_dirs < 16) inc_dirs[n_inc_dirs++] = a + 2;
        } else if (strncmp(a, "--limit=", 8) == 0) {
            lex_limit = (size_t)strtoul(a + 8, NULL, 10);
        } else if (strcmp(a, "--eval") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "%s: --eval requires an expression argument\n", ccc_lang_name(lang));
                return 2;
            }
            eval_expr = argv[++i];
        } else if (a[0] == '-') {
            fprintf(stderr, "%s: unknown option '%s'\n", ccc_lang_name(lang), a);
            return 2;
        } else {
            file_path = a;
        }
    }

    if (lang == CCC_LANG_C89 && (mode_emit_ir || mode_compile_obj)) {
        if (!file_path) {
            fprintf(stderr, "ccc_c: missing input C89 source file\n");
            return 2;
        }
        if (mode_compile_obj) {
            const char *op = out_obj_path ? out_obj_path : "out.o";
            if (ccc_c_compile_file_to_obj(file_path,
                    (const char *const *)inc_dirs, (size_t)n_inc_dirs,
                    (const char *const *)inc_dirs, (size_t)n_inc_dirs,
                    op, NULL) != UTILITY_SUCCESS) {
                fprintf(stderr, "ccc_c: native x86-64 ELF64 codegen failed for '%s'\n", op);
                return 1;
            }
            return 0;
        } else {
            char *src_buf = NULL;
            size_t src_len = 0U;
            ccc_pp_ctx_t pp;
            ccc_pp_cfg_t ppcfg;
            ccc_c89_ctx_t c89;
            ccc_c89_tu_t tu;
            ccc_ir_module_t ir;
            utility_slice_t src_sl;
            int k;
            int rc_ret = 1;

            if (ccc_read_file_all(file_path, &src_buf, &src_len) != 0) {
                fprintf(stderr, "ccc_c: cannot read '%s'\n", file_path);
                return 1;
            }
            memset(&pp, 0, sizeof(pp));
            memset(&c89, 0, sizeof(c89));
            memset(&tu, 0, sizeof(tu));
            memset(&ir, 0, sizeof(ir));
            ppcfg = ccc_pp_cfg_default();
            if (ccc_pp_init(&pp, &ppcfg) != UTILITY_SUCCESS) {
                free(src_buf);
                return 1;
            }
            for (k = 0; k < n_inc_dirs; k++) {
                (void)ccc_pp_add_include_dir(&pp, inc_dirs[k]);
                (void)ccc_pp_add_sys_dir(&pp, inc_dirs[k]);
            }
            src_sl.data = src_buf;
            src_sl.len = src_len;
            if (ccc_pp_run_mem(&pp, file_path, src_sl) == UTILITY_SUCCESS &&
                !utility_diag_bag_has_errors(&pp.diag)) {
                if (ccc_c89_init(&c89, &pp.arena, &pp.intern, &pp.diag) == UTILITY_SUCCESS) {
                    if (ccc_c89_parse_pp_stream(&c89, pp.output.items, pp.output.count, &tu) == UTILITY_SUCCESS &&
                        !c89.had_error) {
                        if (ccc_ir_module_init(&ir) == UTILITY_SUCCESS) {
                            if (ccc_ir_lower_tu(&ir, &c89, &tu, &pp.diag) == UTILITY_SUCCESS) {
                                (void)ccc_ir_opt_run(&ir);
                                (void)ccc_ir_dump_text(&ir, stdout);
                                rc_ret = 0;
                            }
                            ccc_ir_module_destroy(&ir);
                        }
                    }
                    ccc_c89_destroy(&c89);
                }
            }
            if (rc_ret != 0) {
                fprintf(stderr, "ccc_c: --emit-ir failed on '%s'\n", file_path);
            }
            ccc_pp_destroy(&pp);
            free(src_buf);
            return rc_ret;
        }
    }

    if (eval_expr) {
        utility_expr_cfg_t ecfg = utility_expr_cfg_default();
        utility_expr_result_t eres;
        utility_diag_t ediag;
        utility_error_t rc;

        ecfg.mode = (lang == CCC_LANG_C89) ? UTILITY_EXPR_WRAP64_UNSIGNED : UTILITY_EXPR_CHECKED64;
        rc = utility_expr_eval(utility_slice_from_cstr(eval_expr), &ecfg, &eres, &ediag);
        if (rc != UTILITY_SUCCESS) {
            fprintf(stderr, "%s: eval error at %lu:%lu: %s (code %d)\n",
                    ccc_lang_name(lang),
                    (unsigned long)ediag.line,
                    (unsigned long)ediag.col,
                    ediag.msg ? ediag.msg : "invalid expression",
                    (int)rc);
            return 1;
        }
        printf("[%s eval] %s => %ld (0x%lx)\n",
               ccc_lang_name(lang), eval_expr, (long)eres.i64, (unsigned long)eres.u64);
        return 0;
    }

    if (!file_path) {
        ccc_print_usage(lang);
        return 1;
    }

    {
        char *src_buf = NULL;
        size_t src_len = 0U;
        utility_intern_t intern;
        utility_lexer_t lex;
        utility_lexer_cfg_t lcfg;
        utility_slice_t src_slice;

        if (ccc_read_file_all(file_path, &src_buf, &src_len) != 0) {
            fprintf(stderr, "%s: cannot read '%s'\n", ccc_lang_name(lang), file_path);
            return 1;
        }
        if (utility_intern_init(&intern, 256U, 0U) != UTILITY_SUCCESS) {
            free(src_buf);
            fprintf(stderr, "%s: interner init failed\n", ccc_lang_name(lang));
            return 1;
        }

        lcfg = utility_lexer_cfg_c89();
        lcfg.flags |= UTILITY_LEX_FLAG_INTERN_IDENTS | UTILITY_LEX_FLAG_EMIT_NEWLINE;
        if (lang == CCC_LANG_ADA || lang == CCC_LANG_RUST) {
            /* Ada attribute ticks (Integer'Image) and Rust lifetimes ('a) use single quote */
            lcfg.flags &= ~UTILITY_LEX_FLAG_C_STRINGS;
            lcfg.lquote = utility_slice_from_cstr("\"");
            lcfg.rquote = utility_slice_from_cstr("\"");
        }
        src_slice.data = src_buf;
        src_slice.len = src_len;

        if (utility_lexer_init(&lex, src_slice, &lcfg, &intern) != UTILITY_SUCCESS) {
            utility_intern_destroy(&intern);
            free(src_buf);
            fprintf(stderr, "%s: lexer init failed\n", ccc_lang_name(lang));
            return 1;
        }
        ccc_configure_lexer_for_lang(&lex, lang);

        if (mode_lex) {
            utility_token_t tok;
            utility_diag_t diag;
            size_t count = 0U;
            size_t printed = 0U;

            printf("=== [%s --lex] %s (%lu bytes) ===\n",
                   ccc_lang_name(lang), file_path, (unsigned long)src_len);
            while (count < CCC_MAX_TOKENS) {
                if (utility_lexer_next(&lex, &tok, &diag) != UTILITY_SUCCESS) {
                    fprintf(stderr, "%s: lex error at %lu:%lu: %s\n",
                            ccc_lang_name(lang),
                            (unsigned long)diag.line, (unsigned long)diag.col,
                            diag.msg ? diag.msg : "error");
                    utility_intern_destroy(&intern);
                    free(src_buf);
                    return 1;
                }
                if (tok.kind == UTILITY_TOK_EOF) break;
                if (tok.kind == UTILITY_TOK_NEWLINE) continue;
                count++;
                if (lex_limit == 0U || printed < lex_limit) {
                    const char *kname = ccc_tok_kind_name(tok.kind);
                    if (tok.kind == UTILITY_TOK_IDENT && ccc_is_keyword(lang, tok.lexeme)) {
                        kname = "KEYWORD";
                    }
                    printf("  %4lu:%-3lu  %-8s",
                           (unsigned long)tok.line, (unsigned long)tok.col, kname);
                    if (tok.sym_id != UTILITY_SYM_INVALID) {
                        printf(" [sym=#%-4lu] ", (unsigned long)tok.sym_id);
                    } else {
                        printf("              ");
                    }
                    ccc_print_slice_escaped(stdout, tok.lexeme, 64U);
                    fputc('\n', stdout);
                    printed++;
                }
            }
            if (lex_limit > 0U && count > lex_limit) {
                printf("  ... (%lu more tokens omitted; total=%lu)\n",
                       (unsigned long)(count - lex_limit), (unsigned long)count);
            }
            printf("=== [%s] tokens=%lu | unique_interned_syms=%lu ===\n",
                   ccc_lang_name(lang), (unsigned long)count,
                   (unsigned long)utility_intern_count(&intern));
        } else {
            ccc_parse_unit_t unit;
            ccc_ast_node_t *cur;

            memset(&unit, 0, sizeof(unit));
            unit.lang = lang;
            unit.filename = file_path;
            if (utility_arena_init_heap(&unit.ast_arena, 0U, 0U) != UTILITY_SUCCESS) {
                utility_intern_destroy(&intern);
                free(src_buf);
                fprintf(stderr, "%s: arena init failed\n", ccc_lang_name(lang));
                return 1;
            }

            switch (lang) {
                case CCC_LANG_JAVA:    ccc_parse_java_unit(&lex, &unit, src_buf, src_len); break;
                case CCC_LANG_FORTRAN: ccc_parse_fortran_unit(&lex, &unit); break;
                case CCC_LANG_GO:      ccc_parse_go_unit(&lex, &unit); break;
                case CCC_LANG_RUST:    ccc_parse_rust_unit(&lex, &unit, src_buf, src_len); break;
                case CCC_LANG_ZIG:     ccc_parse_zig_unit(&lex, &unit); break;
                case CCC_LANG_ADA:     ccc_parse_ada_unit(&lex, &unit, src_buf, src_len); break;
                case CCC_LANG_COBOL:   ccc_parse_cobol_unit(&lex, &unit); break;
                case CCC_LANG_C89:
                case CCC_LANG_CXX:
                default:               ccc_parse_c_family_unit(&lex, &unit, src_buf, src_len); break;
            }

            printf("=== [%s --parse] %s (%lu bytes) ===\n",
                   ccc_lang_name(lang), file_path, (unsigned long)src_len);
            for (cur = unit.head; cur != NULL; cur = cur->next) {
                printf("  %4lu:%-3lu  %-10s ",
                       (unsigned long)cur->line, (unsigned long)cur->col,
                       ccc_ast_kind_name(cur->kind));
                ccc_print_slice_escaped(stdout, cur->name, 64U);
                if (cur->kind == CCC_AST_FUNC || cur->kind == CCC_AST_PROTO ||
                    cur->kind == CCC_AST_METHOD) {
                    printf(" (params=%d)", cur->param_count);
                } else if (cur->kind == CCC_AST_PP_IF && cur->has_eval) {
                    printf(" [");
                    ccc_print_slice_escaped(stdout, cur->detail, 48U);
                    printf("] => %ld", (long)cur->eval_val);
                } else if (cur->detail.len > 0U &&
                           (cur->kind == CCC_AST_INCLUDE || cur->kind == CCC_AST_EXTERN_C ||
                            cur->kind == CCC_AST_RECORD || cur->kind == CCC_AST_SECTION)) {
                    printf("  -> ");
                    ccc_print_slice_escaped(stdout, cur->detail, 64U);
                }
                fputc('\n', stdout);
            }

            if (mode_stats || unit.node_count > 0U || unit.token_count > 0U) {
                printf("=== [%s summary] tokens=%lu | keywords=%lu | idents=%lu | syms=%lu | ast_nodes=%lu | arena_bytes=%lu | errors=%lu ===\n",
                       ccc_lang_name(lang),
                       (unsigned long)unit.token_count,
                       (unsigned long)unit.kw_count,
                       (unsigned long)unit.ident_count,
                       (unsigned long)utility_intern_count(&intern),
                       (unsigned long)unit.node_count,
                       (unsigned long)utility_arena_used_bytes(&unit.ast_arena),
                       (unsigned long)unit.error_count);
            }
            utility_arena_destroy(&unit.ast_arena);
        }

        utility_intern_destroy(&intern);
        free(src_buf);
    }

    return 0;
}
