/******************************************************************************
 * Filename:    a-de-regt_overkill.c
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Compiled-in `static const` C89 language, extension, shebang,
 *              delimiter-pair, and Perl quote-like tables with optional single
 *              master `utility_config` key=value override.
 *              Pure ANSI C89, Zero getenv(), Zero <ctype.h>, Zero External Libs.
 * LICENSE:     GPLv3
 ******************************************************************************/

#include "a-de-regt_overkill.h"
#include "a-de-regt_diag.h"

typedef struct {
    const char   *ext;
    adr_lang_id_t lang;
} adr_ext_map_t;

static const adr_ext_map_t g_ext_table[] = {
    { ".c",     ADR_LANG_C89  },
    { ".h",     ADR_LANG_C89  },
    { ".pl",    ADR_LANG_PERL },
    { ".pm",    ADR_LANG_PERL },
    { ".t",     ADR_LANG_PERL },
    { ".xs",    ADR_LANG_PERL },
    { ".lua",   ADR_LANG_LUA  },
    { ".sh",    ADR_LANG_SH   },
    { ".ash",   ADR_LANG_SH   },
    { ".diff",  ADR_LANG_DIFF },
    { ".patch", ADR_LANG_DIFF },
    { ".log",   ADR_LANG_LOG  }
};

static const char *const g_kw_c89[] = {
    "auto", "break", "case", "char", "const", "continue", "default", "do",
    "double", "else", "enum", "extern", "float", "for", "goto", "if",
    "int", "long", "register", "return", "short", "signed", "sizeof",
    "static", "struct", "switch", "typedef", "union", "unsigned", "void",
    "volatile", "while"
};

static const char *const g_kw_perl[] = {
    "my", "our", "local", "sub", "if", "elsif", "else", "unless", "while",
    "until", "for", "foreach", "next", "last", "redo", "return", "use",
    "package", "require", "eval", "die", "warn", "print", "say", "push",
    "pop", "shift", "unshift", "keys", "values", "exists", "delete",
    "defined", "undef", "scalar", "bless", "exit", "and", "or", "not"
};

static const char *const g_kw_lua[] = {
    "and", "break", "do", "else", "elseif", "end", "false", "for",
    "function", "if", "in", "local", "nil", "not", "or", "repeat",
    "return", "then", "true", "until", "while"
};

static const char *const g_kw_sh[] = {
    "if", "then", "else", "elif", "fi", "for", "in", "do", "done",
    "while", "until", "case", "esac", "function", "local", "export",
    "readonly", "unset", "return", "exit", "shift", "trap", "set"
};

static char adr_ov_lower(char c) {
    if (c >= 'A' && c <= 'Z') {
        return (char)(c + ('a' - 'A'));
    }
    return c;
}

static int adr_ov_streq_ci(const char *a, const char *b) {
    size_t i = 0U;
    if (a == NULL || b == NULL) return 0;
    while (a[i] != '\0' && b[i] != '\0') {
        if (adr_ov_lower(a[i]) != adr_ov_lower(b[i])) return 0;
        i++;
    }
    return (a[i] == '\0' && b[i] == '\0') ? 1 : 0;
}

static int adr_ov_contains_ci(const char *buf, size_t len, const char *needle) {
    size_t nlen = strlen(needle);
    size_t i, j;
    if (nlen == 0U || len < nlen) return 0;
    for (i = 0U; i + nlen <= len; ++i) {
        for (j = 0U; j < nlen; ++j) {
            if (adr_ov_lower(buf[i + j]) != adr_ov_lower(needle[j])) break;
        }
        if (j == nlen) return 1;
    }
    return 0;
}

static char *adr_ov_trim(char *s) {
    size_t len;
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
    len = strlen(s);
    while (len > 0U && (s[len - 1U] == ' ' || s[len - 1U] == '\t' ||
                        s[len - 1U] == '\r' || s[len - 1U] == '\n')) {
        s[--len] = '\0';
    }
    return s;
}

void adr_overkill_cfg_init(adr_overkill_cfg_t *cfg) {
    if (cfg == NULL) return;
    cfg->warn_mask       = ADR_WARN_SHADOW | ADR_WARN_REGEX;
    cfg->werror_mask     = 0U;
    cfg->color_mode      = 0; /* auto */
    cfg->loaded_override = 0;
}

int adr_overkill_load_config(adr_overkill_cfg_t *cfg, const char *path) {
    FILE *fp;
    char line[512];

    if (cfg == NULL || path == NULL || path[0] == '\0') {
        return -1;
    }
    fp = fopen(path, "rb");
    if (fp == NULL) {
        return -1;
    }

    while (fgets(line, (int)sizeof(line), fp) != NULL) {
        char *eq;
        char *key;
        char *val;
        char *trimmed = adr_ov_trim(line);
        if (trimmed[0] == '\0' || trimmed[0] == '#') continue;
        eq = strchr(trimmed, '=');
        if (eq == NULL) continue;
        *eq = '\0';
        key = adr_ov_trim(trimmed);
        val = adr_ov_trim(eq + 1);

        if (adr_ov_streq_ci(key, "werror") || adr_ov_streq_ci(key, "aderegt_werror")) {
            if (strcmp(val, "1") == 0 || adr_ov_streq_ci(val, "true")) {
                cfg->werror_mask |= ADR_WARN_ALL;
            } else {
                cfg->werror_mask = 0U;
            }
        } else if (adr_ov_streq_ci(key, "wshadow") || adr_ov_streq_ci(key, "aderegt_wshadow")) {
            if (strcmp(val, "1") == 0 || adr_ov_streq_ci(val, "true")) cfg->warn_mask |= ADR_WARN_SHADOW;
            else cfg->warn_mask &= ~ADR_WARN_SHADOW;
        } else if (adr_ov_streq_ci(key, "wundef")) {
            if (strcmp(val, "1") == 0 || adr_ov_streq_ci(val, "true")) cfg->warn_mask |= ADR_WARN_UNDEF;
            else cfg->warn_mask &= ~ADR_WARN_UNDEF;
        } else if (adr_ov_streq_ci(key, "wunused")) {
            if (strcmp(val, "1") == 0 || adr_ov_streq_ci(val, "true")) cfg->warn_mask |= ADR_WARN_UNUSED;
            else cfg->warn_mask &= ~ADR_WARN_UNUSED;
        } else if (adr_ov_streq_ci(key, "wregex")) {
            if (strcmp(val, "1") == 0 || adr_ov_streq_ci(val, "true")) cfg->warn_mask |= ADR_WARN_REGEX;
            else cfg->warn_mask &= ~ADR_WARN_REGEX;
        } else if (adr_ov_streq_ci(key, "color") || adr_ov_streq_ci(key, "aderegt_color")) {
            if (adr_ov_streq_ci(val, "always")) cfg->color_mode = 1;
            else if (adr_ov_streq_ci(val, "never")) cfg->color_mode = -1;
            else cfg->color_mode = 0;
        }
    }

    fclose(fp);
    cfg->loaded_override = 1;
    return 0;
}

adr_lang_id_t adr_overkill_parse_lang(const char *name) {
    if (name == NULL || name[0] == '\0' || adr_ov_streq_ci(name, "auto")) return ADR_LANG_AUTO;
    if (adr_ov_streq_ci(name, "c89") || adr_ov_streq_ci(name, "c")) return ADR_LANG_C89;
    if (adr_ov_streq_ci(name, "perl") || adr_ov_streq_ci(name, "perlz")) return ADR_LANG_PERL;
    if (adr_ov_streq_ci(name, "lua") || adr_ov_streq_ci(name, "luaz")) return ADR_LANG_LUA;
    if (adr_ov_streq_ci(name, "sh") || adr_ov_streq_ci(name, "shell") || adr_ov_streq_ci(name, "omniash")) return ADR_LANG_SH;
    if (adr_ov_streq_ci(name, "regex")) return ADR_LANG_REGEX;
    if (adr_ov_streq_ci(name, "diff") || adr_ov_streq_ci(name, "patch")) return ADR_LANG_DIFF;
    if (adr_ov_streq_ci(name, "tokens")) return ADR_LANG_TOKENS;
    if (adr_ov_streq_ci(name, "log")) return ADR_LANG_LOG;
    return ADR_LANG_LOG;
}

const char *adr_overkill_lang_name(adr_lang_id_t lang) {
    switch (lang) {
        case ADR_LANG_C89:    return "c89";
        case ADR_LANG_PERL:   return "perl";
        case ADR_LANG_LUA:    return "lua";
        case ADR_LANG_SH:     return "sh";
        case ADR_LANG_REGEX:  return "regex";
        case ADR_LANG_DIFF:   return "diff";
        case ADR_LANG_TOKENS: return "tokens";
        case ADR_LANG_LOG:    return "log";
        case ADR_LANG_AUTO:
        default:              return "auto";
    }
}

adr_lang_id_t adr_overkill_detect_lang(const char *path, utility_slice_t sample) {
    if (path != NULL && path[0] != '\0' && strcmp(path, "-") != 0) {
        const char *dot = strrchr(path, '.');
        if (dot != NULL) {
            size_t i;
            size_t n = sizeof(g_ext_table) / sizeof(g_ext_table[0]);
            for (i = 0U; i < n; ++i) {
                if (adr_ov_streq_ci(dot, g_ext_table[i].ext)) {
                    return g_ext_table[i].lang;
                }
            }
        }
    }

    if (sample.data != NULL && sample.len >= 2U) {
        size_t first_nl = 0U;
        while (first_nl < sample.len && sample.data[first_nl] != '\n') {
            first_nl++;
        }
        if (sample.data[0] == '#' && sample.data[1] == '!') {
            if (adr_ov_contains_ci(sample.data, first_nl, "perl")) return ADR_LANG_PERL;
            if (adr_ov_contains_ci(sample.data, first_nl, "lua"))  return ADR_LANG_LUA;
            if (adr_ov_contains_ci(sample.data, first_nl, "sh"))   return ADR_LANG_SH;
        }
        if (sample.len >= 4U && memcmp(sample.data, "TOK ", 4U) == 0) {
            return ADR_LANG_TOKENS;
        }
        if (sample.len >= 4U && (memcmp(sample.data, "--- ", 4U) == 0 ||
                                 memcmp(sample.data, "diff ", 5U) == 0)) {
            return ADR_LANG_DIFF;
        }
    }

    return ADR_LANG_LOG;
}

char adr_overkill_closing_delim(char open_ch, int *out_is_paired) {
    if (open_ch == '(') { if (out_is_paired) *out_is_paired = 1; return ')'; }
    if (open_ch == '[') { if (out_is_paired) *out_is_paired = 1; return ']'; }
    if (open_ch == '{') { if (out_is_paired) *out_is_paired = 1; return '}'; }
    if (open_ch == '<') { if (out_is_paired) *out_is_paired = 1; return '>'; }
    if (out_is_paired) *out_is_paired = 0;
    return open_ch;
}

int adr_overkill_is_perl_qop(const char *s, size_t len, int *out_two_part) {
    if (out_two_part) *out_two_part = 0;
    if (s == NULL) return 0;
    if (len == 1U) {
        if (s[0] == 'q' || s[0] == 'm') return 1;
        if (s[0] == 's') { if (out_two_part) *out_two_part = 1; return 1; }
    } else if (len == 2U) {
        if (s[0] == 'q' && (s[1] == 'q' || s[1] == 'w' || s[1] == 'r')) return 1;
        if (s[0] == 't' && s[1] == 'r') { if (out_two_part) *out_two_part = 1; return 1; }
    }
    return 0;
}

static int adr_ov_in_list(const char *const *list, size_t n, utility_slice_t tok) {
    size_t i;
    for (i = 0U; i < n; ++i) {
        size_t len = strlen(list[i]);
        if (tok.len == len && memcmp(tok.data, list[i], len) == 0) {
            return 1;
        }
    }
    return 0;
}

int adr_overkill_is_keyword(adr_lang_id_t lang, utility_slice_t tok) {
    if (tok.data == NULL || tok.len == 0U) return 0;
    if (lang == ADR_LANG_C89)  return adr_ov_in_list(g_kw_c89,  sizeof(g_kw_c89)  / sizeof(g_kw_c89[0]),  tok);
    if (lang == ADR_LANG_PERL) return adr_ov_in_list(g_kw_perl, sizeof(g_kw_perl) / sizeof(g_kw_perl[0]), tok);
    if (lang == ADR_LANG_LUA)  return adr_ov_in_list(g_kw_lua,  sizeof(g_kw_lua)  / sizeof(g_kw_lua[0]),  tok);
    if (lang == ADR_LANG_SH)   return adr_ov_in_list(g_kw_sh,   sizeof(g_kw_sh)   / sizeof(g_kw_sh[0]),   tok);
    return 0;
}
