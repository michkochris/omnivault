/******************************************************************************
- Filename:    utility_regex.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-29
- Description: Layer 0 Gen 2 Bounded Pike VM (Thompson NFA) Regex Engine
               Implementation (Pure ANSI C89, Zero Direct Heap, Zero I/O,
               Zero <ctype.h>).
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_regex.h"

/* ============================================================================
 * Internal Opcodes & ASCII Helpers (Zero <ctype.h>)
 * ============================================================================ */

enum {
    RE_OP_CHAR = 0,
    RE_OP_CHAR_ICASE = 1,
    RE_OP_CLASS = 2,
    RE_OP_ANY = 3,
    RE_OP_SPLIT = 4,
    RE_OP_JMP = 5,
    RE_OP_SAVE = 6,
    RE_OP_ASSERT_BOL = 7,
    RE_OP_ASSERT_EOL = 8,
    RE_OP_ASSERT_WB = 9,
    RE_OP_ASSERT_NWB = 10,
    RE_OP_MATCH = 11
};

enum {
    RE_EPS_PC = 0,
    RE_EPS_UNDO = 1
};

#define RE_UNSET_POS ((size_t)-1)

static unsigned char re_ascii_lower(unsigned char c) {
    if (c >= (unsigned char)'A' && c <= (unsigned char)'Z') {
        return (unsigned char)(c + (unsigned char)('a' - 'A'));
    }
    return c;
}

static int re_is_word_byte(unsigned char c) {
    if ((c >= (unsigned char)'A' && c <= (unsigned char)'Z') ||
        (c >= (unsigned char)'a' && c <= (unsigned char)'z') ||
        (c >= (unsigned char)'0' && c <= (unsigned char)'9') ||
        c == (unsigned char)'_') {
        return 1;
    }
    return 0;
}

static int re_is_digit(unsigned char c) {
    return (c >= (unsigned char)'0' && c <= (unsigned char)'9') ? 1 : 0;
}

static int re_is_space(unsigned char c) {
    return (c == (unsigned char)' '  ||
            c == (unsigned char)'\t' ||
            c == (unsigned char)'\n' ||
            c == (unsigned char)'\r' ||
            c == (unsigned char)'\v' ||
            c == (unsigned char)'\f') ? 1 : 0;
}

static void re_bitmap_set(unsigned char bm[32], unsigned char c) {
    bm[c >> 3] = (unsigned char)(bm[c >> 3] | (unsigned char)(1U << (c & 7U)));
}

static int re_bitmap_test(const unsigned char bm[32], unsigned char c) {
    return ((bm[c >> 3] & (unsigned char)(1U << (c & 7U))) != 0U) ? 1 : 0;
}

static void re_bitmap_set_icase(unsigned char bm[32], unsigned char c, int icase) {
    re_bitmap_set(bm, c);
    if (icase != 0) {
        if (c >= (unsigned char)'A' && c <= (unsigned char)'Z') {
            re_bitmap_set(bm, (unsigned char)(c + (unsigned char)('a' - 'A')));
        } else if (c >= (unsigned char)'a' && c <= (unsigned char)'z') {
            re_bitmap_set(bm, (unsigned char)(c - (unsigned char)('a' - 'A')));
        }
    }
}

static void re_bitmap_add_shorthand(unsigned char bm[32], unsigned char code) {
    unsigned int b;
    for (b = 0U; b < 256U; ++b) {
        unsigned char c = (unsigned char)b;
        int match = 0;
        if (code == (unsigned char)'d') {
            match = re_is_digit(c);
        } else if (code == (unsigned char)'D') {
            match = !re_is_digit(c);
        } else if (code == (unsigned char)'w') {
            match = re_is_word_byte(c);
        } else if (code == (unsigned char)'W') {
            match = !re_is_word_byte(c);
        } else if (code == (unsigned char)'s') {
            match = re_is_space(c);
        } else if (code == (unsigned char)'S') {
            match = !re_is_space(c);
        }
        if (match != 0) {
            re_bitmap_set(bm, c);
        }
    }
}

static int re_is_shorthand_code(unsigned char c) {
    return (c == (unsigned char)'d' || c == (unsigned char)'D' ||
            c == (unsigned char)'w' || c == (unsigned char)'W' ||
            c == (unsigned char)'s' || c == (unsigned char)'S') ? 1 : 0;
}

static unsigned char re_escape_char(unsigned char c) {
    if (c == (unsigned char)'n') return (unsigned char)'\n';
    if (c == (unsigned char)'r') return (unsigned char)'\r';
    if (c == (unsigned char)'t') return (unsigned char)'\t';
    if (c == (unsigned char)'v') return (unsigned char)'\v';
    if (c == (unsigned char)'f') return (unsigned char)'\f';
    return c;
}

/* ============================================================================
 * Recursive-Descent ERE Compiler (Bounded Depth & Bytecode Cap)
 * ============================================================================ */

typedef struct {
    utility_slice_t      pat;
    size_t               pos;
    utility_u32_t        flags;
    size_t               depth;
    size_t               capture_count;
    utility_regex_insn_t insns[UTILITY_REGEX_MAX_INSNS];
    size_t               insn_count;
    unsigned char        classes[UTILITY_REGEX_MAX_CLASSES * 32U];
    size_t               class_count;
    utility_diag_t      *diag;
} re_compiler_t;

static utility_error_t comp_err(
    re_compiler_t *c,
    utility_error_t code,
    const char *msg
) {
    utility_diag_set(c->diag, code, 1U, c->pos + 1U, c->pos, msg);
    return code;
}

static utility_error_t comp_emit(
    re_compiler_t *c,
    unsigned char op,
    unsigned char ch,
    utility_u16_t class_idx,
    utility_u32_t x,
    utility_u32_t y,
    size_t *out_pc
) {
    utility_regex_insn_t *in;
    if (c->insn_count >= UTILITY_REGEX_MAX_INSNS) {
        return comp_err(c, UTILITY_ERR_SEC_BOMB_CAP, "regex bytecode instruction cap exceeded");
    }
    in = &c->insns[c->insn_count];
    in->op = op;
    in->ch = ch;
    in->class_idx = class_idx;
    in->x = x;
    in->y = y;
    if (out_pc != NULL) {
        *out_pc = c->insn_count;
    }
    c->insn_count += 1U;
    return UTILITY_SUCCESS;
}

static utility_error_t comp_add_class(
    re_compiler_t *c,
    const unsigned char bm[32],
    utility_u16_t *out_idx
) {
    if (c->class_count >= UTILITY_REGEX_MAX_CLASSES) {
        return comp_err(c, UTILITY_ERR_SEC_BOMB_CAP, "regex character class cap exceeded");
    }
    memcpy(c->classes + (c->class_count * 32U), bm, 32U);
    *out_idx = (utility_u16_t)c->class_count;
    c->class_count += 1U;
    return UTILITY_SUCCESS;
}

/* Shift instructions in [start .. insn_count) right by 1, relocating internal targets. */
static utility_error_t comp_shift_right_one(re_compiler_t *c, size_t start) {
    size_t i;
    size_t old_end = c->insn_count;
    if (c->insn_count >= UTILITY_REGEX_MAX_INSNS) {
        return comp_err(c, UTILITY_ERR_SEC_BOMB_CAP, "regex bytecode instruction cap exceeded");
    }
    for (i = old_end; i > start; --i) {
        utility_regex_insn_t in = c->insns[i - 1U];
        if (in.op == RE_OP_JMP || in.op == RE_OP_SPLIT) {
            if ((size_t)in.x >= start && (size_t)in.x <= old_end) {
                in.x += 1U;
            }
            if (in.op == RE_OP_SPLIT && (size_t)in.y >= start && (size_t)in.y <= old_end) {
                in.y += 1U;
            }
        }
        c->insns[i] = in;
    }
    c->insn_count += 1U;
    return UTILITY_SUCCESS;
}

/* Clone [src_start .. src_start + src_len) to end of bytecode, relocating internal targets. */
static utility_error_t comp_clone_range(
    re_compiler_t *c,
    size_t src_start,
    size_t src_len
) {
    size_t dst_start = c->insn_count;
    size_t i;
    if (src_len == 0U) {
        return UTILITY_SUCCESS;
    }
    if (src_len > UTILITY_REGEX_MAX_INSNS || c->insn_count > UTILITY_REGEX_MAX_INSNS - src_len) {
        return comp_err(c, UTILITY_ERR_SEC_BOMB_CAP, "regex quantifier expansion exceeded bytecode cap");
    }
    for (i = 0U; i < src_len; ++i) {
        utility_regex_insn_t in = c->insns[src_start + i];
        if (in.op == RE_OP_JMP || in.op == RE_OP_SPLIT) {
            if ((size_t)in.x >= src_start && (size_t)in.x <= src_start + src_len) {
                in.x = (utility_u32_t)((size_t)in.x - src_start + dst_start);
            }
            if (in.op == RE_OP_SPLIT &&
                (size_t)in.y >= src_start && (size_t)in.y <= src_start + src_len) {
                in.y = (utility_u32_t)((size_t)in.y - src_start + dst_start);
            }
        }
        c->insns[dst_start + i] = in;
    }
    c->insn_count += src_len;
    return UTILITY_SUCCESS;
}

static utility_error_t comp_parse_alt(re_compiler_t *c);

static utility_error_t comp_parse_class(re_compiler_t *c) {
    unsigned char bm[32];
    int negated = 0;
    int first = 1;
    int closed = 0;
    int icase = ((c->flags & UTILITY_REGEX_ICASE) != 0U) ? 1 : 0;
    utility_u16_t cidx = 0U;
    utility_error_t err;

    memset(bm, 0, sizeof(bm));
    c->pos += 1U; /* consume '[' */

    if (c->pos < c->pat.len && (unsigned char)c->pat.data[c->pos] == (unsigned char)'^') {
        negated = 1;
        c->pos += 1U;
    }

    while (c->pos < c->pat.len) {
        unsigned char ch = (unsigned char)c->pat.data[c->pos];
        int is_shorthand = 0;
        unsigned char item_byte = 0U;

        if (ch == (unsigned char)']' && !first) {
            c->pos += 1U;
            closed = 1;
            break;
        }
        first = 0;

        if (ch == (unsigned char)'\\') {
            c->pos += 1U;
            if (c->pos >= c->pat.len) {
                return comp_err(c, UTILITY_ERROR_INVALID_INPUT, "unterminated escape in character class");
            }
            ch = (unsigned char)c->pat.data[c->pos++];
            if (re_is_shorthand_code(ch)) {
                is_shorthand = 1;
                re_bitmap_add_shorthand(bm, ch);
            } else {
                item_byte = re_escape_char(ch);
            }
        } else {
            item_byte = ch;
            c->pos += 1U;
        }

        /* Check for range `a-z` (only when '-' is NOT immediately before ']') */
        if (c->pos + 1U < c->pat.len &&
            (unsigned char)c->pat.data[c->pos] == (unsigned char)'-' &&
            (unsigned char)c->pat.data[c->pos + 1U] != (unsigned char)']') {
            unsigned char end_byte;
            unsigned int b;

            if (is_shorthand != 0) {
                return comp_err(c, UTILITY_ERROR_INVALID_INPUT, "shorthand class cannot start a range");
            }
            c->pos += 1U; /* consume '-' */
            end_byte = (unsigned char)c->pat.data[c->pos++];
            if (end_byte == (unsigned char)'\\') {
                if (c->pos >= c->pat.len) {
                    return comp_err(c, UTILITY_ERROR_INVALID_INPUT, "unterminated escape in range end");
                }
                end_byte = (unsigned char)c->pat.data[c->pos++];
                if (re_is_shorthand_code(end_byte)) {
                    return comp_err(c, UTILITY_ERROR_INVALID_INPUT, "shorthand class cannot end a range");
                }
                end_byte = re_escape_char(end_byte);
            }
            if (end_byte < item_byte) {
                return comp_err(c, UTILITY_ERROR_INVALID_INPUT, "reversed character class range");
            }
            for (b = (unsigned int)item_byte; b <= (unsigned int)end_byte; ++b) {
                re_bitmap_set_icase(bm, (unsigned char)b, icase);
            }
        } else if (is_shorthand == 0) {
            re_bitmap_set_icase(bm, item_byte, icase);
        }
    }

    if (!closed) {
        return comp_err(c, UTILITY_ERROR_INVALID_INPUT, "unterminated character class");
    }

    if (negated != 0) {
        size_t i;
        /* Negated class [^...] matches '\n' regardless of DOTALL (POSIX ERE) */
        for (i = 0U; i < 32U; ++i) {
            bm[i] = (unsigned char)(~bm[i]);
        }
    }

    err = comp_add_class(c, bm, &cidx);
    if (err != UTILITY_SUCCESS) {
        return err;
    }
    return comp_emit(c, RE_OP_CLASS, 0U, cidx, 0U, 0U, NULL);
}

static utility_error_t comp_parse_uint(re_compiler_t *c, size_t *out_val) {
    size_t val = 0U;
    int saw_digit = 0;

    while (c->pos < c->pat.len && re_is_digit((unsigned char)c->pat.data[c->pos])) {
        unsigned char d = (unsigned char)(c->pat.data[c->pos] - '0');
        saw_digit = 1;
        if (val > UTILITY_REGEX_MAX_INSNS) {
            return comp_err(c, UTILITY_ERR_SEC_BOMB_CAP, "quantifier count overflow");
        }
        val = val * 10U + (size_t)d;
        if (val > UTILITY_REGEX_MAX_INSNS) {
            return comp_err(c, UTILITY_ERR_SEC_BOMB_CAP, "quantifier count exceeds bytecode cap");
        }
        c->pos += 1U;
    }
    if (!saw_digit) {
        return comp_err(c, UTILITY_ERROR_INVALID_INPUT, "expected integer in quantifier");
    }
    *out_val = val;
    return UTILITY_SUCCESS;
}

static utility_error_t comp_parse_atom(re_compiler_t *c) {
    unsigned char ch;
    utility_error_t err;

    if (c->pos >= c->pat.len) {
        return comp_err(c, UTILITY_ERROR_INVALID_INPUT, "unexpected end of pattern");
    }
    ch = (unsigned char)c->pat.data[c->pos];

    if (ch == (unsigned char)'(') {
        int non_cap = 0;
        size_t group_id = 0U;
        int emit_save = 0;

        if (c->depth >= UTILITY_REGEX_MAX_PARSE_DEPTH) {
            return comp_err(c, UTILITY_ERR_SEC_BOMB_CAP, "regex nesting depth cap exceeded");
        }
        c->pos += 1U;
        if (c->pos + 1U < c->pat.len &&
            (unsigned char)c->pat.data[c->pos] == (unsigned char)'?' &&
            (unsigned char)c->pat.data[c->pos + 1U] == (unsigned char)':') {
            non_cap = 1;
            c->pos += 2U;
        }
        if (non_cap == 0) {
            if (c->capture_count >= UTILITY_REGEX_MAX_CAPTURE_GROUPS) {
                return comp_err(c, UTILITY_ERR_SEC_BOMB_CAP, "regex capture group cap (15) exceeded");
            }
            c->capture_count += 1U;
            group_id = c->capture_count;
            emit_save = ((c->flags & UTILITY_REGEX_NOSUB) == 0U) ? 1 : 0;
            if (emit_save != 0) {
                err = comp_emit(c, RE_OP_SAVE, (unsigned char)(group_id * 2U), 0U, 0U, 0U, NULL);
                if (err != UTILITY_SUCCESS) {
                    return err;
                }
            }
        }

        c->depth += 1U;
        err = comp_parse_alt(c);
        c->depth -= 1U;
        if (err != UTILITY_SUCCESS) {
            return err;
        }
        if (c->pos >= c->pat.len || (unsigned char)c->pat.data[c->pos] != (unsigned char)')') {
            return comp_err(c, UTILITY_ERROR_INVALID_INPUT, "unclosed group parenthesis");
        }
        c->pos += 1U;

        if (emit_save != 0) {
            err = comp_emit(c, RE_OP_SAVE, (unsigned char)(group_id * 2U + 1U), 0U, 0U, 0U, NULL);
            if (err != UTILITY_SUCCESS) {
                return err;
            }
        }
        return UTILITY_SUCCESS;
    }

    if (ch == (unsigned char)'[') {
        return comp_parse_class(c);
    }
    if (ch == (unsigned char)'.') {
        c->pos += 1U;
        return comp_emit(c, RE_OP_ANY, 0U, 0U, 0U, 0U, NULL);
    }
    if (ch == (unsigned char)'^') {
        c->pos += 1U;
        return comp_emit(c, RE_OP_ASSERT_BOL, 0U, 0U, 0U, 0U, NULL);
    }
    if (ch == (unsigned char)'$') {
        c->pos += 1U;
        return comp_emit(c, RE_OP_ASSERT_EOL, 0U, 0U, 0U, 0U, NULL);
    }
    if (ch == (unsigned char)'*' || ch == (unsigned char)'+' ||
        ch == (unsigned char)'?' || ch == (unsigned char)'{') {
        return comp_err(c, UTILITY_ERROR_INVALID_INPUT, "nothing to repeat before quantifier");
    }

    if (ch == (unsigned char)'\\') {
        unsigned char esc;
        c->pos += 1U;
        if (c->pos >= c->pat.len) {
            return comp_err(c, UTILITY_ERROR_INVALID_INPUT, "trailing backslash in regex");
        }
        esc = (unsigned char)c->pat.data[c->pos++];
        if (esc == (unsigned char)'b') {
            return comp_emit(c, RE_OP_ASSERT_WB, 0U, 0U, 0U, 0U, NULL);
        }
        if (esc == (unsigned char)'B') {
            return comp_emit(c, RE_OP_ASSERT_NWB, 0U, 0U, 0U, 0U, NULL);
        }
        if (re_is_shorthand_code(esc)) {
            unsigned char bm[32];
            utility_u16_t cidx = 0U;
            memset(bm, 0, sizeof(bm));
            re_bitmap_add_shorthand(bm, esc);
            err = comp_add_class(c, bm, &cidx);
            if (err != UTILITY_SUCCESS) {
                return err;
            }
            return comp_emit(c, RE_OP_CLASS, 0U, cidx, 0U, 0U, NULL);
        }
        if (esc >= (unsigned char)'1' && esc <= (unsigned char)'9') {
            return comp_err(c, UTILITY_ERROR_INVALID_INPUT, "backreferences are not supported in Layer 0 Pike VM");
        }
        ch = re_escape_char(esc);
    } else {
        c->pos += 1U;
    }

    if ((c->flags & UTILITY_REGEX_ICASE) != 0U) {
        return comp_emit(c, RE_OP_CHAR_ICASE, re_ascii_lower(ch), 0U, 0U, 0U, NULL);
    }
    return comp_emit(c, RE_OP_CHAR, ch, 0U, 0U, 0U, NULL);
}

static utility_error_t comp_apply_repeat(re_compiler_t *c, size_t atom_start) {
    size_t atom_len = c->insn_count - atom_start;
    unsigned char q;
    utility_error_t err;

    if (c->pos >= c->pat.len) {
        return UTILITY_SUCCESS;
    }
    q = (unsigned char)c->pat.data[c->pos];

    if (q == (unsigned char)'*') {
        c->pos += 1U;
        if (atom_len == 0U) {
            return UTILITY_SUCCESS;
        }
        err = comp_shift_right_one(c, atom_start);
        if (err != UTILITY_SUCCESS) {
            return err;
        }
        /* split -> body (atom_start + 1), skip (c->insn_count + 1) */
        c->insns[atom_start].op = RE_OP_SPLIT;
        c->insns[atom_start].ch = 0U;
        c->insns[atom_start].class_idx = 0U;
        c->insns[atom_start].x = (utility_u32_t)(atom_start + 1U);
        c->insns[atom_start].y = (utility_u32_t)(c->insn_count + 1U);
        return comp_emit(c, RE_OP_JMP, 0U, 0U, (utility_u32_t)atom_start, 0U, NULL);
    }

    if (q == (unsigned char)'+') {
        c->pos += 1U;
        if (atom_len == 0U) {
            return UTILITY_SUCCESS;
        }
        return comp_emit(c, RE_OP_SPLIT, 0U, 0U,
                         (utility_u32_t)atom_start,
                         (utility_u32_t)(c->insn_count + 1U), NULL);
    }

    if (q == (unsigned char)'?') {
        c->pos += 1U;
        if (atom_len == 0U) {
            return UTILITY_SUCCESS;
        }
        err = comp_shift_right_one(c, atom_start);
        if (err != UTILITY_SUCCESS) {
            return err;
        }
        c->insns[atom_start].op = RE_OP_SPLIT;
        c->insns[atom_start].ch = 0U;
        c->insns[atom_start].class_idx = 0U;
        c->insns[atom_start].x = (utility_u32_t)(atom_start + 1U);
        c->insns[atom_start].y = (utility_u32_t)c->insn_count;
        return UTILITY_SUCCESS;
    }

    if (q == (unsigned char)'{') {
        size_t min_rep = 0U;
        size_t max_rep = 0U;
        int unbounded = 0;
        size_t k;

        c->pos += 1U; /* consume '{' */
        err = comp_parse_uint(c, &min_rep);
        if (err != UTILITY_SUCCESS) {
            return err;
        }
        if (c->pos >= c->pat.len) {
            return comp_err(c, UTILITY_ERROR_INVALID_INPUT, "unterminated {m,n} quantifier");
        }
        if ((unsigned char)c->pat.data[c->pos] == (unsigned char)'}') {
            c->pos += 1U;
            max_rep = min_rep;
        } else if ((unsigned char)c->pat.data[c->pos] == (unsigned char)',') {
            c->pos += 1U;
            if (c->pos < c->pat.len && (unsigned char)c->pat.data[c->pos] == (unsigned char)'}') {
                c->pos += 1U;
                unbounded = 1;
            } else {
                err = comp_parse_uint(c, &max_rep);
                if (err != UTILITY_SUCCESS) {
                    return err;
                }
                if (c->pos >= c->pat.len || (unsigned char)c->pat.data[c->pos] != (unsigned char)'}') {
                    return comp_err(c, UTILITY_ERROR_INVALID_INPUT, "expected '}' in {m,n} quantifier");
                }
                c->pos += 1U;
                if (max_rep < min_rep) {
                    return comp_err(c, UTILITY_ERROR_INVALID_INPUT, "quantifier max < min in {m,n}");
                }
            }
        } else {
            return comp_err(c, UTILITY_ERROR_INVALID_INPUT, "invalid syntax inside {m,n} quantifier");
        }

        if (atom_len == 0U) {
            return UTILITY_SUCCESS;
        }

        /* Handle {0} / {0,0} cleanly without leaving orphaned instructions */
        if (min_rep == 0U && unbounded == 0 && max_rep == 0U) {
            c->insn_count = atom_start;
            return UTILITY_SUCCESS;
        }

        /* Handle {0,} == * */
        if (min_rep == 0U && unbounded != 0) {
            err = comp_shift_right_one(c, atom_start);
            if (err != UTILITY_SUCCESS) {
                return err;
            }
            c->insns[atom_start].op = RE_OP_SPLIT;
            c->insns[atom_start].ch = 0U;
            c->insns[atom_start].class_idx = 0U;
            c->insns[atom_start].x = (utility_u32_t)(atom_start + 1U);
            c->insns[atom_start].y = (utility_u32_t)(c->insn_count + 1U);
            return comp_emit(c, RE_OP_JMP, 0U, 0U, (utility_u32_t)atom_start, 0U, NULL);
        }

        /* Handle {0,n} with n >= 1 */
        if (min_rep == 0U) {
            size_t first_split = atom_start;
            /* Wrap first copy with SPLIT(body, exit) */
            err = comp_shift_right_one(c, atom_start);
            if (err != UTILITY_SUCCESS) {
                return err;
            }
            c->insns[first_split].op = RE_OP_SPLIT;
            c->insns[first_split].ch = 0U;
            c->insns[first_split].class_idx = 0U;
            c->insns[first_split].x = (utility_u32_t)(first_split + 1U);
            c->insns[first_split].y = (utility_u32_t)c->insn_count;

            /* Emit remaining (max_rep - 1) optional copies, checking cap before each */
            for (k = 1U; k < max_rep; ++k) {
                size_t split_pc = 0U;
                err = comp_emit(c, RE_OP_SPLIT, 0U, 0U, 0U, 0U, &split_pc);
                if (err != UTILITY_SUCCESS) {
                    return err;
                }
                c->insns[split_pc].x = (utility_u32_t)c->insn_count;
                err = comp_clone_range(c, first_split + 1U, atom_len);
                if (err != UTILITY_SUCCESS) {
                    return err;
                }
                c->insns[split_pc].y = (utility_u32_t)c->insn_count;
            }
            return UTILITY_SUCCESS;
        }

        /* min_rep >= 1: first copy is already at [atom_start .. atom_start + atom_len) */
        for (k = 1U; k < min_rep; ++k) {
            err = comp_clone_range(c, atom_start, atom_len);
            if (err != UTILITY_SUCCESS) {
                return err;
            }
        }

        if (unbounded != 0) {
            /* Append zero-or-more tail: SPLIT(body, exit); body; JMP(split) */
            size_t split_pc = 0U;
            err = comp_emit(c, RE_OP_SPLIT, 0U, 0U, 0U, 0U, &split_pc);
            if (err != UTILITY_SUCCESS) {
                return err;
            }
            c->insns[split_pc].x = (utility_u32_t)c->insn_count;
            err = comp_clone_range(c, atom_start, atom_len);
            if (err != UTILITY_SUCCESS) {
                return err;
            }
            err = comp_emit(c, RE_OP_JMP, 0U, 0U, (utility_u32_t)split_pc, 0U, NULL);
            if (err != UTILITY_SUCCESS) {
                return err;
            }
            c->insns[split_pc].y = (utility_u32_t)c->insn_count;
        } else {
            /* Emit (max_rep - min_rep) optional copies */
            for (k = min_rep; k < max_rep; ++k) {
                size_t split_pc = 0U;
                err = comp_emit(c, RE_OP_SPLIT, 0U, 0U, 0U, 0U, &split_pc);
                if (err != UTILITY_SUCCESS) {
                    return err;
                }
                c->insns[split_pc].x = (utility_u32_t)c->insn_count;
                err = comp_clone_range(c, atom_start, atom_len);
                if (err != UTILITY_SUCCESS) {
                    return err;
                }
                c->insns[split_pc].y = (utility_u32_t)c->insn_count;
            }
        }
        return UTILITY_SUCCESS;
    }

    return UTILITY_SUCCESS;
}

static utility_error_t comp_parse_concat(re_compiler_t *c) {
    while (c->pos < c->pat.len) {
        unsigned char ch = (unsigned char)c->pat.data[c->pos];
        size_t atom_start;
        utility_error_t err;

        if (ch == (unsigned char)'|' || ch == (unsigned char)')') {
            break;
        }
        atom_start = c->insn_count;
        err = comp_parse_atom(c);
        if (err != UTILITY_SUCCESS) {
            return err;
        }
        err = comp_apply_repeat(c, atom_start);
        if (err != UTILITY_SUCCESS) {
            return err;
        }
    }
    return UTILITY_SUCCESS;
}

static utility_error_t comp_parse_alt(re_compiler_t *c) {
    size_t lhs_start = c->insn_count;
    utility_error_t err;

    err = comp_parse_concat(c);
    if (err != UTILITY_SUCCESS) {
        return err;
    }

    while (c->pos < c->pat.len && (unsigned char)c->pat.data[c->pos] == (unsigned char)'|') {
        size_t jmp_pc = 0U;
        size_t rhs_start;

        c->pos += 1U; /* consume '|' */
        err = comp_shift_right_one(c, lhs_start);
        if (err != UTILITY_SUCCESS) {
            return err;
        }
        err = comp_emit(c, RE_OP_JMP, 0U, 0U, 0U, 0U, &jmp_pc);
        if (err != UTILITY_SUCCESS) {
            return err;
        }
        rhs_start = c->insn_count;
        c->insns[lhs_start].op = RE_OP_SPLIT;
        c->insns[lhs_start].ch = 0U;
        c->insns[lhs_start].class_idx = 0U;
        c->insns[lhs_start].x = (utility_u32_t)(lhs_start + 1U);
        c->insns[lhs_start].y = (utility_u32_t)rhs_start;

        err = comp_parse_concat(c);
        if (err != UTILITY_SUCCESS) {
            return err;
        }
        c->insns[jmp_pc].x = (utility_u32_t)c->insn_count;
    }
    return UTILITY_SUCCESS;
}

utility_error_t utility_regex_compile(
    utility_regex_t *re,
    utility_slice_t pattern,
    utility_u32_t flags,
    utility_arena_t *arena,
    utility_diag_t *diag
) {
    re_compiler_t comp;
    utility_arena_mark_t mark;
    utility_error_t err;
    void *insns_mem = NULL;
    void *classes_mem = NULL;
    size_t insns_bytes = 0U;
    size_t classes_bytes = 0U;

    utility_diag_clear(diag);
    if (re == NULL || arena == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (!utility_slice_is_valid(pattern)) {
        utility_diag_set(diag, UTILITY_ERROR_INVALID_INPUT, 1U, 1U, 0U, "invalid pattern slice");
        return UTILITY_ERROR_INVALID_INPUT;
    }
    if (pattern.len > UTILITY_REGEX_MAX_PATTERN_LEN) {
        utility_diag_set(diag, UTILITY_ERR_SEC_BOMB_CAP, 1U, 1U, 0U, "regex pattern length cap exceeded");
        return UTILITY_ERR_SEC_BOMB_CAP;
    }

    memset(&comp, 0, sizeof(comp));
    comp.pat = pattern;
    comp.flags = flags;
    comp.diag = diag;

    err = comp_parse_alt(&comp);
    if (err != UTILITY_SUCCESS) {
        return err;
    }
    if (comp.pos < comp.pat.len) {
        utility_diag_set(diag, UTILITY_ERROR_INVALID_INPUT, 1U, comp.pos + 1U, comp.pos,
                         "unexpected ')' in regex pattern");
        return UTILITY_ERROR_INVALID_INPUT;
    }
    err = comp_emit(&comp, RE_OP_MATCH, 0U, 0U, 0U, 0U, NULL);
    if (err != UTILITY_SUCCESS) {
        return err;
    }

    mark = utility_arena_mark(arena);
    err = utility_sec_mul_size(comp.insn_count, sizeof(utility_regex_insn_t), &insns_bytes);
    if (err != UTILITY_SUCCESS) {
        return err;
    }
    err = utility_arena_alloc(arena, insns_bytes, &insns_mem);
    if (err != UTILITY_SUCCESS) {
        (void)utility_arena_reset_to(arena, mark);
        utility_diag_set(diag, err, 1U, 1U, 0U, "regex bytecode arena allocation failed");
        return err;
    }
    memcpy(insns_mem, comp.insns, insns_bytes);

    if (comp.class_count > 0U) {
        err = utility_sec_mul_size(comp.class_count, 32U, &classes_bytes);
        if (err != UTILITY_SUCCESS) {
            (void)utility_arena_reset_to(arena, mark);
            return err;
        }
        err = utility_arena_alloc(arena, classes_bytes, &classes_mem);
        if (err != UTILITY_SUCCESS) {
            (void)utility_arena_reset_to(arena, mark);
            utility_diag_set(diag, err, 1U, 1U, 0U, "regex class bitmap arena allocation failed");
            return err;
        }
        memcpy(classes_mem, comp.classes, classes_bytes);
    }

    memset(re, 0, sizeof(*re));
    re->insns = (const utility_regex_insn_t *)insns_mem;
    re->insn_count = comp.insn_count;
    re->classes = (const unsigned char *)classes_mem;
    re->class_count = comp.class_count;
    re->capture_count = comp.capture_count;
    re->slot_count = ((flags & UTILITY_REGEX_NOSUB) != 0U) ? 0U : (2U * (comp.capture_count + 1U));
    re->flags = flags;

    /* Set literal-prefix hint ONLY on unconditional leading OP_CHAR / OP_CHAR_ICASE */
    if (re->insn_count > 0U &&
        (re->insns[0].op == RE_OP_CHAR || re->insns[0].op == RE_OP_CHAR_ICASE)) {
        re->has_prefix = 1U;
        re->prefix_byte = re->insns[0].ch;
        re->prefix_icase = (re->insns[0].op == RE_OP_CHAR_ICASE) ? 1U : 0U;
    }
    return UTILITY_SUCCESS;
}

/* ============================================================================
 * BRE-to-ERE Translator
 * ============================================================================ */

utility_error_t utility_regex_bre_to_ere(
    utility_slice_t bre,
    utility_arena_t *arena,
    utility_slice_t *out_ere,
    utility_diag_t *diag
) {
    size_t max_out = 0U;
    void *buf_mem = NULL;
    char *dst;
    size_t i = 0U;
    size_t out_len = 0U;
    int in_class = 0;
    int class_first = 0;
    utility_arena_mark_t mark;
    utility_error_t err;

    utility_diag_clear(diag);
    if (arena == NULL || out_ere == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (!utility_slice_is_valid(bre)) {
        utility_diag_set(diag, UTILITY_ERROR_INVALID_INPUT, 1U, 1U, 0U, "invalid BRE slice");
        return UTILITY_ERROR_INVALID_INPUT;
    }
    if (bre.len > UTILITY_REGEX_MAX_PATTERN_LEN) {
        utility_diag_set(diag, UTILITY_ERR_SEC_BOMB_CAP, 1U, 1U, 0U, "BRE pattern length cap exceeded");
        return UTILITY_ERR_SEC_BOMB_CAP;
    }
    if (bre.len == 0U) {
        *out_ere = utility_slice_empty();
        return UTILITY_SUCCESS;
    }

    err = utility_sec_mul_size(bre.len, 2U, &max_out);
    if (err != UTILITY_SUCCESS) {
        return err;
    }
    err = utility_sec_add_size(max_out, 1U, &max_out);
    if (err != UTILITY_SUCCESS) {
        return err;
    }

    mark = utility_arena_mark(arena);
    err = utility_arena_alloc(arena, max_out, &buf_mem);
    if (err != UTILITY_SUCCESS) {
        utility_diag_set(diag, err, 1U, 1U, 0U, "BRE translation arena allocation failed");
        return err;
    }
    dst = (char *)buf_mem;

    while (i < bre.len) {
        unsigned char c = (unsigned char)bre.data[i];

        if (in_class != 0) {
            dst[out_len++] = (char)c;
            if (c == (unsigned char)'\\' && i + 1U < bre.len) {
                i += 1U;
                dst[out_len++] = bre.data[i];
                class_first = 0;
            } else if (c == (unsigned char)']' && !class_first) {
                in_class = 0;
            } else {
                class_first = 0;
            }
            i += 1U;
            continue;
        }

        if (c == (unsigned char)'[') {
            in_class = 1;
            class_first = 1;
            dst[out_len++] = (char)c;
            i += 1U;
            if (i < bre.len && (unsigned char)bre.data[i] == (unsigned char)'^') {
                dst[out_len++] = '^';
                i += 1U;
            }
            continue;
        }

        if (c == (unsigned char)'\\') {
            if (i + 1U >= bre.len) {
                (void)utility_arena_reset_to(arena, mark);
                utility_diag_set(diag, UTILITY_ERROR_INVALID_INPUT, 1U, i + 1U, i,
                                 "trailing backslash in BRE pattern");
                return UTILITY_ERROR_INVALID_INPUT;
            }
            {
                unsigned char nxt = (unsigned char)bre.data[i + 1U];
                if (nxt >= (unsigned char)'1' && nxt <= (unsigned char)'9') {
                    (void)utility_arena_reset_to(arena, mark);
                    utility_diag_set(diag, UTILITY_ERR_NOT_IMPLEMENTED, 1U, i + 1U, i,
                                     "in-pattern BRE backreferences (\\1..\\9) are unsupported in linear-time Pike VM");
                    return UTILITY_ERR_NOT_IMPLEMENTED;
                }
                if (nxt == (unsigned char)'(' || nxt == (unsigned char)')' ||
                    nxt == (unsigned char)'+' || nxt == (unsigned char)'?' ||
                    nxt == (unsigned char)'|' || nxt == (unsigned char)'{' ||
                    nxt == (unsigned char)'}') {
                    dst[out_len++] = (char)nxt;
                } else {
                    dst[out_len++] = '\\';
                    dst[out_len++] = (char)nxt;
                }
            }
            i += 2U;
            continue;
        }

        if (c == (unsigned char)'(' || c == (unsigned char)')' ||
            c == (unsigned char)'+' || c == (unsigned char)'?' ||
            c == (unsigned char)'|' || c == (unsigned char)'{' ||
            c == (unsigned char)'}') {
            dst[out_len++] = '\\';
            dst[out_len++] = (char)c;
            i += 1U;
            continue;
        }

        dst[out_len++] = (char)c;
        i += 1U;
    }

    dst[out_len] = '\0';
    out_ere->data = dst;
    out_ere->len = out_len;
    return UTILITY_SUCCESS;
}

/* ============================================================================
 * Pike VM Scratch Context Init & Execution
 * ============================================================================ */

utility_error_t utility_regex_ctx_init(
    utility_regex_ctx_t *ctx,
    const utility_regex_t *re,
    utility_arena_t *scratch_arena,
    size_t max_steps
) {
    utility_arena_mark_t mark;
    utility_error_t err;
    size_t pc_bytes = 0U;
    size_t gen_bytes = 0U;
    size_t eps_cap = 0U;
    size_t eps_a_bytes = 0U;
    size_t eps_b_bytes = 0U;
    size_t cap_elems = 0U;
    size_t cap_bytes = 0U;
    void *p = NULL;

    if (ctx == NULL || re == NULL || scratch_arena == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (re->insns == NULL || re->insn_count == 0U || re->insn_count > UTILITY_REGEX_MAX_INSNS) {
        return UTILITY_ERROR_INVALID_INPUT;
    }

    memset(ctx, 0, sizeof(*ctx));
    mark = utility_arena_mark(scratch_arena);

    err = utility_sec_mul_size(re->insn_count, sizeof(utility_u32_t), &pc_bytes);
    if (err != UTILITY_SUCCESS) { return err; }
    gen_bytes = pc_bytes;

    err = utility_sec_mul_size(re->insn_count, 3U, &eps_cap);
    if (err != UTILITY_SUCCESS) { return err; }
    err = utility_sec_add_size(eps_cap, 4U, &eps_cap);
    if (err != UTILITY_SUCCESS) { return err; }

    err = utility_sec_mul_size(eps_cap, sizeof(utility_u32_t), &eps_a_bytes);
    if (err != UTILITY_SUCCESS) { return err; }
    err = utility_sec_mul_size(eps_cap, sizeof(size_t), &eps_b_bytes);
    if (err != UTILITY_SUCCESS) { return err; }

    err = utility_arena_alloc(scratch_arena, pc_bytes, &p);
    if (err != UTILITY_SUCCESS) { (void)utility_arena_reset_to(scratch_arena, mark); return err; }
    ctx->clist_pc = (utility_u32_t *)p;

    err = utility_arena_alloc(scratch_arena, pc_bytes, &p);
    if (err != UTILITY_SUCCESS) { (void)utility_arena_reset_to(scratch_arena, mark); return err; }
    ctx->nlist_pc = (utility_u32_t *)p;

    err = utility_arena_alloc(scratch_arena, gen_bytes, &p);
    if (err != UTILITY_SUCCESS) { (void)utility_arena_reset_to(scratch_arena, mark); return err; }
    ctx->gen = (utility_u32_t *)p;

    err = utility_arena_alloc(scratch_arena, eps_a_bytes, &p);
    if (err != UTILITY_SUCCESS) { (void)utility_arena_reset_to(scratch_arena, mark); return err; }
    ctx->eps_a = (utility_u32_t *)p;

    err = utility_arena_alloc(scratch_arena, eps_b_bytes, &p);
    if (err != UTILITY_SUCCESS) { (void)utility_arena_reset_to(scratch_arena, mark); return err; }
    ctx->eps_b = (size_t *)p;

    err = utility_arena_alloc(scratch_arena, eps_cap, &p);
    if (err != UTILITY_SUCCESS) { (void)utility_arena_reset_to(scratch_arena, mark); return err; }
    ctx->eps_kind = (unsigned char *)p;

    if (re->slot_count > 0U) {
        err = utility_sec_mul_size(re->insn_count, re->slot_count, &cap_elems);
        if (err != UTILITY_SUCCESS) { (void)utility_arena_reset_to(scratch_arena, mark); return err; }
        err = utility_sec_mul_size(cap_elems, sizeof(size_t), &cap_bytes);
        if (err != UTILITY_SUCCESS) { (void)utility_arena_reset_to(scratch_arena, mark); return err; }

        err = utility_arena_alloc(scratch_arena, cap_bytes, &p);
        if (err != UTILITY_SUCCESS) { (void)utility_arena_reset_to(scratch_arena, mark); return err; }
        ctx->clist_caps = (size_t *)p;

        err = utility_arena_alloc(scratch_arena, cap_bytes, &p);
        if (err != UTILITY_SUCCESS) { (void)utility_arena_reset_to(scratch_arena, mark); return err; }
        ctx->nlist_caps = (size_t *)p;
    }

    ctx->re = re;
    ctx->eps_cap = eps_cap;
    ctx->insn_count = re->insn_count;
    ctx->slot_count = re->slot_count;
    ctx->step_gen = 0U;
    ctx->step_count = 0U;
    ctx->max_steps = (max_steps == 0U) ? UTILITY_REGEX_DEFAULT_MAX_STEPS : max_steps;
    return UTILITY_SUCCESS;
}

static int re_check_assertion(
    unsigned char op,
    utility_slice_t input,
    size_t pos,
    utility_u32_t flags
) {
    if (op == RE_OP_ASSERT_BOL) {
        if (pos == 0U) {
            return 1;
        }
        if ((flags & UTILITY_REGEX_MULTILINE) != 0U &&
            pos > 0U &&
            (unsigned char)input.data[pos - 1U] == (unsigned char)'\n') {
            return 1;
        }
        return 0;
    }
    if (op == RE_OP_ASSERT_EOL) {
        if (pos == input.len) {
            return 1;
        }
        if ((flags & UTILITY_REGEX_MULTILINE) != 0U &&
            pos < input.len &&
            (unsigned char)input.data[pos] == (unsigned char)'\n') {
            return 1;
        }
        return 0;
    }
    if (op == RE_OP_ASSERT_WB || op == RE_OP_ASSERT_NWB) {
        int prev_w = (pos > 0U && input.data != NULL)
                     ? re_is_word_byte((unsigned char)input.data[pos - 1U]) : 0;
        int curr_w = (pos < input.len && input.data != NULL)
                     ? re_is_word_byte((unsigned char)input.data[pos]) : 0;
        int is_wb = (prev_w != curr_w) ? 1 : 0;
        return (op == RE_OP_ASSERT_WB) ? is_wb : !is_wb;
    }
    return 0;
}

static utility_error_t re_add_thread(
    const utility_regex_t *re,
    utility_regex_ctx_t *ctx,
    utility_slice_t input,
    size_t pos,
    utility_u32_t start_pc,
    const size_t *in_saved,
    utility_u32_t *dst_pc,
    size_t *dst_caps,
    size_t *dst_len,
    utility_diag_t *diag
) {
    size_t work_saved[UTILITY_REGEX_MAX_SLOTS];
    size_t top = 0U;
    size_t slot_count = ctx->slot_count;

    if (slot_count > 0U && in_saved != NULL) {
        memcpy(work_saved, in_saved, slot_count * sizeof(size_t));
    }

    ctx->eps_kind[top] = RE_EPS_PC;
    ctx->eps_a[top] = start_pc;
    ctx->eps_b[top] = 0U;
    top += 1U;

    while (top > 0U) {
        unsigned char fkind;
        utility_u32_t fa;
        size_t fb;
        const utility_regex_insn_t *in;

        top -= 1U;
        fkind = ctx->eps_kind[top];
        fa = ctx->eps_a[top];
        fb = ctx->eps_b[top];

        if (fkind == RE_EPS_UNDO) {
            if (fa < slot_count) {
                work_saved[fa] = fb;
            }
            continue;
        }

        if ((size_t)fa >= re->insn_count) {
            continue;
        }
        if (ctx->gen[fa] == ctx->step_gen) {
            continue; /* Epsilon-loop guard: already visited this PC at current pos */
        }
        ctx->gen[fa] = ctx->step_gen;

        ctx->step_count += 1U;
        if (ctx->step_count > ctx->max_steps) {
            utility_diag_set(diag, UTILITY_ERR_SEC_BOMB_CAP, 1U, pos + 1U, pos,
                             "regex VM step budget exceeded");
            return UTILITY_ERR_SEC_BOMB_CAP;
        }

        in = &re->insns[fa];
        if (in->op == RE_OP_JMP) {
            if (top >= ctx->eps_cap) {
                utility_diag_set(diag, UTILITY_ERR_SEC_BOMB_CAP, 1U, pos + 1U, pos,
                                 "regex epsilon stack overflow");
                return UTILITY_ERR_SEC_BOMB_CAP;
            }
            ctx->eps_kind[top] = RE_EPS_PC;
            ctx->eps_a[top] = in->x;
            ctx->eps_b[top] = 0U;
            top += 1U;
            continue;
        }
        if (in->op == RE_OP_SPLIT) {
            if (top + 2U > ctx->eps_cap) {
                utility_diag_set(diag, UTILITY_ERR_SEC_BOMB_CAP, 1U, pos + 1U, pos,
                                 "regex epsilon stack overflow");
                return UTILITY_ERR_SEC_BOMB_CAP;
            }
            /* Push y first, then x so x is popped first (greedy priority) */
            ctx->eps_kind[top] = RE_EPS_PC;
            ctx->eps_a[top] = in->y;
            ctx->eps_b[top] = 0U;
            top += 1U;
            ctx->eps_kind[top] = RE_EPS_PC;
            ctx->eps_a[top] = in->x;
            ctx->eps_b[top] = 0U;
            top += 1U;
            continue;
        }
        if (in->op == RE_OP_SAVE) {
            if (top + 2U > ctx->eps_cap) {
                utility_diag_set(diag, UTILITY_ERR_SEC_BOMB_CAP, 1U, pos + 1U, pos,
                                 "regex epsilon stack overflow");
                return UTILITY_ERR_SEC_BOMB_CAP;
            }
            if ((size_t)in->ch < slot_count) {
                ctx->eps_kind[top] = RE_EPS_UNDO;
                ctx->eps_a[top] = (utility_u32_t)in->ch;
                ctx->eps_b[top] = work_saved[in->ch];
                top += 1U;
                work_saved[in->ch] = pos;
            }
            ctx->eps_kind[top] = RE_EPS_PC;
            ctx->eps_a[top] = fa + 1U;
            ctx->eps_b[top] = 0U;
            top += 1U;
            continue;
        }
        if (in->op == RE_OP_ASSERT_BOL || in->op == RE_OP_ASSERT_EOL ||
            in->op == RE_OP_ASSERT_WB  || in->op == RE_OP_ASSERT_NWB) {
            if (re_check_assertion(in->op, input, pos, re->flags) != 0) {
                if (top >= ctx->eps_cap) {
                    utility_diag_set(diag, UTILITY_ERR_SEC_BOMB_CAP, 1U, pos + 1U, pos,
                                     "regex epsilon stack overflow");
                    return UTILITY_ERR_SEC_BOMB_CAP;
                }
                ctx->eps_kind[top] = RE_EPS_PC;
                ctx->eps_a[top] = fa + 1U;
                ctx->eps_b[top] = 0U;
                top += 1U;
            }
            continue;
        }

        /* Non-epsilon instruction (CHAR / CHAR_ICASE / CLASS / ANY / MATCH) */
        dst_pc[*dst_len] = fa;
        if (slot_count > 0U && dst_caps != NULL) {
            memcpy(dst_caps + (*dst_len * slot_count), work_saved, slot_count * sizeof(size_t));
        }
        *dst_len += 1U;
    }

    return UTILITY_SUCCESS;
}

static void re_next_gen(utility_regex_ctx_t *ctx) {
    ctx->step_gen += 1U;
    if (ctx->step_gen == 0U) {
        memset(ctx->gen, 0, ctx->insn_count * sizeof(utility_u32_t));
        ctx->step_gen = 1U;
    }
}

static utility_error_t re_exec(
    const utility_regex_t *re,
    utility_regex_ctx_t *ctx,
    utility_slice_t input,
    size_t start_offset,
    int anchored,
    int *out_matched,
    utility_regex_match_t *out_match,
    utility_diag_t *diag
) {
    utility_u32_t *clist_pc;
    utility_u32_t *nlist_pc;
    size_t *clist_caps;
    size_t *nlist_caps;
    size_t clist_len = 0U;
    size_t nlist_len = 0U;
    size_t best_saved[UTILITY_REGEX_MAX_SLOTS];
    size_t init_saved[UTILITY_REGEX_MAX_SLOTS];
    size_t slot_count;
    size_t pos;
    size_t i;
    int matched = 0;
    utility_error_t err;

    utility_diag_clear(diag);
    if (re == NULL || ctx == NULL || out_matched == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (!utility_slice_is_valid(input) || start_offset > input.len) {
        utility_diag_set(diag, UTILITY_ERROR_INVALID_INPUT, 1U, 1U, start_offset,
                         "invalid regex input slice or start_offset");
        return UTILITY_ERROR_INVALID_INPUT;
    }
    if (ctx->re != re) {
        utility_diag_set(diag, UTILITY_ERROR_INVALID_INPUT, 1U, 1U, 0U,
                         "regex context was initialized for a different pattern");
        return UTILITY_ERROR_INVALID_INPUT;
    }

    *out_matched = 0;
    if (out_match != NULL) {
        memset(out_match, 0, sizeof(*out_match));
    }

    /* Reset context cleanly for reuse */
    memset(ctx->gen, 0, ctx->insn_count * sizeof(utility_u32_t));
    ctx->step_gen = 0U;
    ctx->step_count = 0U;

    slot_count = ctx->slot_count;
    for (i = 0U; i < UTILITY_REGEX_MAX_SLOTS; ++i) {
        best_saved[i] = RE_UNSET_POS;
        init_saved[i] = RE_UNSET_POS;
    }

    clist_pc = ctx->clist_pc;
    nlist_pc = ctx->nlist_pc;
    clist_caps = ctx->clist_caps;
    nlist_caps = ctx->nlist_caps;

    pos = start_offset;
    for (;;) {
        /* Literal-prefix fast skip when unanchored and no active threads */
        if (!anchored && !matched && clist_len == 0U && re->has_prefix != 0U) {
            while (pos < input.len) {
                unsigned char b = (unsigned char)input.data[pos];
                unsigned char cmp_b = (re->prefix_icase != 0U) ? re_ascii_lower(b) : b;
                if (cmp_b == re->prefix_byte) {
                    break;
                }
                pos += 1U;
            }
            if (pos >= input.len) {
                break;
            }
        }

        /* Spawn start thread at `pos` (only once if anchored; stop spawning once matched) */
        if (!matched && (!anchored || pos == start_offset)) {
            if (clist_len == 0U) {
                re_next_gen(ctx);
            }
            if (slot_count > 0U) {
                init_saved[0] = pos;
            }
            err = re_add_thread(re, ctx, input, pos, 0U, init_saved,
                                clist_pc, clist_caps, &clist_len, diag);
            if (err != UTILITY_SUCCESS) {
                return err;
            }
        }

        if (clist_len == 0U) {
            if (anchored || matched || pos >= input.len) {
                break;
            }
            pos += 1U;
            continue;
        }

        /* Step active threads at `pos` in strict priority order */
        nlist_len = 0U;
        re_next_gen(ctx);

        for (i = 0U; i < clist_len; ++i) {
            utility_u32_t pc = clist_pc[i];
            const utility_regex_insn_t *in = &re->insns[pc];
            const size_t *t_caps = (slot_count > 0U) ? (clist_caps + (i * slot_count)) : NULL;
            int advance = 0;

            if (in->op == RE_OP_MATCH) {
                matched = 1;
                if (slot_count > 0U && t_caps != NULL) {
                    memcpy(best_saved, t_caps, slot_count * sizeof(size_t));
                    best_saved[1] = pos;
                }
                /* Drop all lower-priority threads behind this match in clist;
                 * higher-priority threads already pushed into nlist continue! */
                break;
            }

            if (pos >= input.len) {
                continue;
            }

            {
                unsigned char c = (unsigned char)input.data[pos];
                if (in->op == RE_OP_CHAR) {
                    advance = (c == in->ch) ? 1 : 0;
                } else if (in->op == RE_OP_CHAR_ICASE) {
                    advance = (re_ascii_lower(c) == in->ch) ? 1 : 0;
                } else if (in->op == RE_OP_ANY) {
                    advance = ((re->flags & UTILITY_REGEX_DOTALL) != 0U ||
                               c != (unsigned char)'\n') ? 1 : 0;
                } else if (in->op == RE_OP_CLASS) {
                    advance = re_bitmap_test(re->classes + ((size_t)in->class_idx * 32U), c);
                }
            }

            if (advance != 0) {
                err = re_add_thread(re, ctx, input, pos + 1U, pc + 1U, t_caps,
                                    nlist_pc, nlist_caps, &nlist_len, diag);
                if (err != UTILITY_SUCCESS) {
                    return err;
                }
            }
        }

        /* Swap clist <-> nlist */
        {
            utility_u32_t *tmp_pc = clist_pc;
            size_t *tmp_caps = clist_caps;
            clist_pc = nlist_pc;
            nlist_pc = tmp_pc;
            clist_caps = nlist_caps;
            nlist_caps = tmp_caps;
            clist_len = nlist_len;
        }

        if (pos >= input.len) {
            break;
        }
        pos += 1U;
    }

    *out_matched = matched;
    if (matched != 0 && out_match != NULL && slot_count > 0U) {
        size_t ngroups = re->capture_count + 1U;
        out_match->group_count = ngroups;
        for (i = 0U; i < ngroups; ++i) {
            size_t gs = best_saved[i * 2U];
            size_t ge = best_saved[i * 2U + 1U];
            if (gs != RE_UNSET_POS && ge != RE_UNSET_POS && ge >= gs && ge <= input.len) {
                out_match->present[i] = 1U;
                if (ge == gs) {
                    out_match->groups[i].data = (input.data != NULL) ? (input.data + gs) : NULL;
                    out_match->groups[i].len = 0U;
                } else {
                    out_match->groups[i].data = input.data + gs;
                    out_match->groups[i].len = ge - gs;
                }
            } else {
                out_match->present[i] = 0U;
                out_match->groups[i] = utility_slice_empty();
            }
        }
    }
    return UTILITY_SUCCESS;
}

utility_error_t utility_regex_search(
    const utility_regex_t *re,
    utility_regex_ctx_t *ctx,
    utility_slice_t input,
    size_t start_offset,
    int *out_matched,
    utility_regex_match_t *out_match,
    utility_diag_t *diag
) {
    return re_exec(re, ctx, input, start_offset, 0, out_matched, out_match, diag);
}

utility_error_t utility_regex_match_anchored(
    const utility_regex_t *re,
    utility_regex_ctx_t *ctx,
    utility_slice_t input,
    size_t start_offset,
    int *out_matched,
    utility_regex_match_t *out_match,
    utility_diag_t *diag
) {
    return re_exec(re, ctx, input, start_offset, 1, out_matched, out_match, diag);
}

/* ============================================================================
 * Fixed-String Fast Path
 * ============================================================================ */

utility_error_t utility_regex_find_literal(
    utility_slice_t haystack,
    utility_slice_t needle,
    utility_u32_t flags,
    size_t start_offset,
    int *out_found,
    utility_slice_t *out_match
) {
    size_t i;
    size_t j;
    size_t limit;
    int icase = ((flags & UTILITY_REGEX_ICASE) != 0U) ? 1 : 0;

    if (out_found == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (!utility_slice_is_valid(haystack) || !utility_slice_is_valid(needle) ||
        start_offset > haystack.len) {
        return UTILITY_ERROR_INVALID_INPUT;
    }

    *out_found = 0;
    if (out_match != NULL) {
        *out_match = utility_slice_empty();
    }

    if (needle.len == 0U) {
        *out_found = 1;
        if (out_match != NULL) {
            out_match->data = (haystack.data != NULL) ? (haystack.data + start_offset) : NULL;
            out_match->len = 0U;
        }
        return UTILITY_SUCCESS;
    }

    if (needle.len > haystack.len - start_offset) {
        return UTILITY_SUCCESS;
    }

    limit = haystack.len - needle.len;
    if (icase == 0) {
        utility_slice_t sub;
        size_t rel_idx = 0U;
        sub.data = haystack.data + start_offset;
        sub.len = haystack.len - start_offset;
        if (utility_slice_find_slice(sub, needle, &rel_idx) != 0) {
            *out_found = 1;
            if (out_match != NULL) {
                out_match->data = haystack.data + start_offset + rel_idx;
                out_match->len = needle.len;
            }
        }
        return UTILITY_SUCCESS;
    }

    for (i = start_offset; i <= limit; ++i) {
        int eq = 1;
        for (j = 0U; j < needle.len; ++j) {
            if (re_ascii_lower((unsigned char)haystack.data[i + j]) !=
                re_ascii_lower((unsigned char)needle.data[j])) {
                eq = 0;
                break;
            }
        }
        if (eq != 0) {
            *out_found = 1;
            if (out_match != NULL) {
                out_match->data = haystack.data + i;
                out_match->len = needle.len;
            }
            return UTILITY_SUCCESS;
        }
    }
    return UTILITY_SUCCESS;
}
