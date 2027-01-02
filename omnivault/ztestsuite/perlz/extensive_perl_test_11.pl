#!/usr/local/bin/perlz
use strict;
use warnings;

# Suite 11: Lexer Torture, Special Sigils & Container/Closure Stress
my $t_pass = 0;
my $t_fail = 0;

sub check_ok {
    my ($cond, $label) = @_;
    if ($cond) {
        $t_pass++;
    } else {
        $t_fail++;
        print "FAIL: $label\n";
    }
}

sub check_num {
    my ($got, $exp, $label) = @_;
    if (defined $got && defined $exp && $got == $exp) {
        $t_pass++;
    } else {
        $t_fail++;
        print "FAIL: $label\n";
    }
}

sub check_str {
    my ($got, $exp, $label) = @_;
    if (defined $got && defined $exp && $got eq $exp) {
        $t_pass++;
    } else {
        $t_fail++;
        print "FAIL: $label\n";
    }
}

# 1. Dense disambiguation: division vs bare regex vs defined-or (// and //=)
my $num = 84;
my $den = 2;
my $quot = $num / $den // 1;
check_num($quot, 42, "div followed by //");

my $undef_x;
my $res_def = $undef_x // ($num / $den);
check_num($res_def, 42, "// followed by div");

my $opt;
$opt //= 100 / 4;
check_num($opt, 25, "//= with division RHS");

my $re_src = "a/b #c";
check_ok($re_src =~ /a\/b #c/, "bare regex with escaped slash and literal #");
check_ok($re_src !~ /z\/y #x/, "negated bare regex with escaped slash and #");

# 2. Special punctuation sigils ($#arr, $/, $!, $?, $_, @_)
my @sig_arr = (10, 20, 30, 40, 50);
check_num($#sig_arr, 4, "sigil \$#sig_arr");
check_str($/, "\n", "sigil \$/ newline");
check_num($?, 0, "sigil \$? zero");
check_str($!, "", "sigil \$! empty");

sub check_args_count {
    my @copy = @_;
    return scalar(@copy);
}
check_num(check_args_count(1, 2, 3, 4), 4, "sigil \@_ count");

# 3. Deep nested structures
my $deep = {
    a => [
        { b => [1, { c => "ok_deep" }] },
    ],
};
check_str($deep->{a}->[0]->{b}->[1]->{c}, "ok_deep", "5-level nested deref");

# 4. Bounded memory & refcount stress (arrays, splice, hashes, regex, closures)
my @big = (1 .. 1000);
check_num(scalar(@big), 1000, "1000-elem range alloc");
check_num($big[0], 1, "big[0]");
check_num($big[-1], 1000, "big[-1]");

my @mid = splice(@big, 400, 200, 9999);
check_num(scalar(@mid), 200, "splice removed 200");
check_num(scalar(@big), 801, "splice resized to 801");
check_num($big[400], 9999, "splice inserted sentinel");

my %hstress = ();
for (my $hi = 0; $hi < 250; $hi++) {
    my $hk = "k_$hi";
    $hstress{$hk} = $hi * 2;
}
check_num($hstress{k_0}, 0, "hash stress k_0");
check_num($hstress{k_249}, 498, "hash stress k_249");
for (my $dj = 0; $dj < 125; $dj++) {
    my $dk = "k_$dj";
    delete($hstress{$dk});
}
my @rem_keys = keys(%hstress);
check_num(scalar(@rem_keys), 125, "hash stress delete half");

# Closure + regex batch stress (exercises refcount churn under ASan)
sub mk_accum {
    my $acc = shift // 0;
    return sub {
        my ($delta) = @_;
        $acc += $delta;
        return $acc;
    };
}
my $cl_sum = 0;
for (my $ci = 0; $ci < 50; $ci++) {
    my $fn = mk_accum($ci);
    $fn->(1);
    $cl_sum += $fn->(2);
    my $tok = "item_$ci";
    if ($tok =~ /^item_(\d+)$/) {
        $cl_sum += $1;
    }
}
check_num($cl_sum, 2600, "50-closure + regex stress sum");

my $t_total = $t_pass + $t_fail;
print "RESULT: PASS $t_pass/$t_total FAIL $t_fail\n";
exit($t_fail > 0 ? 1 : 0);
