/* Clean-Room perlz Tier 3 XS Fixture (ztestsuite/massive_test.xs) */
/* Notice: comments mentioning SV* or dTHX must NOT trip utility_lexer guardrails. */

static utility_i64_t mf_add(utility_i64_t a, utility_i64_t b)
{
    return a + b;
}

static double mf_scale(double x, double k)
{
    return x * k;
}

static const char *mf_maybe_tag(const char *s)
{
    if (s == NULL || s[0] == '\0') {
        return NULL;
    }
    return s;
}

MODULE = Math::Fast  PACKAGE = Math::Fast  PREFIX = mf_

PROTOTYPES: DISABLE

int64_t
mf_add(int64_t a, int64_t b)

double
mf_scale(double x, double k)

const char *
mf_maybe_tag(const char *s)

int64_t
str_bytes(const char *buf)
    PREINIT:
        utility_i64_t n;
    CODE:
        n = (utility_i64_t)buf_len;
        RETVAL = n;
    OUTPUT:
        RETVAL

void
noop(void)
    CODE:
        (void)call;

int64_t
version_tag(void)
    CODE:
        RETVAL = 100;
    OUTPUT:
        RETVAL

MODULE = Math::Fast  PACKAGE = Math::Extra

int64_t
version_tag(void)
    CODE:
        RETVAL = 200;
    OUTPUT:
        RETVAL
