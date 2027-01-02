#!/usr/local/bin/perlz
use strict;
use warnings;

# Suite 03: Comparisons, Truthiness & Short-Circuiting (100% self-contained)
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

# 1. Numeric comparisons & <=>
check_ok(5 == 5, "num ==");
check_ok(5 != 6, "num !=");
check_ok(4 < 5, "num <");
check_ok(5 <= 5, "num <=");
check_ok(6 > 5, "num >");
check_ok(5 >= 5, "num >=");
check_num(3 <=> 7, -1, "spaceship <");
check_num(7 <=> 7, 0, "spaceship ==");
check_num(9 <=> 7, 1, "spaceship >");

# 2. String comparisons & cmp
check_ok("abc" eq "abc", "str eq");
check_ok("abc" ne "abd", "str ne");
check_ok("abc" lt "abd", "str lt");
check_ok("abc" le "abc", "str le");
check_ok("abd" gt "abc", "str gt");
check_ok("abc" ge "abc", "str ge");
check_num("apple" cmp "banana", -1, "cmp <");
check_num("apple" cmp "apple", 0, "cmp ==");
check_num("cherry" cmp "banana", 1, "cmp >");

# 3. Truthiness
my $u_val;
check_ok(!$u_val, "undef is falsy");
check_ok(!0, "0 is falsy");
check_ok(!"", "empty string is falsy");
check_ok(!"0", "string '0' is falsy");
check_ok(1, "1 is truthy");
check_ok(-1, "-1 is truthy");
check_ok("00", "'00' is truthy");
check_ok("false", "'false' is truthy");

# 4. Short-circuiting &&, ||, and, or, not
my $side = 0;
sub bump {
    $side++;
    return 1;
}
my $r1 = 0 && bump();
check_num($side, 0, "&& short-circuits on false LHS");
my $r2 = 1 || bump();
check_num($side, 0, "|| short-circuits on true LHS");
my $r3 = 1 && bump();
check_num($side, 1, "&& evaluates RHS on true LHS");
my $r4 = 0 || bump();
check_num($side, 2, "|| evaluates RHS on false LHS");
check_ok(not 0, "not 0 is true");
check_ok((1 and 2), "and truthy");
check_ok((0 or 1), "or truthy");

# 5. Defined-or (//) & compound logical assignments (//=, ||=, &&=)
my $d_undef;
my $d_zero = 0;
my $d_empty = "";
check_str($d_undef // "fallback", "fallback", "// on undef");
check_num($d_zero // 99, 0, "// preserves 0");
check_str($d_empty // "fallback", "", "// preserves empty string");

$d_undef //= "set_once";
check_str($d_undef, "set_once", "//= assigns undef");
$d_undef //= "ignored";
check_str($d_undef, "set_once", "//= keeps defined");
$d_zero //= 77;
check_num($d_zero, 0, "//= preserves 0");

my $or_v = 0;
$or_v ||= 42;
check_num($or_v, 42, "||= assigns falsy");
$or_v ||= 99;
check_num($or_v, 42, "||= keeps truthy");

my $and_v = 10;
$and_v &&= 20;
check_num($and_v, 20, "&&= replaces truthy");
my $and_f = 0;
$and_f &&= 99;
check_num($and_f, 0, "&&= keeps falsy");

# 6. Ternary ?: (including nested)
my $score = 85;
my $grade = ($score >= 90) ? "A" : (($score >= 80) ? "B" : "C");
check_str($grade, "B", "nested ternary");
check_num(1 ? 10 : 20, 10, "ternary true branch");
check_num(0 ? 10 : 20, 20, "ternary false branch");

# 7. Range operator ..
my @rng = (1 .. 5);
check_num(scalar(@rng), 5, "range 1..5 count");
check_num($rng[0], 1, "range elem 0");
check_num($rng[4], 5, "range elem 4");
check_str(join(",", @rng), "1,2,3,4,5", "range join");

my $t_total = $t_pass + $t_fail;
print "RESULT: PASS $t_pass/$t_total FAIL $t_fail\n";
exit($t_fail > 0 ? 1 : 0);
