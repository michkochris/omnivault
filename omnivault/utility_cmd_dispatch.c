/******************************************************************************
- Filename:    utility_cmd_dispatch.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Tcl-Style In-Process Command Glue Implementation.
               - Interned O(1) C89 command dispatch table (`utility_interner` +
                 `utility_symbol_table`).
               - 12-rule command parser & evaluator: newline/semicolon split,
                 whitespace word split, `{...}` verbatim quoting, `"..."` with
                 `$var` and `[nested]` substitution, `#` line comments,
                 built-ins `set`, `if`/`elseif`/`else`, `while`, `proc`,
                 `return`, `expr` (bounded integer arithmetic), `concat`.
               - Hard recursion depth cap (64), zero fork(), zero -pthread,
                 zero libdl, zero <ctype.h>, zero globals, pure ANSI C89.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_cmd_dispatch.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int ucd_is_ident(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_';
}

static int ucd_is_hspace(unsigned char c) {
    return (c == ' ' || c == '\t' || c == '\r');
}

static void ucd_set_err(utility_cmd_interp_t *it, const char *msg) {
    size_t n;
    if (!it) return;
    if (!msg) { it->err_msg[0] = '\0'; return; }
    n = strlen(msg);
    if (n >= sizeof(it->err_msg)) n = sizeof(it->err_msg) - 1U;
    memcpy(it->err_msg, msg, n);
    it->err_msg[n] = '\0';
}

const char *utility_cmd_last_error(const utility_cmd_interp_t *it) {
    if (!it) return "";
    return it->err_msg;
}

static utility_slice_t ucd_dup_to_arena(utility_arena_t *a, const char *data, size_t len) {
    utility_slice_t sl;
    void *p = NULL;
    sl.data = "";
    sl.len = 0U;
    if (!a) return sl;
    if (utility_arena_alloc(a, len + 1U, &p) != UTILITY_SUCCESS || !p) return sl;
    if (len > 0U && data) memcpy(p, data, len);
    ((char *)p)[len] = '\0';
    sl.data = (const char *)p;
    sl.len = len;
    return sl;
}

utility_error_t utility_cmd_interp_init(utility_cmd_interp_t *it) {
    utility_error_t rc;
    if (!it) return UTILITY_ERROR_NULL_POINTER;
    memset(it, 0, sizeof(*it));
    it->max_depth = UTILITY_CMD_MAX_DEPTH;

    rc = utility_arena_init_heap(&it->arena, 16384U, 0U);
    if (rc != UTILITY_SUCCESS) return rc;
    rc = utility_intern_init(&it->intern, 128U, 0U);
    if (rc != UTILITY_SUCCESS) {
        utility_arena_destroy(&it->arena);
        return rc;
    }
    rc = utility_symtab_init(&it->cmd_symtab, &it->arena, 8U, 256U);
    if (rc != UTILITY_SUCCESS) {
        utility_intern_destroy(&it->intern);
        utility_arena_destroy(&it->arena);
        return rc;
    }
    return UTILITY_SUCCESS;
}

void utility_cmd_interp_destroy(utility_cmd_interp_t *it) {
    utility_u32_t i;
    if (!it) return;
    for (i = 0U; i < it->var_count; i++) {
        free(it->vars[i].val);
        it->vars[i].val = NULL;
    }
    for (i = 0U; i < it->proc_count; i++) {
        free(it->procs[i].body);
        it->procs[i].body = NULL;
    }
    utility_intern_destroy(&it->intern);
    utility_arena_destroy(&it->arena);
    memset(it, 0, sizeof(*it));
}

utility_error_t utility_cmd_register(
    utility_cmd_interp_t *it,
    const char *name,
    utility_cmd_fn_t fn,
    void *ctx
) {
    utility_sym_id_t id = UTILITY_SYM_INVALID;
    utility_sym_entry_t ent;
    utility_error_t rc;
    if (!it || !name || !fn) return UTILITY_ERROR_NULL_POINTER;
    if (it->cmd_count >= UTILITY_CMD_MAX_CMDS) return UTILITY_ERROR_SIZE_LIMIT;

    rc = utility_intern_cstr(&it->intern, name, &id);
    if (rc != UTILITY_SUCCESS) return rc;

    it->cmds[it->cmd_count].fn = fn;
    it->cmds[it->cmd_count].ctx = ctx;

    memset(&ent, 0, sizeof(ent));
    ent.sym_id = id;
    ent.ns = UTILITY_SYM_NS_ORDINARY;
    ent.kind = 1U;
    ent.user_ptr = &it->cmds[it->cmd_count];
    rc = utility_symtab_define(&it->cmd_symtab, &ent);
    if (rc != UTILITY_SUCCESS) return rc;

    it->cmd_count++;
    return UTILITY_SUCCESS;
}

static utility_error_t ucd_set_var_scoped(
    utility_cmd_interp_t *it,
    const char *name,
    utility_slice_t val,
    utility_u32_t depth
) {
    int i;
    char *copy;
    if (!it || !name) return UTILITY_ERROR_NULL_POINTER;
    copy = (char *)malloc(val.len + 1U);
    if (!copy) return UTILITY_ERROR_MEMORY_ALLOCATION;
    if (val.len > 0U && val.data) memcpy(copy, val.data, val.len);
    copy[val.len] = '\0';

    for (i = (int)it->var_count - 1; i >= 0; i--) {
        if (it->vars[i].scope_depth == depth && strcmp(it->vars[i].name, name) == 0) {
            free(it->vars[i].val);
            it->vars[i].val = copy;
            it->vars[i].len = val.len;
            return UTILITY_SUCCESS;
        }
    }
    if (it->var_count >= UTILITY_CMD_MAX_VARS) {
        free(copy);
        return UTILITY_ERROR_SIZE_LIMIT;
    }
    {
        utility_cmd_var_t *v = &it->vars[it->var_count++];
        size_t nlen = strlen(name);
        if (nlen >= sizeof(v->name)) nlen = sizeof(v->name) - 1U;
        memcpy(v->name, name, nlen);
        v->name[nlen] = '\0';
        v->val = copy;
        v->len = val.len;
        v->scope_depth = depth;
    }
    return UTILITY_SUCCESS;
}

utility_error_t utility_cmd_set_var(
    utility_cmd_interp_t *it,
    const char *name,
    utility_slice_t val
) {
    if (!it) return UTILITY_ERROR_NULL_POINTER;
    return ucd_set_var_scoped(it, name, val, it->depth);
}

int utility_cmd_get_var(
    const utility_cmd_interp_t *it,
    const char *name,
    utility_slice_t *out_val
) {
    int i;
    if (!it || !name || !out_val) return 0;
    /* Search current scope first, then global scope (depth 0) */
    for (i = (int)it->var_count - 1; i >= 0; i--) {
        if (it->vars[i].scope_depth == it->depth && strcmp(it->vars[i].name, name) == 0) {
            out_val->data = it->vars[i].val;
            out_val->len = it->vars[i].len;
            return 1;
        }
    }
    if (it->depth > 0U) {
        for (i = (int)it->var_count - 1; i >= 0; i--) {
            if (it->vars[i].scope_depth == 0U && strcmp(it->vars[i].name, name) == 0) {
                out_val->data = it->vars[i].val;
                out_val->len = it->vars[i].len;
                return 1;
            }
        }
    }
    return 0;
}

static void ucd_pop_vars_at_depth(utility_cmd_interp_t *it, utility_u32_t depth) {
    while (it->var_count > 0U && it->vars[it->var_count - 1U].scope_depth == depth) {
        free(it->vars[it->var_count - 1U].val);
        it->vars[it->var_count - 1U].val = NULL;
        it->var_count--;
    }
}

/* Simple integer expression evaluator for built-in `expr`, `if`, `while` */
static long ucd_eval_int_expr_p(const char **pp);

static void ucd_skip_sp(const char **pp) {
    while (**pp == ' ' || **pp == '\t' || **pp == '\r' || **pp == '\n') (*pp)++;
}

static long ucd_eval_primary(const char **pp) {
    long v = 0;
    ucd_skip_sp(pp);
    if (**pp == '(') {
        (*pp)++;
        v = ucd_eval_int_expr_p(pp);
        ucd_skip_sp(pp);
        if (**pp == ')') (*pp)++;
        return v;
    }
    if (**pp == '-') {
        (*pp)++;
        return -ucd_eval_primary(pp);
    }
    if (**pp == '!') {
        (*pp)++;
        return !ucd_eval_primary(pp);
    }
    {
        char *ep = NULL;
        v = strtol(*pp, &ep, 0);
        if (ep > *pp) *pp = ep;
    }
    return v;
}

static long ucd_eval_mul(const char **pp) {
    long v = ucd_eval_primary(pp);
    for (;;) {
        ucd_skip_sp(pp);
        if (**pp == '*') { (*pp)++; v *= ucd_eval_primary(pp); }
        else if (**pp == '/') { long r; (*pp)++; r = ucd_eval_primary(pp); v = (r != 0) ? (v / r) : 0; }
        else if (**pp == '%') { long r; (*pp)++; r = ucd_eval_primary(pp); v = (r != 0) ? (v % r) : 0; }
        else break;
    }
    return v;
}

static long ucd_eval_add(const char **pp) {
    long v = ucd_eval_mul(pp);
    for (;;) {
        ucd_skip_sp(pp);
        if (**pp == '+') { (*pp)++; v += ucd_eval_mul(pp); }
        else if (**pp == '-') { (*pp)++; v -= ucd_eval_mul(pp); }
        else break;
    }
    return v;
}

static long ucd_eval_cmp(const char **pp) {
    long v = ucd_eval_add(pp);
    for (;;) {
        ucd_skip_sp(pp);
        if ((*pp)[0] == '=' && (*pp)[1] == '=') { (*pp) += 2; v = (v == ucd_eval_add(pp)) ? 1 : 0; }
        else if ((*pp)[0] == '!' && (*pp)[1] == '=') { (*pp) += 2; v = (v != ucd_eval_add(pp)) ? 1 : 0; }
        else if ((*pp)[0] == '<' && (*pp)[1] == '=') { (*pp) += 2; v = (v <= ucd_eval_add(pp)) ? 1 : 0; }
        else if ((*pp)[0] == '>' && (*pp)[1] == '=') { (*pp) += 2; v = (v >= ucd_eval_add(pp)) ? 1 : 0; }
        else if ((*pp)[0] == '<') { (*pp)++; v = (v < ucd_eval_add(pp)) ? 1 : 0; }
        else if ((*pp)[0] == '>') { (*pp)++; v = (v > ucd_eval_add(pp)) ? 1 : 0; }
        else break;
    }
    return v;
}

static long ucd_eval_int_expr_p(const char **pp) {
    long v = ucd_eval_cmp(pp);
    for (;;) {
        ucd_skip_sp(pp);
        if ((*pp)[0] == '&' && (*pp)[1] == '&') { long r; (*pp) += 2; r = ucd_eval_cmp(pp); v = (v && r) ? 1 : 0; }
        else if ((*pp)[0] == '|' && (*pp)[1] == '|') { long r; (*pp) += 2; r = ucd_eval_cmp(pp); v = (v || r) ? 1 : 0; }
        else break;
    }
    return v;
}

static utility_error_t ucd_eval_inner(
    utility_cmd_interp_t *it,
    const char *script,
    size_t script_len,
    utility_arena_t *out_arena,
    utility_slice_t *out_result
);

static utility_error_t ucd_subst_text(
    utility_cmd_interp_t *it,
    const char *src,
    size_t len,
    utility_arena_t *scratch,
    utility_slice_t *out_sl
) {
    char *buf;
    size_t cap = len + 64U;
    size_t olen = 0U;
    size_t pos = 0U;

    buf = (char *)malloc(cap);
    if (!buf) return UTILITY_ERROR_MEMORY_ALLOCATION;

    while (pos < len) {
        char c = src[pos];
        if (c == '\\' && pos + 1U < len) {
            char nxt = src[pos + 1U];
            char rep = nxt;
            if (nxt == 'n') rep = '\n';
            else if (nxt == 't') rep = '\t';
            else if (nxt == 'r') rep = '\r';
            if (olen + 2U >= cap) {
                cap *= 2U;
                buf = (char *)realloc(buf, cap);
                if (!buf) return UTILITY_ERROR_MEMORY_ALLOCATION;
            }
            buf[olen++] = rep;
            pos += 2U;
            continue;
        }
        if (c == '$') {
            char vname[64];
            size_t vnlen = 0U;
            utility_slice_t vv;
            pos++;
            if (pos < len && src[pos] == '{') {
                pos++;
                while (pos < len && src[pos] != '}') {
                    if (vnlen + 1U < sizeof(vname)) vname[vnlen++] = src[pos];
                    pos++;
                }
                if (pos < len && src[pos] == '}') pos++;
            } else {
                while (pos < len && ucd_is_ident((unsigned char)src[pos])) {
                    if (vnlen + 1U < sizeof(vname)) vname[vnlen++] = src[pos];
                    pos++;
                }
            }
            vname[vnlen] = '\0';
            if (vnlen == 0U) {
                if (olen + 2U >= cap) { cap *= 2U; buf = (char *)realloc(buf, cap); if (!buf) return UTILITY_ERROR_MEMORY_ALLOCATION; }
                buf[olen++] = '$';
                continue;
            }
            if (!utility_cmd_get_var(it, vname, &vv)) {
                free(buf);
                ucd_set_err(it, "undefined variable in $subst");
                return UTILITY_ERROR_INVALID_INPUT;
            }
            while (olen + vv.len + 2U >= cap) {
                cap *= 2U;
                buf = (char *)realloc(buf, cap);
                if (!buf) return UTILITY_ERROR_MEMORY_ALLOCATION;
            }
            if (vv.len > 0U) memcpy(buf + olen, vv.data, vv.len);
            olen += vv.len;
            continue;
        }
        if (c == '[') {
            size_t start = ++pos;
            int br_depth = 1;
            int brace_depth = 0;
            utility_slice_t sub_res;
            utility_error_t rc;
            while (pos < len && br_depth > 0) {
                char sc = src[pos];
                if (sc == '\\' && pos + 1U < len) { pos += 2U; continue; }
                if (sc == '{') brace_depth++;
                else if (sc == '}' && brace_depth > 0) brace_depth--;
                else if (brace_depth == 0) {
                    if (sc == '[') br_depth++;
                    else if (sc == ']') br_depth--;
                }
                if (br_depth > 0) pos++;
            }
            if (br_depth != 0) {
                free(buf);
                ucd_set_err(it, "unmatched '[' in command substitution");
                return UTILITY_ERROR_INVALID_INPUT;
            }
            memset(&sub_res, 0, sizeof(sub_res));
            rc = ucd_eval_inner(it, src + start, pos - start, scratch, &sub_res);
            pos++; /* consume ']' */
            if (rc != UTILITY_SUCCESS) {
                free(buf);
                return rc;
            }
            while (olen + sub_res.len + 2U >= cap) {
                cap *= 2U;
                buf = (char *)realloc(buf, cap);
                if (!buf) return UTILITY_ERROR_MEMORY_ALLOCATION;
            }
            if (sub_res.len > 0U) memcpy(buf + olen, sub_res.data, sub_res.len);
            olen += sub_res.len;
            continue;
        }
        if (olen + 2U >= cap) {
            cap *= 2U;
            buf = (char *)realloc(buf, cap);
            if (!buf) return UTILITY_ERROR_MEMORY_ALLOCATION;
        }
        buf[olen++] = c;
        pos++;
    }

    *out_sl = ucd_dup_to_arena(scratch, buf, olen);
    free(buf);
    return UTILITY_SUCCESS;
}

static long ucd_eval_cond(utility_cmd_interp_t *it, utility_slice_t cond_sl, utility_arena_t *scratch, utility_error_t *out_rc) {
    utility_slice_t exp_sl;
    const char *p;
    *out_rc = ucd_subst_text(it, cond_sl.data ? cond_sl.data : "", cond_sl.len, scratch, &exp_sl);
    if (*out_rc != UTILITY_SUCCESS) return 0;
    p = exp_sl.data ? exp_sl.data : "";
    return ucd_eval_int_expr_p(&p);
}

static utility_error_t ucd_dispatch_cmd(
    utility_cmd_interp_t *it,
    size_t argc,
    const utility_slice_t *argv,
    utility_arena_t *out_arena,
    utility_slice_t *out_result
) {
    if (argc == 0U) {
        *out_result = ucd_dup_to_arena(out_arena, "", 0U);
        return UTILITY_SUCCESS;
    }

    /* Built-in: set var ?val? */
    if (utility_slice_eq_cstr(argv[0], "set")) {
        char vname[64];
        size_t n;
        if (argc < 2U || argc > 3U) { ucd_set_err(it, "set expects 1 or 2 args"); return UTILITY_ERROR_INVALID_INPUT; }
        n = (argv[1].len < 63U) ? argv[1].len : 63U;
        memcpy(vname, argv[1].data, n);
        vname[n] = '\0';
        if (argc == 2U) {
            utility_slice_t vv;
            if (!utility_cmd_get_var(it, vname, &vv)) {
                ucd_set_err(it, "set: undefined variable");
                return UTILITY_ERROR_INVALID_INPUT;
            }
            *out_result = ucd_dup_to_arena(out_arena, vv.data, vv.len);
            return UTILITY_SUCCESS;
        }
        {
            utility_error_t rc = utility_cmd_set_var(it, vname, argv[2]);
            if (rc != UTILITY_SUCCESS) return rc;
            *out_result = ucd_dup_to_arena(out_arena, argv[2].data, argv[2].len);
            return UTILITY_SUCCESS;
        }
    }

    /* Built-in: expr <tokens...> */
    if (utility_slice_eq_cstr(argv[0], "expr")) {
        char ebuf[512];
        size_t elen = 0U, i;
        utility_slice_t sub;
        utility_error_t rc;
        const char *p;
        long val;
        char nbuf[64];

        for (i = 1U; i < argc; i++) {
            if (i > 1U && elen + 1U < sizeof(ebuf)) ebuf[elen++] = ' ';
            if (elen + argv[i].len + 1U < sizeof(ebuf)) {
                memcpy(ebuf + elen, argv[i].data, argv[i].len);
                elen += argv[i].len;
            }
        }
        ebuf[elen] = '\0';
        rc = ucd_subst_text(it, ebuf, elen, out_arena, &sub);
        if (rc != UTILITY_SUCCESS) return rc;
        p = sub.data ? sub.data : "";
        val = ucd_eval_int_expr_p(&p);
        sprintf(nbuf, "%ld", val);
        *out_result = ucd_dup_to_arena(out_arena, nbuf, strlen(nbuf));
        return UTILITY_SUCCESS;
    }

    /* Built-in: if cond body ?elseif cond body...? ?else body? */
    if (utility_slice_eq_cstr(argv[0], "if")) {
        size_t i = 1U;
        while (i + 1U < argc) {
            utility_error_t rc = UTILITY_SUCCESS;
            long cv = ucd_eval_cond(it, argv[i], out_arena, &rc);
            if (rc != UTILITY_SUCCESS) return rc;
            i++;
            if (i < argc && utility_slice_eq_cstr(argv[i], "then")) i++;
            if (i >= argc) { ucd_set_err(it, "if: missing body"); return UTILITY_ERROR_INVALID_INPUT; }
            if (cv != 0) {
                return ucd_eval_inner(it, argv[i].data, argv[i].len, out_arena, out_result);
            }
            i++;
            if (i < argc && utility_slice_eq_cstr(argv[i], "elseif")) {
                i++;
                continue;
            }
            if (i < argc && utility_slice_eq_cstr(argv[i], "else")) {
                i++;
                if (i < argc) {
                    return ucd_eval_inner(it, argv[i].data, argv[i].len, out_arena, out_result);
                }
            }
            break;
        }
        *out_result = ucd_dup_to_arena(out_arena, "", 0U);
        return UTILITY_SUCCESS;
    }

    /* Built-in: while cond body */
    if (utility_slice_eq_cstr(argv[0], "while")) {
        utility_u32_t iters = 0U;
        if (argc != 3U) { ucd_set_err(it, "while expects cond and body"); return UTILITY_ERROR_INVALID_INPUT; }
        *out_result = ucd_dup_to_arena(out_arena, "", 0U);
        while (iters++ < 100000U) {
            utility_error_t rc = UTILITY_SUCCESS;
            long cv = ucd_eval_cond(it, argv[1], out_arena, &rc);
            if (rc != UTILITY_SUCCESS) return rc;
            if (cv == 0) break;
            rc = ucd_eval_inner(it, argv[2].data, argv[2].len, out_arena, out_result);
            if (rc != UTILITY_SUCCESS) return rc;
            if (it->returning) break;
        }
        return UTILITY_SUCCESS;
    }

    /* Built-in: proc name args body */
    if (utility_slice_eq_cstr(argv[0], "proc")) {
        utility_cmd_proc_t *pr;
        size_t p = 0U, nlen;
        if (argc != 4U) { ucd_set_err(it, "proc expects name, args, body"); return UTILITY_ERROR_INVALID_INPUT; }
        if (it->proc_count >= UTILITY_CMD_MAX_PROCS) return UTILITY_ERROR_SIZE_LIMIT;
        pr = &it->procs[it->proc_count];
        memset(pr, 0, sizeof(*pr));
        nlen = (argv[1].len < 63U) ? argv[1].len : 63U;
        memcpy(pr->name, argv[1].data, nlen);
        pr->name[nlen] = '\0';
        /* Parse whitespace-separated parameter list */
        while (p < argv[2].len) {
            size_t st, pl;
            while (p < argv[2].len && (ucd_is_hspace((unsigned char)argv[2].data[p]) || argv[2].data[p] == '\n')) p++;
            if (p >= argv[2].len) break;
            st = p;
            while (p < argv[2].len && !ucd_is_hspace((unsigned char)argv[2].data[p]) && argv[2].data[p] != '\n') p++;
            pl = p - st;
            if (pl > 0U && pr->param_count < 16U) {
                size_t cl = (pl < 63U) ? pl : 63U;
                memcpy(pr->params[pr->param_count], argv[2].data + st, cl);
                pr->params[pr->param_count][cl] = '\0';
                pr->param_count++;
            }
        }
        pr->body = (char *)malloc(argv[3].len + 1U);
        if (!pr->body) return UTILITY_ERROR_MEMORY_ALLOCATION;
        if (argv[3].len > 0U) memcpy(pr->body, argv[3].data, argv[3].len);
        pr->body[argv[3].len] = '\0';
        pr->body_len = argv[3].len;
        it->proc_count++;
        *out_result = ucd_dup_to_arena(out_arena, "", 0U);
        return UTILITY_SUCCESS;
    }

    /* Built-in: return ?val? */
    if (utility_slice_eq_cstr(argv[0], "return")) {
        if (argc >= 2U) {
            *out_result = ucd_dup_to_arena(out_arena, argv[1].data, argv[1].len);
        } else {
            *out_result = ucd_dup_to_arena(out_arena, "", 0U);
        }
        it->returning = 1;
        return UTILITY_SUCCESS;
    }

    /* Built-in: concat args... */
    if (utility_slice_eq_cstr(argv[0], "concat")) {
        char buf[1024];
        size_t blen = 0U, i;
        for (i = 1U; i < argc; i++) {
            if (blen + argv[i].len + 1U < sizeof(buf)) {
                memcpy(buf + blen, argv[i].data, argv[i].len);
                blen += argv[i].len;
            }
        }
        *out_result = ucd_dup_to_arena(out_arena, buf, blen);
        return UTILITY_SUCCESS;
    }

    /* Check user-defined procs */
    {
        utility_u32_t i;
        for (i = 0U; i < it->proc_count; i++) {
            if (utility_slice_eq_cstr(argv[0], it->procs[i].name)) {
                const utility_cmd_proc_t *pr = &it->procs[i];
                utility_u32_t k;
                utility_error_t rc;
                if (argc - 1U != (size_t)pr->param_count) {
                    ucd_set_err(it, "proc arity mismatch");
                    return UTILITY_ERROR_INVALID_INPUT;
                }
                if (it->depth + 1U > it->max_depth) {
                    ucd_set_err(it, "recursion depth limit exceeded");
                    return UTILITY_ERROR_SIZE_LIMIT;
                }
                it->depth++;
                for (k = 0U; k < pr->param_count; k++) {
                    rc = ucd_set_var_scoped(it, pr->params[k], argv[k + 1U], it->depth);
                    if (rc != UTILITY_SUCCESS) {
                        ucd_pop_vars_at_depth(it, it->depth);
                        it->depth--;
                        return rc;
                    }
                }
                rc = ucd_eval_inner(it, pr->body, pr->body_len, out_arena, out_result);
                it->returning = 0;
                ucd_pop_vars_at_depth(it, it->depth);
                it->depth--;
                return rc;
            }
        }
    }

    /* O(1) interned C89 command lookup */
    {
        utility_sym_id_t id = UTILITY_SYM_INVALID;
        utility_sym_entry_t ent;
        if (utility_intern_find(&it->intern, argv[0], &id, NULL) &&
            utility_symtab_lookup(&it->cmd_symtab, id, UTILITY_SYM_NS_ORDINARY, &ent) &&
            ent.user_ptr != NULL) {
            const utility_cmd_entry_t *ce = (const utility_cmd_entry_t *)ent.user_ptr;
            int cret = ce->fn(ce->ctx, argc, argv, out_arena, out_result);
            if (cret != 0) {
                ucd_set_err(it, "C command returned error");
                return UTILITY_ERROR_INVALID_INPUT;
            }
            return UTILITY_SUCCESS;
        }
    }

    ucd_set_err(it, "unknown command");
    return UTILITY_ERROR_INVALID_INPUT;
}

static utility_error_t ucd_eval_inner(
    utility_cmd_interp_t *it,
    const char *script,
    size_t script_len,
    utility_arena_t *out_arena,
    utility_slice_t *out_result
) {
    size_t pos = 0U;
    utility_slice_t last_res;

    if (it->depth > it->max_depth) {
        ucd_set_err(it, "recursion depth limit exceeded");
        return UTILITY_ERROR_SIZE_LIMIT;
    }

    last_res = ucd_dup_to_arena(out_arena, "", 0U);

    while (pos < script_len && !it->returning) {
        utility_slice_t argv[UTILITY_CMD_MAX_ARGS];
        size_t argc = 0U;

        /* Skip leading blank lines, semicolons, and '#' comments */
        while (pos < script_len) {
            while (pos < script_len && (ucd_is_hspace((unsigned char)script[pos]) || script[pos] == '\n' || script[pos] == ';')) {
                pos++;
            }
            if (pos < script_len && script[pos] == '#') {
                while (pos < script_len && script[pos] != '\n') pos++;
                continue;
            }
            break;
        }
        if (pos >= script_len) break;

        /* Collect words for this command until newline / ';' / EOF */
        while (pos < script_len) {
            while (pos < script_len && ucd_is_hspace((unsigned char)script[pos])) pos++;
            if (pos >= script_len || script[pos] == '\n' || script[pos] == ';') {
                if (pos < script_len) pos++;
                break;
            }
            if (argc >= UTILITY_CMD_MAX_ARGS) {
                ucd_set_err(it, "too many command arguments");
                return UTILITY_ERROR_SIZE_LIMIT;
            }

            if (script[pos] == '{') {
                /* Verbatim brace-quoted word (zero substitution) */
                size_t start = ++pos;
                int bdepth = 1;
                while (pos < script_len && bdepth > 0) {
                    if (script[pos] == '\\' && pos + 1U < script_len) { pos += 2U; continue; }
                    if (script[pos] == '{') bdepth++;
                    else if (script[pos] == '}') bdepth--;
                    if (bdepth > 0) pos++;
                }
                if (bdepth != 0) {
                    ucd_set_err(it, "unterminated '{' word");
                    return UTILITY_ERROR_INVALID_INPUT;
                }
                argv[argc++] = ucd_dup_to_arena(out_arena, script + start, pos - start);
                pos++; /* consume '}' */
            } else if (script[pos] == '"') {
                /* Double-quoted word with $var and [cmd] substitution */
                size_t start = ++pos;
                utility_error_t rc;
                while (pos < script_len && script[pos] != '"') {
                    if (script[pos] == '\\' && pos + 1U < script_len) { pos += 2U; continue; }
                    pos++;
                }
                if (pos >= script_len) {
                    ucd_set_err(it, "unterminated '\"' string");
                    return UTILITY_ERROR_INVALID_INPUT;
                }
                rc = ucd_subst_text(it, script + start, pos - start, out_arena, &argv[argc]);
                if (rc != UTILITY_SUCCESS) return rc;
                argc++;
                pos++; /* consume '"' */
            } else {
                /* Bare word (tracks nested [...] brackets) */
                size_t start = pos;
                int br = 0;
                utility_error_t rc;
                while (pos < script_len) {
                    char c = script[pos];
                    if (c == '\\' && pos + 1U < script_len) { pos += 2U; continue; }
                    if (c == '[') br++;
                    else if (c == ']' && br > 0) br--;
                    else if (br == 0 && (ucd_is_hspace((unsigned char)c) || c == '\n' || c == ';')) break;
                    pos++;
                }
                rc = ucd_subst_text(it, script + start, pos - start, out_arena, &argv[argc]);
                if (rc != UTILITY_SUCCESS) return rc;
                argc++;
            }
        }

        if (argc > 0U) {
            utility_error_t rc = ucd_dispatch_cmd(it, argc, argv, out_arena, &last_res);
            if (rc != UTILITY_SUCCESS) return rc;
        }
    }

    *out_result = last_res;
    return UTILITY_SUCCESS;
}

utility_error_t utility_cmd_eval(
    utility_cmd_interp_t *it,
    const char *script,
    size_t script_len,
    utility_arena_t *out_arena,
    utility_slice_t *out_result
) {
    if (!it || !script || !out_arena || !out_result) return UTILITY_ERROR_NULL_POINTER;
    it->err_msg[0] = '\0';
    it->returning = 0;
    return ucd_eval_inner(it, script, script_len, out_arena, out_result);
}
