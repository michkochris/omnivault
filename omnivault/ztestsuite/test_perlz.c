/******************************************************************************
- Filename:    test_perlz.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-30
- Description: Strict ANSI C89 Phase 1 Verification Suite for perlz.
               Runs cleanly under both -O3 and -fsanitize=address,undefined
               (zero leaks, zero UAF, zero UB), including loop-reclamation
               and bomb-cap adversarial proofs.
- LICENSE:     GPLv3
 ******************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <pthread.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#include "perlz_api_abi.h"

static int g_pass = 0;
static int g_fail = 0;

static void check_run_eq(const char *label, const char *code, const char *expected) {
    perlz_prog_t *prog = NULL;
    perlz_cfg_t cfg;
    perlz_result_t res;
    char *out = NULL;
    size_t out_len = 0U;
    utility_i32_t rc;

    rc = perlz_compile(NULL, code, strlen(code), &prog, &res);
    if (rc != PERLZ_OK) {
        g_fail++;
        fprintf(stderr, "  [FAIL] %s (compile err %lu:%lu: %s)\n",
                label, (unsigned long)res.err_line, (unsigned long)res.err_col,
                res.err_msg[0] ? res.err_msg : "err");
        return;
    }

    perlz_cfg_init(&cfg);
    rc = perlz_run_to_buffer(prog, &cfg, &out, &out_len, NULL, &res);
    perlz_prog_destroy(prog);

    if (rc == PERLZ_OK && out && strcmp(out, expected) == 0) {
        g_pass++;
    } else {
        g_fail++;
        fprintf(stderr, "  [FAIL] %s (rc=%d)\n    expected: [%s]\n    got     : [%s]\n",
                label, (int)rc, expected, out ? out : "(null)");
    }
    perlz_free(out);
}

static void check_run_faults(const char *label, const char *code, utility_u64_t max_steps,
                             utility_u32_t max_depth) {
    perlz_prog_t *prog = NULL;
    perlz_cfg_t cfg;
    perlz_result_t res;
    char *out = NULL;
    size_t out_len = 0U;
    utility_i32_t rc;

    rc = perlz_compile(NULL, code, strlen(code), &prog, &res);
    if (rc != PERLZ_OK) {
        g_fail++;
        fprintf(stderr, "  [FAIL] %s (unexpected compile failure)\n", label);
        return;
    }
    perlz_cfg_init(&cfg);
    if (max_steps > 0U) cfg.max_steps = max_steps;
    if (max_depth > 0U) cfg.max_call_depth = max_depth;
    rc = perlz_run_to_buffer(prog, &cfg, &out, &out_len, NULL, &res);
    perlz_prog_destroy(prog);
    perlz_free(out);

    if (rc != PERLZ_OK) {
        g_pass++;
    } else {
        g_fail++;
        fprintf(stderr, "  [FAIL] %s (expected runtime fault, got PERLZ_OK)\n", label);
    }
}

static void check_compile_fails(const char *label, const char *code) {
    perlz_prog_t *prog = NULL;
    utility_i32_t rc = perlz_compile(NULL, code, strlen(code), &prog, NULL);
    if (prog) perlz_prog_destroy(prog);
    if (rc != PERLZ_OK) {
        g_pass++;
    } else {
        g_fail++;
        fprintf(stderr, "  [FAIL] %s (expected compile error, succeeded)\n", label);
    }
}

static utility_i32_t test_host_greet(perlz_call_t *call, void *ud) {
    const char *name = NULL;
    size_t nlen = 0U;
    utility_i64_t times = 0;
    char buf[128];
    const char *prefix = (const char *)ud;
    if (perlz_call_argc(call) != 2U) return PERLZ_ERR_RANGE;
    if (perlz_call_arg_str(call, 0U, &name, &nlen) != PERLZ_OK ||
        perlz_call_arg_i64(call, 1U, &times) != PERLZ_OK) {
        return PERLZ_ERR_TYPE;
    }
    (void)snprintf(buf, sizeof(buf), "%s:%.*s:%ld",
                   prefix ? prefix : "", (int)nlen, name, (long)times);
    return perlz_call_ret_cstr(call, buf);
}

typedef struct {
    const perlz_prog_t *prog;
    char               *out;
    utility_i32_t       rc;
} host_run_job_t;

static void *host_run_worker(void *arg) {
    host_run_job_t *j = (host_run_job_t *)arg;
    size_t len = 0U;
    j->rc = perlz_run_to_buffer(j->prog, NULL, &j->out, &len, NULL, NULL);
    return NULL;
}

/* Offline deterministic 127.0.0.1 ephemeral-port HTTP loopback responder */
typedef struct {
    int            listen_fd;
    unsigned short port;
    int            oversized;
} loopback_srv_t;

static void *loopback_http_thread(void *arg) {
    loopback_srv_t *s = (loopback_srv_t *)arg;
    int cfd = accept(s->listen_fd, NULL, NULL);
    if (cfd >= 0) {
        char req_buf[512];
        (void)read(cfd, req_buf, sizeof(req_buf));
        if (!s->oversized) {
            const char *resp =
                "HTTP/1.1 200 OK\r\n"
                "Content-Length: 17\r\n"
                "Connection: close\r\n"
                "\r\n"
                "perlz_loopback_ok";
            (void)write(cfd, resp, strlen(resp));
        } else {
            const char *hdr =
                "HTTP/1.1 200 OK\r\n"
                "Content-Length: 131072\r\n"
                "Connection: close\r\n"
                "\r\n";
            char chunk[1024];
            int k;
            memset(chunk, 'Z', sizeof(chunk));
            (void)write(cfd, hdr, strlen(hdr));
            for (k = 0; k < 128; k++) {
                if (write(cfd, chunk, sizeof(chunk)) <= 0) break;
            }
        }
        close(cfd);
    }
    return NULL;
}

static int start_loopback_http(loopback_srv_t *s, pthread_t *tid, int oversized) {
    struct sockaddr_in addr;
    socklen_t alen = (socklen_t)sizeof(addr);
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0 ||
        listen(fd, 4) != 0 ||
        getsockname(fd, (struct sockaddr *)&addr, &alen) != 0) {
        close(fd);
        return -1;
    }
    s->listen_fd = fd;
    s->port = ntohs(addr.sin_port);
    s->oversized = oversized;
    if (pthread_create(tid, NULL, loopback_http_thread, s) != 0) {
        close(fd);
        return -1;
    }
    return 0;
}

int main(void) {
    /* 1. Arithmetic, precedence, float, unary */
    check_run_eq("integer precedence & unary",
                 "my $x = 2 + 3 * 4 - -6; say $x;",
                 "20\n");
    check_run_eq("division and modulo",
                 "say 47 / 5, ':', 47 % 5;",
                 "9:2\n");
    check_run_eq("float arithmetic",
                 "my $f = 1.5 + 2.25; say $f;",
                 "3.75\n");

    /* 2. Compile-time "$var" interpolation vs raw single-quoted strings */
    check_run_eq("double-quoted compile-time interpolation + escapes",
                 "my $name = 'perlz'; my $ver = 1; print \"hello $name v$ver\\n\";",
                 "hello perlz v1\n");
    check_run_eq("single-quoted raw string does not interpolate",
                 "my $x = 99; say 'raw $x';",
                 "raw $x\n");
    check_run_eq("string concat .= and length()",
                 "my $s = 'omni'; $s .= '-perlz'; say $s, ':', length($s);",
                 "omni-perlz:10\n");

    /* 3. Strict eq/ne/lt/gt vs == (NO Perl 5 silent 'foo' == 'bar' coercion!) */
    check_run_eq("explicit string eq/ne/lt/gt",
                 "say ('abc' eq 'abc'), '|', ('abc' ne 'xyz'), '|', ('a' lt 'b'), '|', ('z' gt 'a');",
                 "1|1|1|1\n");
    check_run_faults("strict numeric == rejects non-numeric string (skips Perl 5 pitfall #10)",
                     "my $x = ('foo' == 'bar'); say $x;", 0U, 0U);
    check_compile_fails("strict mode rejects undeclared variable",
                        "say $undeclared;");

    /* 4. Control flow: if/elsif/else, unless, short-circuit && / ||, while + last/next */
    check_run_eq("if / elsif / else",
                 "my $n = 2; if ($n == 1) { say 'one'; } elsif ($n == 2) { say 'two'; } else { say 'other'; }",
                 "two\n");
    check_run_eq("unless branch",
                 "my $ok = 0; unless ($ok) { say 'triggered'; }",
                 "triggered\n");
    check_run_eq("short-circuit && avoids div-by-zero",
                 "my $z = 0; my $r = ($z != 0) && (10 / $z); say $r;",
                 "\n");
    check_run_eq("while with next and last",
                 "my $i = 0; my $sum = 0; while ($i < 10) { $i += 1; if ($i == 3) { next; } if ($i == 6) { last; } $sum += $i; } say $sum;",
                 "12\n");

    /* 5. Subroutines & iterative recursion (128 KB static musl safe!) */
    check_run_eq("iterative recursive factorial(10) == 3628800",
                 "sub fact($n) { if ($n <= 1) { return 1; } return $n * fact($n - 1); } say fact(10);",
                 "3628800\n");
    check_run_eq("multi-arg sub with local shadowing",
                 "my $x = 100; sub add3($a, $b, $c) { my $x = $a + $b + $c; return $x; } say add3(10, 20, 12), ':', $x;",
                 "42:100\n");

    /* 6. Loop memory reclamation proof (10,000 overwrites under tight 64 KB cap!) */
    {
        const char *loop_code =
            "my $i = 0; my $s = ''; "
            "while ($i < 10000) { $s = \"row_$i\"; $i += 1; } "
            "say $s;";
        perlz_prog_t *prog = NULL;
        perlz_cfg_t cfg;
        perlz_result_t res;
        char *out = NULL;
        size_t out_len = 0U;
        utility_i32_t rc;

        rc = perlz_compile(NULL, loop_code, strlen(loop_code), &prog, NULL);
        perlz_cfg_init(&cfg);
        cfg.max_thr_mem = (utility_u64_t)(64U * 1024U); /* Tight 64 KB cap! */
        if (rc == PERLZ_OK) {
            rc = perlz_run_to_buffer(prog, &cfg, &out, &out_len, NULL, &res);
            perlz_prog_destroy(prog);
        }
        if (rc == PERLZ_OK && out && strcmp(out, "row_9999\n") == 0 &&
            res.peak_mem_bytes < 4096U) {
            g_pass++;
        } else {
            g_fail++;
            fprintf(stderr, "  [FAIL] 10k-loop OWNED string reclamation (rc=%d, peak=%lu, out=[%s])\n",
                    (int)rc, (unsigned long)res.peak_mem_bytes, out ? out : "(null)");
        }
        perlz_free(out);
    }

    /* 7. Bomb caps: infinite loop, infinite recursion, div-by-zero */
    check_run_faults("infinite while loop hits max_steps cap",
                     "while (1) {}", 5000U, 0U);
    check_run_faults("infinite recursion hits max_call_depth cap",
                     "sub boom($n) { return boom($n + 1); } boom(0);", 0U, 32U);
    check_run_faults("integer division by zero fails closed",
                     "say 10 / 0;", 0U, 0U);

    /* =========================================================================
     * PHASE 2: @arr, %hash, foreach, and Layer 0 Pike VM Regex (=~/!~/m///s///)
     * ========================================================================= */

    /* 8. Arrays: literals, indexing, push/pop, scalar, sort, join, split */
    check_run_eq("array literal, indexing, push, pop, scalar",
                 "my @a = ('c', 'a', 'b'); push(@a, 'd'); my $last = pop(@a); "
                 "$a[1] = 'z'; say scalar(@a), ':', $last, ':', join(',', @a);",
                 "3:d:c,z,b\n");
    check_run_eq("array sort() and split()",
                 "my @parts = split(':', 'zeta:alpha:mid:beta'); "
                 "my @sorted = sort(@parts); say join('|', @sorted);",
                 "alpha|beta|mid|zeta\n");

    /* 9. Index-driven foreach safety: push/pop during iteration (zero UAF) */
    check_run_eq("foreach with push/pop mutation (index-driven, zero UAF)",
                 "my @a = (1, 2, 3); my $sum = 0; "
                 "foreach my $x (@a) { "
                 "  $sum += $x; "
                 "  if ($x == 1) { push(@a, 4); push(@a, 5); } "
                 "  if ($x == 2) { my $p = pop(@a); $sum += $p; } "
                 "} "
                 "say $sum, ':', scalar(@a);",
                 "15:4\n");

    /* 10. Sparse array bomb fails closed against max_thr_mem */
    {
        const char *sparse_code = "my @a = (); $a[9999999] = 1; say scalar(@a);";
        perlz_prog_t *prog = NULL;
        perlz_cfg_t cfg;
        perlz_result_t res;
        char *out = NULL;
        size_t out_len = 0U;
        utility_i32_t rc;

        rc = perlz_compile(NULL, sparse_code, strlen(sparse_code), &prog, NULL);
        perlz_cfg_init(&cfg);
        cfg.max_thr_mem = (utility_u64_t)(256U * 1024U);
        if (rc == PERLZ_OK) {
            rc = perlz_run_to_buffer(prog, &cfg, &out, &out_len, NULL, &res);
            perlz_prog_destroy(prog);
        }
        perlz_free(out);
        if (rc != PERLZ_OK) {
            g_pass++;
        } else {
            g_fail++;
            fprintf(stderr, "  [FAIL] sparse array $a[9999999]=1 should fail closed against max_thr_mem\n");
        }
    }

    /* 11. Hashes: literal, fat-comma =>, get/set, exists, delete, sort(keys/values) */
    check_run_eq("hash literal, =>, exists, delete, sort(keys/values)",
                 "my %h = ('b' => 2, 'a' => 1, 'c' => 3); "
                 "$h{'d'} = 4; delete $h{'b'}; "
                 "say exists($h{'a'}), '|', exists($h{'b'}), '|', "
                 "join(',', sort(keys(%h))), '|', join(',', sort(values(%h)));",
                 "1||a,c,d|1,3,4\n");

    /* 12. Hash tombstone probe chain survival + compaction (>70% load+tombstones) */
    check_run_eq("hash delete tombstones preserve probe chains & compact cleanly",
                 "my %h = (); my $i = 0; "
                 "while ($i < 40) { my $k = \"k_$i\"; $h{$k} = $i; $i += 1; } "
                 "$i = 0; while ($i < 30) { my $k = \"k_$i\"; delete $h{$k}; $i += 2; } "
                 "$i = 0; while ($i < 20) { my $k = \"r_$i\"; $h{$k} = $i + 100; $i += 1; } "
                 "say exists($h{'k_0'}), '|', exists($h{'k_1'}), '|', $h{'k_39'}, '|', $h{'r_19'}, '|', scalar(keys(%h));",
                 "|1|39|119|45\n");

    /* 13. Layer 0 Pike VM Regex: =~ /pat/, !~ /pat/, /i, m|...| paths, / still division */
    check_run_eq("regex =~ /pat/, !~ /pat/, /i flag, and / division coexistence",
                 "my $s = 'Error: 404 Not Found'; "
                 "my $m1 = ($s =~ /error:\\s+(\\d+)/i); "
                 "my $code = $1; "
                 "my $m2 = ($s !~ /500/); "
                 "my $div = 84 / 2; "
                 "say $m1, '|', $code, '|', $m2, '|', $div;",
                 "1|404|1|42\n");
    check_run_eq("regex alternate delimiter m|...| for Linux paths",
                 "my $p = '/srv/lib/arch-utils/libarchutils.a'; "
                 "if ($p =~ m|/srv/lib/([^/]+)/([^/]+)$|) { say \"$1::$2\"; }",
                 "arch-utils::libarchutils.a\n");

    /* 14. Post-overwrite $1 read (subject pinning proof under ASan) + failed match clears $1 */
    check_run_eq("regex subject pinning: $1 survives overwriting source scalar; fail clears $1",
                 "my $line = 'pkg_name=omnivault_v4'; "
                 "if ($line =~ /pkg_name=([a-z0-9_]+)/) { "
                 "  $line = 'COMPLETELY_OVERWRITTEN_NEW_ALLOCATION_BUFFER'; "
                 "  my $captured = $1; "
                 "  my $nope = ($line =~ /ZZZ_NO_MATCH/); "
                 "  my $after = $1; "
                 "  say $captured, '|', $nope, '|', length($after); "
                 "}",
                 "omnivault_v4||0\n");

    /* 15. s/// and s|...|...|g substitution + zero-length match guard */
    check_run_eq("s/// single and s|...|...|g global path rewrite",
                 "my $p = '/usr/local/bin:/usr/local/sbin'; "
                 "my $c = ($p =~ s|/usr/local|/srv|g); "
                 "say $c, '|', $p;",
                 "2|/srv/bin:/srv/sbin\n");
    check_run_eq("s/a*/X/g zero-length match guard terminates cleanly",
                 "my $s = 'aba'; my $n = ($s =~ s/a*/X/g); say $n, '|', $s;",
                 "4|XXbXX\n");

    /* 16. ReDoS immunity: (a+)+b against 30 'a's + 'c' must finish in < 10 ms via Pike VM */
    {
        const char *redos_code =
            "my $s = 'aaaaaaaaaaaaaaaaaaaaaaaaaaaaaac'; "
            "my $m = ($s =~ /(a+)+b/); "
            "say $m;";
        perlz_prog_t *prog = NULL;
        perlz_cfg_t cfg;
        perlz_result_t res;
        char *out = NULL;
        size_t out_len = 0U;
        clock_t t0, t1;
        double elapsed_ms;
        utility_i32_t rc;

        rc = perlz_compile(NULL, redos_code, strlen(redos_code), &prog, NULL);
        perlz_cfg_init(&cfg);
        t0 = clock();
        if (rc == PERLZ_OK) {
            rc = perlz_run_to_buffer(prog, &cfg, &out, &out_len, NULL, &res);
            perlz_prog_destroy(prog);
        }
        t1 = clock();
        elapsed_ms = ((double)(t1 - t0) * 1000.0) / (double)CLOCKS_PER_SEC;
        if (rc == PERLZ_OK && out && strcmp(out, "\n") == 0 && elapsed_ms < 10.0) {
            g_pass++;
        } else {
            g_fail++;
            fprintf(stderr, "  [FAIL] ReDoS (a+)+b (rc=%d, ms=%.3f, out=[%s])\n",
                    (int)rc, elapsed_ms, out ? out : "(null)");
        }
        perlz_free(out);
    }

    /* =========================================================================
     * PHASE 3: True OS-Thread Multi-Threading (spawn, bounded channels, TSan)
     * ========================================================================= */

    /* 17. Closed-channel drain-before-EOF & send-on-closed fail-closed */
    check_run_eq("closed channel drains buffered items before EOF; send fails closed",
                 "my $ch = chan(4); "
                 "my $s1 = chan_send($ch, 'first'); "
                 "my $s2 = chan_send($ch, 'second'); "
                 "chan_close($ch); "
                 "my $s3 = chan_send($ch, 'rejected'); "
                 "my $r1 = chan_recv($ch); "
                 "my $r2 = chan_recv($ch); "
                 "my $r3 = chan_recv($ch); "
                 "say $s1, '|', $s2, '|', $s3, '|', $r1, '|', $r2, '|', defined($r3);",
                 "1|1||first|second|\n");

    /* 18. 6 worker threads sharing immutable const perlz_prog_t + Pike VM regex */
    {
        char script[1024];
        const char *p1 =
            "sub worker($in, $out) { "
            "  while (1) { "
            "    my $line = chan_recv($in); "
            "    if (!defined($line)) { last; } "
            "    if ($line =~ /^id=([0-9]+):val=([a-z]+)$/) { "
            "      my $tag = \"$1:$2\"; chan_send($out, $tag); "
            "    } "
            "  } "
            "} ";
        const char *p2 =
            "my $in = chan(4); my $out = chan(64); "
            "my $w = 0; while ($w < 6) { spawn worker($in, $out); $w += 1; } "
            "my $i = 0; while ($i < 48) { chan_send($in, \"id=$i:val=ok\"); $i += 1; } "
            "chan_close($in); join_all(); chan_close($out); "
            "my @got = (); while (1) { my $v = chan_recv($out); if (!defined($v)) { last; } push(@got, $v); } "
            "my @sorted = sort(@got); "
            "say scalar(@sorted), '|', $sorted[0], '|', $sorted[47];";
        (void)snprintf(script, sizeof(script), "%s%s", p1, p2);
        check_run_eq("6 worker threads share immutable Pike VM regex across bounded channels",
                     script, "48|0:ok|9:ok\n");
    }

    /* 19. Backpressure test: cap=1 channel with 4 producers & 4 consumers */
    {
        char script[1024];
        const char *p1 =
            "sub producer($ch, $done, $base) { "
            "  my $k = 0; while ($k < 10) { chan_send($ch, $base + $k); $k += 1; } "
            "  chan_send($done, 1); "
            "} "
            "sub consumer($in, $sumch) { "
            "  my $acc = 0; "
            "  while (1) { my $v = chan_recv($in); if (!defined($v)) { last; } $acc += $v; } "
            "  chan_send($sumch, $acc); "
            "} ";
        const char *p2 =
            "my $pipe = chan(1); my $done = chan(4); my $sums = chan(4); "
            "spawn producer($pipe, $done, 1); spawn producer($pipe, $done, 11); "
            "spawn producer($pipe, $done, 21); spawn producer($pipe, $done, 31); "
            "my $c = 0; while ($c < 4) { spawn consumer($pipe, $sums); $c += 1; } "
            "my $d = 0; while ($d < 4) { chan_recv($done); $d += 1; } "
            "chan_close($pipe); "
            "my $total = 0; my $r = 0; while ($r < 4) { $total += chan_recv($sums); $r += 1; } "
            "join_all(); say $total;";
        (void)snprintf(script, sizeof(script), "%s%s", p1, p2);
        check_run_eq("cap=1 backpressure with 4 producers + 4 consumers",
                     script, "820\n");
    }

    /* 20. Concurrent say() output mutex safety (4 workers, zero TSan races) */
    {
        const char *say_code =
            "sub loud($n) { "
            "  my $i = 0; "
            "  while ($i < 5) { say 'LINE'; $i += 1; } "
            "} "
            "spawn loud(1); spawn loud(2); spawn loud(3); spawn loud(4); "
            "join_all();";
        perlz_prog_t *prog = NULL;
        perlz_cfg_t cfg;
        perlz_result_t res;
        char *out = NULL;
        size_t out_len = 0U;
        utility_i32_t rc;

        rc = perlz_compile(NULL, say_code, strlen(say_code), &prog, NULL);
        perlz_cfg_init(&cfg);
        if (rc == PERLZ_OK) {
            rc = perlz_run_to_buffer(prog, &cfg, &out, &out_len, NULL, &res);
            perlz_prog_destroy(prog);
        }
        /* 4 workers * 5 lines * 5 bytes ("LINE\n") == 100 bytes */
        if (rc == PERLZ_OK && out && out_len == 100U &&
            strncmp(out, "LINE\nLINE\n", 10U) == 0) {
            g_pass++;
        } else {
            g_fail++;
            fprintf(stderr, "  [FAIL] concurrent say() out_mtx (rc=%d, len=%lu)\n",
                    (int)rc, (unsigned long)out_len);
        }
        perlz_free(out);
    }

    /* 21. Blocked-worker abort / join_all deadlock proof */
    check_run_faults("parent fault wakes blocked chan_recv worker via broadcast & joins cleanly",
                     "sub sleeper($ch) { my $x = chan_recv($ch); say $x; } "
                     "my $ch = chan(2); "
                     "spawn sleeper($ch); "
                     "spawn sleeper($ch); "
                     "my $boom = 1 / 0;",
                     0U, 0U);

    /* =========================================================================
     * ABI CONTRACT TESTS (Version Check, Tier 1 Eval, Tier 3 Host Callbacks)
     * ========================================================================= */
    {
        perlz_cfg_t bad_cfg;
        perlz_result_t res;
        perlz_cfg_init(&bad_cfg);
        bad_cfg.abi_version = 999U;
        if (perlz_eval_cstr(&bad_cfg, "say 1;", &res) == PERLZ_ERR_ABI &&
            res.status_code == PERLZ_ERR_ABI) {
            g_pass++;
        } else {
            g_fail++;
            fprintf(stderr, "  [FAIL] ABI version mismatch must return PERLZ_ERR_ABI\n");
        }
    }
    {
        const char *hcode = "say host_greet('perlz', 3);";
        perlz_prog_t *prog = NULL;
        char *out = NULL;
        size_t out_len = 0U;
        utility_i32_t rc = perlz_compile(NULL, hcode, strlen(hcode), &prog, NULL);
        if (rc == PERLZ_OK) {
            rc = perlz_prog_register_fn(prog, "host_greet", test_host_greet, (void *)"HI");
        }
        if (rc == PERLZ_OK) {
            rc = perlz_run_to_buffer(prog, NULL, &out, &out_len, NULL, NULL);
        }
        perlz_prog_destroy(prog);
        if (rc == PERLZ_OK && out && strcmp(out, "HI:perlz:3\n") == 0) {
            g_pass++;
        } else {
            g_fail++;
            fprintf(stderr, "  [FAIL] Tier 3 host callback (rc=%d, out=[%s])\n",
                    (int)rc, out ? out : "(null)");
        }
        perlz_free(out);
    }
    check_run_faults("unbound host function fails closed at runtime",
                     "say never_registered(1, 2);", 0U, 0U);

    /* Cross-run TSan proof: 2 independent host OS threads calling perlz_run on 1 shared prog */
    {
        const char *shared_code =
            "my $s = 'host_ok_77'; "
            "if ($s =~ /host_ok_(\\d+)/) { say host_greet('thr', $1); }";
        perlz_prog_t *prog = NULL;
        host_run_job_t j1, j2;
        pthread_t t1, t2;
        utility_i32_t rc = perlz_compile(NULL, shared_code, strlen(shared_code), &prog, NULL);
        memset(&j1, 0, sizeof(j1));
        memset(&j2, 0, sizeof(j2));
        if (rc == PERLZ_OK) {
            rc = perlz_prog_register_fn(prog, "host_greet", test_host_greet, (void *)"RUN");
        }
        if (rc == PERLZ_OK) {
            j1.prog = prog;
            j2.prog = prog;
            (void)pthread_create(&t1, NULL, host_run_worker, &j1);
            (void)pthread_create(&t2, NULL, host_run_worker, &j2);
            (void)pthread_join(t1, NULL);
            (void)pthread_join(t2, NULL);
        }
        perlz_prog_destroy(prog);
        if (rc == PERLZ_OK && j1.rc == PERLZ_OK && j2.rc == PERLZ_OK &&
            j1.out && strcmp(j1.out, "RUN:thr:77\n") == 0 &&
            j2.out && strcmp(j2.out, "RUN:thr:77\n") == 0) {
            g_pass++;
        } else {
            g_fail++;
            fprintf(stderr, "  [FAIL] 2-host-thread concurrent perlz_run (rc=%d, r1=%d, r2=%d)\n",
                    (int)rc, (int)j1.rc, (int)j2.rc);
        }
        perlz_free(j1.out);
        perlz_free(j2.out);
    }

    /* =========================================================================
     * PHASE 4a: Sandbox ALLOW_IO Gate, Binary-Safe I/O, Thread-Local Handles,
     *           Lexical $_, Standalone m///s///, and -n/-p Semantics
     * ========================================================================= */

    /* 22. ALLOW_IO=0 (default) fails closed with PERLZ_ERR_PERM */
    {
        const char *io_code = "my $fh = open('r', '/etc/hostname');";
        perlz_result_t res;
        utility_i32_t rc = perlz_eval_cstr(NULL, io_code, &res);
        if (rc == PERLZ_ERR_PERM && res.status_code == PERLZ_ERR_PERM) {
            g_pass++;
        } else {
            g_fail++;
            fprintf(stderr, "  [FAIL] ALLOW_IO=0 must fail closed with PERLZ_ERR_PERM (got %d)\n", (int)rc);
        }
    }

    /* 23. Shell-pipe open("|cmd") mode rejected even when ALLOW_IO=1 */
    {
        const char *pipe_code = "my $fh = open('|id', '/bin/true');";
        perlz_cfg_t cfg;
        perlz_result_t res;
        perlz_cfg_init(&cfg);
        cfg.flags |= PERLZ_CFG_FLAG_ALLOW_IO;
        if (perlz_eval_cstr(&cfg, pipe_code, &res) == PERLZ_ERR_RUNTIME) {
            g_pass++;
        } else {
            g_fail++;
            fprintf(stderr, "  [FAIL] pipe open mode must be rejected\n");
        }
    }

    /* 24. Binary-safe fread() preserves embedded NULs & EOF without trailing '\n' */
    {
        const char *tpath = "/tmp/perlz_test_bin.dat";
        FILE *fp = fopen(tpath, "wb");
        const char raw_bytes[12] = {'a', '\0', 'b', 'c', '\n', 'x', '\0', 'y', 'z', '1', '2', '3'};
        perlz_prog_t *prog = NULL;
        perlz_cfg_t cfg;
        char *out = NULL;
        size_t out_len = 0U;
        const char *code =
            "my $fh = open('rb', '/tmp/perlz_test_bin.dat'); "
            "my $l1 = readline($fh); "
            "my $l2 = readline($fh); "
            "my $l3 = readline($fh); "
            "chomp($l1); "
            "close($fh); "
            "say length($l1), '|', length($l2), '|', defined($l3);";
        utility_i32_t rc = PERLZ_ERR_RUNTIME;
        if (fp) {
            (void)fwrite(raw_bytes, 1U, sizeof(raw_bytes), fp);
            fclose(fp);
        }
        perlz_cfg_init(&cfg);
        cfg.flags |= PERLZ_CFG_FLAG_ALLOW_IO;
        if (perlz_compile(&cfg, code, strlen(code), &prog, NULL) == PERLZ_OK) {
            rc = perlz_run_to_buffer(prog, &cfg, &out, &out_len, NULL, NULL);
            perlz_prog_destroy(prog);
        }
        (void)remove(tpath);
        /* l1: "a\0bc\n" -> chomp -> len 4; l2: "x\0yz123" (no \n) -> len 7; l3: undef -> "" */
        if (rc == PERLZ_OK && out && strcmp(out, "4|7|\n") == 0) {
            g_pass++;
        } else {
            g_fail++;
            fprintf(stderr, "  [FAIL] binary-safe embedded-NUL readline (rc=%d, out=[%s])\n",
                    (int)rc, out ? out : "(null)");
        }
        perlz_free(out);
    }

    /* 25. Huge-line max_thr_mem cap fails closed cleanly */
    {
        const char *tpath = "/tmp/perlz_test_huge.dat";
        FILE *fp = fopen(tpath, "wb");
        char chunk[256];
        int k;
        perlz_prog_t *prog = NULL;
        perlz_cfg_t cfg;
        char *out = NULL;
        size_t out_len = 0U;
        const char *code =
            "my $fh = open('rb', '/tmp/perlz_test_huge.dat'); "
            "my $line = readline($fh); say length($line);";
        utility_i32_t rc = PERLZ_OK;
        memset(chunk, 'A', sizeof(chunk));
        if (fp) {
            for (k = 0; k < 400; k++) (void)fwrite(chunk, 1U, sizeof(chunk), fp); /* ~100 KB line */
            fclose(fp);
        }
        perlz_cfg_init(&cfg);
        cfg.flags |= PERLZ_CFG_FLAG_ALLOW_IO;
        cfg.max_thr_mem = (utility_u64_t)(32U * 1024U);
        if (perlz_compile(&cfg, code, strlen(code), &prog, NULL) == PERLZ_OK) {
            rc = perlz_run_to_buffer(prog, &cfg, &out, &out_len, NULL, NULL);
            perlz_prog_destroy(prog);
        }
        (void)remove(tpath);
        perlz_free(out);
        if (rc == PERLZ_ERR_LIMIT) {
            g_pass++;
        } else {
            g_fail++;
            fprintf(stderr, "  [FAIL] huge-line max_thr_mem cap (expected PERLZ_ERR_LIMIT, got %d)\n", (int)rc);
        }
    }

    /* 26. Max open files cap (16) fails closed & auto-closes all handles on teardown */
    {
        const char *tpath = "/tmp/perlz_test_maxfd.dat";
        FILE *fp = fopen(tpath, "wb");
        perlz_prog_t *prog = NULL;
        perlz_cfg_t cfg;
        char *out = NULL;
        size_t out_len = 0U;
        const char *code =
            "my $i = 0; "
            "while ($i < 20) { my $f = open('rb', '/tmp/perlz_test_maxfd.dat'); $i += 1; }";
        utility_i32_t rc = PERLZ_OK;
        if (fp) { (void)fwrite("hi\n", 1U, 3U, fp); fclose(fp); }
        perlz_cfg_init(&cfg);
        cfg.flags |= PERLZ_CFG_FLAG_ALLOW_IO;
        if (perlz_compile(&cfg, code, strlen(code), &prog, NULL) == PERLZ_OK) {
            rc = perlz_run_to_buffer(prog, &cfg, &out, &out_len, NULL, NULL);
            perlz_prog_destroy(prog);
        }
        (void)remove(tpath);
        perlz_free(out);
        if (rc == PERLZ_ERR_LIMIT) {
            g_pass++;
        } else {
            g_fail++;
            fprintf(stderr, "  [FAIL] max open files cap (expected PERLZ_ERR_LIMIT, got %d)\n", (int)rc);
        }
    }

    /* 27. File handle rejected in chan_send() (zero cross-thread FILE* sharing) */
    {
        const char *tpath = "/tmp/perlz_test_fhchan.dat";
        FILE *fp = fopen(tpath, "wb");
        perlz_prog_t *prog = NULL;
        perlz_cfg_t cfg;
        char *out = NULL;
        size_t out_len = 0U;
        const char *code =
            "my $ch = chan(2); "
            "my $fh = open('rb', '/tmp/perlz_test_fhchan.dat'); "
            "chan_send($ch, $fh);";
        utility_i32_t rc = PERLZ_OK;
        if (fp) { (void)fwrite("x\n", 1U, 2U, fp); fclose(fp); }
        perlz_cfg_init(&cfg);
        cfg.flags |= PERLZ_CFG_FLAG_ALLOW_IO;
        if (perlz_compile(&cfg, code, strlen(code), &prog, NULL) == PERLZ_OK) {
            rc = perlz_run_to_buffer(prog, &cfg, &out, &out_len, NULL, NULL);
            perlz_prog_destroy(prog);
        }
        (void)remove(tpath);
        perlz_free(out);
        if (rc != PERLZ_OK) {
            g_pass++;
        } else {
            g_fail++;
            fprintf(stderr, "  [FAIL] file handle must be rejected by chan_send()\n");
        }
    }

    /* 28. Lexical $_ + standalone m/// & s/// + postfix next/last (-p semantics) */
    {
        const char *tpath = "/tmp/perlz_test_oneliner.dat";
        FILE *fp = fopen(tpath, "wb");
        perlz_prog_t *prog = NULL;
        perlz_cfg_t cfg;
        char *out = NULL;
        size_t out_len = 0U;
        const char *code =
            "my $fh = open('rb', '/tmp/perlz_test_oneliner.dat'); "
            "while (1) { "
            "  my $_ = readline($fh); "
            "  if (!defined($_)) { last; } "
            "  next if m/^#/; "
            "  last if m/^STOP/; "
            "  s/foo/bar/g; "
            "  print $_; "
            "} "
            "close($fh);";
        utility_i32_t rc = PERLZ_ERR_RUNTIME;
        if (fp) {
            (void)fputs("# comment skipped\nfoo one foo\nSTOP here\nfoo never\n", fp);
            fclose(fp);
        }
        perlz_cfg_init(&cfg);
        cfg.flags |= PERLZ_CFG_FLAG_ALLOW_IO;
        if (perlz_compile(&cfg, code, strlen(code), &prog, NULL) == PERLZ_OK) {
            rc = perlz_run_to_buffer(prog, &cfg, &out, &out_len, NULL, NULL);
            perlz_prog_destroy(prog);
        }
        (void)remove(tpath);
        if (rc == PERLZ_OK && out && strcmp(out, "bar one bar\n") == 0) {
            g_pass++;
        } else {
            g_fail++;
            fprintf(stderr, "  [FAIL] standalone m/// s/// next/last -p semantics (rc=%d, out=[%s])\n",
                    (int)rc, out ? out : "(null)");
        }
        perlz_free(out);
    }

    /* =========================================================================
     * PHASE 4b: Layer 0 Systems Intrinsics (sha256, gzip/xz/zstd, diff, http_get)
     * ========================================================================= */

    /* 29. Pure-compute intrinsics work with ALLOW_IO=0 & ALLOW_NET=0 */
    check_run_eq("sha256('') matches FIPS 180-4 vector with ALLOW_IO=0, ALLOW_NET=0",
                 "say sha256('');",
                 "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\n");

    check_run_eq("gzip, zstd, xz round-trip + diff_unified (sandboxed, ALLOW_IO=0)",
                 "my $msg = 'omnivault_perlz_layer0_payload_0123456789'; "
                 "my $g = gzip_dec(gzip_enc($msg)); "
                 "my $z = zstd_dec(zstd_enc($msg)); "
                 "my $x = xz_dec(xz_enc($msg)); "
                 "my $d = diff_unified(\"alpha\\nbeta\\n\", \"alpha\\ngamma\\n\"); "
                 "say ($g eq $msg), '|', ($z eq $msg), '|', ($x eq $msg), '|', ($d =~ /-beta/);",
                 "1|1|1|1\n");

    /* 30. Binary round-trip with embedded NUL bytes (zero strlen() in codecs) */
    {
        const char *tpath = "/tmp/perlz_test_bincodec.dat";
        FILE *fp = fopen(tpath, "wb");
        const char raw[10] = {'P', '\0', 'E', 'R', '\0', 'L', 'Z', '\0', '!', '\n'};
        perlz_prog_t *prog = NULL;
        perlz_cfg_t cfg;
        char *out = NULL;
        size_t out_len = 0U;
        const char *code =
            "my $fh = open('rb', '/tmp/perlz_test_bincodec.dat'); "
            "my $b = readline($fh); close($fh); "
            "my $g = gzip_dec(gzip_enc($b)); "
            "my $z = zstd_dec(zstd_enc($b)); "
            "my $x = xz_dec(xz_enc($b)); "
            "say length($b), '|', ($g eq $b), '|', ($z eq $b), '|', ($x eq $b);";
        utility_i32_t rc = PERLZ_ERR_RUNTIME;
        if (fp) { (void)fwrite(raw, 1U, sizeof(raw), fp); fclose(fp); }
        perlz_cfg_init(&cfg);
        cfg.flags |= PERLZ_CFG_FLAG_ALLOW_IO;
        if (perlz_compile(&cfg, code, strlen(code), &prog, NULL) == PERLZ_OK) {
            rc = perlz_run_to_buffer(prog, &cfg, &out, &out_len, NULL, NULL);
            perlz_prog_destroy(prog);
        }
        (void)remove(tpath);
        if (rc == PERLZ_OK && out && strcmp(out, "10|1|1|1\n") == 0) {
            g_pass++;
        } else {
            g_fail++;
            fprintf(stderr, "  [FAIL] binary embedded-NUL codec round-trip (rc=%d, out=[%s])\n",
                    (int)rc, out ? out : "(null)");
        }
        perlz_free(out);
    }

    /* 31. GZIP decompression bomb hits max_thr_mem cleanly */
    {
        /* Compress 80 KB of 'A' into a tiny gzip payload, then decompress under 32 KB cap */
        const char *code =
            "my $s = 'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'; "
            "my $i = 0; while ($i < 11) { $s = $s . $s; $i += 1; } "
            "my $gz = gzip_enc($s); "
            "my $out = gzip_dec($gz); say length($out);";
        perlz_prog_t *prog = NULL;
        perlz_cfg_t cfg;
        char *out = NULL;
        size_t out_len = 0U;
        utility_i32_t rc = PERLZ_OK;
        perlz_cfg_init(&cfg);
        cfg.max_thr_mem = (utility_u64_t)(48U * 1024U);
        if (perlz_compile(&cfg, code, strlen(code), &prog, NULL) == PERLZ_OK) {
            rc = perlz_run_to_buffer(prog, &cfg, &out, &out_len, NULL, NULL);
            perlz_prog_destroy(prog);
        }
        perlz_free(out);
        if (rc == PERLZ_ERR_LIMIT) {
            g_pass++;
        } else {
            g_fail++;
            fprintf(stderr, "  [FAIL] gzip bomb cap (expected PERLZ_ERR_LIMIT, got %d)\n", (int)rc);
        }
    }

    /* 32. 4-worker parallel codec/hash/diff concurrency proof (TSan-clean!) */
    {
        char script[1024];
        const char *p1 =
            "sub cwork($in, $out) { "
            "  while (1) { "
            "    my $s = chan_recv($in); if (!defined($s)) { last; } "
            "    my $g = gzip_dec(gzip_enc($s)); "
            "    my $z = zstd_dec(zstd_enc($s)); "
            "    my $h = sha256($s); "
            "    my $d = diff_unified(\"a\\n\", \"b\\n\"); "
            "    if (($g eq $s) && ($z eq $s) && (length($h) == 64) && (length($d) > 0)) { "
            "      chan_send($out, 1); "
            "    } "
            "  } "
            "} ";
        const char *p2 =
            "my $in = chan(4); my $out = chan(32); "
            "my $w = 0; while ($w < 4) { spawn cwork($in, $out); $w += 1; } "
            "my $i = 0; while ($i < 16) { chan_send($in, \"blob_$i\"); $i += 1; } "
            "chan_close($in); join_all(); chan_close($out); "
            "my $ok = 0; while (1) { my $v = chan_recv($out); if (!defined($v)) { last; } $ok += $v; } "
            "say $ok;";
        (void)snprintf(script, sizeof(script), "%s%s", p1, p2);
        check_run_eq("4-worker parallel gzip/zstd/sha256/diff_unified (TSan-clean)",
                     script, "16\n");
    }

    /* 33. http_get ALLOW_NET=0 fails closed with PERLZ_ERR_PERM */
    {
        perlz_result_t res;
        utility_i32_t rc = perlz_eval_cstr(NULL, "my $b = http_get('http://127.0.0.1:1/');", &res);
        if (rc == PERLZ_ERR_PERM && res.status_code == PERLZ_ERR_PERM) {
            g_pass++;
        } else {
            g_fail++;
            fprintf(stderr, "  [FAIL] http_get ALLOW_NET=0 must return PERLZ_ERR_PERM (got %d)\n", (int)rc);
        }
    }

    /* 34. http_get URL CR/LF header-injection rejection */
    {
        perlz_cfg_t cfg;
        perlz_result_t res;
        perlz_cfg_init(&cfg);
        cfg.flags |= PERLZ_CFG_FLAG_ALLOW_NET;
        if (perlz_eval_cstr(&cfg, "my $b = http_get(\"http://127.0.0.1/a\\r\\nX-Bad: 1\");", &res) == PERLZ_ERR_RUNTIME) {
            g_pass++;
        } else {
            g_fail++;
            fprintf(stderr, "  [FAIL] http_get must reject CR/LF in URL\n");
        }
    }

    /* 35. Offline 127.0.0.1 ephemeral-port loopback HTTP GET (normal fetch) */
    {
        loopback_srv_t srv;
        pthread_t stid;
        if (start_loopback_http(&srv, &stid, 0) == 0) {
            char code[256];
            perlz_prog_t *prog = NULL;
            perlz_cfg_t cfg;
            char *out = NULL;
            size_t out_len = 0U;
            utility_i32_t rc = PERLZ_ERR_RUNTIME;
            (void)snprintf(code, sizeof(code),
                           "say http_get('http://127.0.0.1:%u/test');", (unsigned int)srv.port);
            perlz_cfg_init(&cfg);
            cfg.flags |= PERLZ_CFG_FLAG_ALLOW_NET;
            if (perlz_compile(&cfg, code, strlen(code), &prog, NULL) == PERLZ_OK) {
                rc = perlz_run_to_buffer(prog, &cfg, &out, &out_len, NULL, NULL);
                perlz_prog_destroy(prog);
            }
            (void)pthread_join(stid, NULL);
            close(srv.listen_fd);
            if (rc == PERLZ_OK && out && strcmp(out, "perlz_loopback_ok\n") == 0) {
                g_pass++;
            } else {
                g_fail++;
                fprintf(stderr, "  [FAIL] offline loopback http_get (rc=%d, out=[%s])\n",
                        (int)rc, out ? out : "(null)");
            }
            perlz_free(out);
        } else {
            g_fail++;
            fprintf(stderr, "  [FAIL] could not start loopback HTTP responder\n");
        }
    }

    /* 36. Offline loopback oversized HTTP body hits max_thr_mem (PERLZ_ERR_LIMIT) */
    {
        loopback_srv_t srv;
        pthread_t stid;
        if (start_loopback_http(&srv, &stid, 1) == 0) {
            char code[256];
            perlz_prog_t *prog = NULL;
            perlz_cfg_t cfg;
            char *out = NULL;
            size_t out_len = 0U;
            utility_i32_t rc = PERLZ_OK;
            (void)snprintf(code, sizeof(code),
                           "my $b = http_get('http://127.0.0.1:%u/bomb'); say length($b);",
                           (unsigned int)srv.port);
            perlz_cfg_init(&cfg);
            cfg.flags |= PERLZ_CFG_FLAG_ALLOW_NET;
            cfg.max_thr_mem = (utility_u64_t)(32U * 1024U);
            if (perlz_compile(&cfg, code, strlen(code), &prog, NULL) == PERLZ_OK) {
                rc = perlz_run_to_buffer(prog, &cfg, &out, &out_len, NULL, NULL);
                perlz_prog_destroy(prog);
            }
            (void)pthread_join(stid, NULL);
            close(srv.listen_fd);
            perlz_free(out);
            if (rc == PERLZ_ERR_LIMIT) {
                g_pass++;
            } else {
                g_fail++;
                fprintf(stderr, "  [FAIL] loopback HTTP body bomb (expected PERLZ_ERR_LIMIT, got %d)\n", (int)rc);
            }
        } else {
            g_fail++;
            fprintf(stderr, "  [FAIL] could not start loopback HTTP bomb responder\n");
        }
    }

    /* =========================================================================
     * PHASE 4c: Pure-Perl .pm Static Linking, Layer 0 Virtual Shims,
     *           O(1) Static Object Dispatch (`bless`), & Hard Fail-Closed Gates
     * ========================================================================= */

    /* 37. Zero-cost pragmas + `use constant` + virtual Layer 0 modules (ALLOW_IO=0) */
    check_run_eq("pragmas, use constant, & virtual Digest::SHA/Compress::Zstd/Gzip/Text::Diff",
                 "use strict; use warnings; use utf8; use v5.36; "
                 "use constant MULT => 7; "
                 "use Digest::SHA qw(sha256_hex); "
                 "use Compress::Zstd qw(zstd_compress zstd_decompress); "
                 "use IO::Compress::Gzip qw(gzip); "
                 "use IO::Uncompress::Gunzip qw(gunzip); "
                 "use Text::Diff qw(diff); "
                 "my $s = 'virtual_mod_ok'; "
                 "my $z = zstd_decompress(zstd_compress($s)); "
                 "my $g = gunzip(gzip($s)); "
                 "my $h = sha256_hex(''); "
                 "my $d = diff(\"x\\n\", \"y\\n\"); "
                 "say (MULT * 6), '|', ($z eq $s), '|', ($g eq $s), '|', length($h), '|', ($d =~ /-x/);",
                 "42|1|1|64|1\n");

    /* 38. Hard fail-closed compile-time rejections (XS, eval, BEGIN, tie, AUTOLOAD, &{}) */
    check_compile_fails("reject binary XSLoader", "use XSLoader;");
    check_compile_fails("reject binary DynaLoader", "use DynaLoader;");
    check_compile_fails("reject string eval", "my $x = eval('1+1');");
    check_compile_fails("reject arbitrary BEGIN block", "BEGIN { say 'no'; }");
    check_compile_fails("reject tie()", "my $x = tie(1);");
    check_compile_fails("reject sub AUTOLOAD", "sub AUTOLOAD($x) { return $x; }");
    check_compile_fails("reject symbolic reference &{}", "my $f = 'x'; &{$f}();");

    /* 39. ALLOW_IO=0 blocks .pm loading with PERLZ_ERR_PERM */
    {
        perlz_result_t res;
        utility_i32_t rc = perlz_eval_cstr(NULL, "use Some::DiskMod;", &res);
        if (rc == PERLZ_ERR_PERM && res.status_code == PERLZ_ERR_PERM) {
            g_pass++;
        } else {
            g_fail++;
            fprintf(stderr, "  [FAIL] ALLOW_IO=0 .pm import must return PERLZ_ERR_PERM (got %d)\n", (int)rc);
        }
    }

    /* 39b. ALLOW_IO=1 with empty inc_dirs must NEVER implicitly search '.' (CVE-2016-1238) */
    {
        perlz_cfg_t cfg;
        perlz_prog_t *prog = NULL;
        perlz_result_t res;
        FILE *fp = fopen("DotLeakMod.pm", "wb");
        if (fp) { (void)fputs("package DotLeakMod; 1;\n", fp); fclose(fp); }
        perlz_cfg_init(&cfg);
        cfg.flags |= PERLZ_CFG_FLAG_ALLOW_IO;
        if (perlz_compile(&cfg, "use DotLeakMod;", 15U, &prog, &res) == PERLZ_ERR_COMPILE) {
            g_pass++;
        } else {
            g_fail++;
            fprintf(stderr, "  [FAIL] must NOT implicitly search '.' when inc_dirs is empty\n");
        }
        perlz_prog_destroy(prog);
        (void)remove("DotLeakMod.pm");
    }

    /* 40. Multi-file .pm import + Exporter + `our` + cyclic `use` fail-closed + 4-worker TSan */
    {
        const char *inc_dir = "/tmp/perlz_test_mods";
        const char *inc_list[1];
        FILE *fp;
        inc_list[0] = inc_dir;
        (void)mkdir(inc_dir, 0755);

        /* Write MathUtil.pm with Exporter (@EXPORT + @EXPORT_OK), `our $VER`, and blessed class */
        fp = fopen("/tmp/perlz_test_mods/MathUtil.pm", "wb");
        if (fp) {
            (void)fputs(
                "package MathUtil;\n"
                "use strict;\n"
                "use Exporter 'import';\n"
                "our @EXPORT = qw(triple);\n"
                "our @EXPORT_OK = qw(bump);\n"
                "our $VER = 100;\n"
                "sub triple($x) { return $x * 3 + $VER; }\n"
                "sub bump($x) { return $x + 1; }\n"
                "1;\n", fp);
            fclose(fp);
        }
        /* Write BaseObj.pm & ChildObj.pm for O(1) bless + `use parent` dispatch */
        fp = fopen("/tmp/perlz_test_mods/BaseObj.pm", "wb");
        if (fp) {
            (void)fputs(
                "package BaseObj;\n"
                "sub new($class, $v) { return bless({ 'v' => $v }, $class); }\n"
                "sub val($self) { return $self->{'v'}; }\n"
                "sub kind($self) { return 'base'; }\n"
                "1;\n", fp);
            fclose(fp);
        }
        fp = fopen("/tmp/perlz_test_mods/ChildObj.pm", "wb");
        if (fp) {
            (void)fputs(
                "package ChildObj;\n"
                "use BaseObj;\n"
                "use parent 'BaseObj';\n"
                "sub kind($self) { return 'child'; }\n"
                "sub doubled($self) { return $self->{'v'} * 2; }\n"
                "1;\n", fp);
            fclose(fp);
        }
        /* Write cyclic CycleA.pm <-> CycleB.pm */
        fp = fopen("/tmp/perlz_test_mods/CycleA.pm", "wb");
        if (fp) { (void)fputs("package CycleA; use CycleB; 1;\n", fp); fclose(fp); }
        fp = fopen("/tmp/perlz_test_mods/CycleB.pm", "wb");
        if (fp) { (void)fputs("package CycleB; use CycleA; 1;\n", fp); fclose(fp); }

        /* 40a. Cyclic import must fail closed at compile time */
        {
            perlz_cfg_t cfg;
            perlz_prog_t *prog = NULL;
            perlz_result_t res;
            perlz_cfg_init(&cfg);
            cfg.flags |= PERLZ_CFG_FLAG_ALLOW_IO;
            cfg.inc_dirs = inc_list;
            cfg.inc_dir_count = 1U;
            if (perlz_compile(&cfg, "use CycleA;", 11U, &prog, &res) == PERLZ_ERR_COMPILE) {
                g_pass++;
            } else {
                g_fail++;
                fprintf(stderr, "  [FAIL] cyclic .pm import must fail closed\n");
            }
            perlz_prog_destroy(prog);
        }

        /* 40b. Multi-file .pm + Exporter + `our` + O(1) bless/parent + 4-worker TSan concurrency */
        {
            char script[1024];
            const char *p1 =
                "use MathUtil qw(triple bump); "
                "use ChildObj; "
                "sub mwork($in, $out) { "
                "  while (1) { "
                "    my $n = chan_recv($in); if (!defined($n)) { last; } "
                "    my $obj = ChildObj->new(bump($n)); "
                "    my $r = triple($obj->val()) + $obj->doubled(); "
                "    if ($obj->kind() eq 'child') { chan_send($out, $r); } "
                "  } "
                "} ";
            const char *p2 =
                "my $in = chan(4); my $out = chan(32); "
                "my $w = 0; while ($w < 4) { spawn mwork($in, $out); $w += 1; } "
                "my $i = 1; while ($i <= 4) { chan_send($in, $i); $i += 1; } "
                "chan_close($in); join_all(); chan_close($out); "
                "my $sum = 0; while (1) { my $v = chan_recv($out); if (!defined($v)) { last; } $sum += $v; } "
                "say $sum;";
            perlz_cfg_t cfg;
            perlz_prog_t *prog = NULL;
            perlz_result_t res;
            char *out = NULL;
            size_t out_len = 0U;
            utility_i32_t rc;
            (void)snprintf(script, sizeof(script), "%s%s", p1, p2);
            perlz_cfg_init(&cfg);
            cfg.flags |= PERLZ_CFG_FLAG_ALLOW_IO;
            cfg.inc_dirs = inc_list;
            cfg.inc_dir_count = 1U;
            rc = perlz_compile(&cfg, script, strlen(script), &prog, &res);
            if (rc == PERLZ_OK) {
                rc = perlz_run_to_buffer(prog, &cfg, &out, &out_len, NULL, &res);
                perlz_prog_destroy(prog);
            }
            /* For i=1..4 -> n+1 = 2,3,4,5 -> triple(x)+2x = 5x+100 = 110+115+120+125 = 470 */
            if (rc == PERLZ_OK && out && strcmp(out, "470\n") == 0) {
                g_pass++;
            } else {
                g_fail++;
                fprintf(stderr, "  [FAIL] .pm + Exporter + our + O(1) bless + 4-worker TSan (rc=%d, msg=%s, out=[%s])\n",
                        (int)rc, res.err_msg, out ? out : "(null)");
            }
            perlz_free(out);
        }

        (void)remove("/tmp/perlz_test_mods/MathUtil.pm");
        (void)remove("/tmp/perlz_test_mods/BaseObj.pm");
        (void)remove("/tmp/perlz_test_mods/ChildObj.pm");
        (void)remove("/tmp/perlz_test_mods/CycleA.pm");
        (void)remove("/tmp/perlz_test_mods/CycleB.pm");
        (void)rmdir(inc_dir);
    }

    printf("PERLZ_PHASE1_4C_TESTS: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
