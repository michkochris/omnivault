#!/usr/local/bin/perlz
use strict;
use warnings;

# Suite 07: Subroutines, Context & Closures (100% self-contained)
my $t_pass = 0;
my $t_fail = 0;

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

# 1. Basic sub, @_, my ($x, $y) = @_
sub add_pair {
    my ($x, $y) = @_;
    return $x + $y;
}
check_num(add_pair(17, 25), 42, "sub add_pair via \@_");

# 2. Default arg via shift // default
sub greet {
    my $who = shift // "world";
    return "hi $who";
}
check_str(greet("perlz"), "hi perlz", "sub shift with arg");
check_str(greet(), "hi world", "sub shift default //");

# 3. Recursion (factorial + fibonacci verifying frame isolation)
sub fact {
    my ($n) = @_;
    return 1 if $n <= 1;
    return $n * fact($n - 1);
}
check_num(fact(0), 1, "fact(0)");
check_num(fact(6), 720, "fact(6)");

sub fib {
    my ($n) = @_;
    return $n if $n <= 1;
    return fib($n - 1) + fib($n - 2);
}
check_num(fib(0), 0, "fib(0)");
check_num(fib(1), 1, "fib(1)");
check_num(fib(7), 13, "fib(7)");
check_num(fib(10), 55, "fib(10)");

# 4. Multi-value return into list
sub pair_vals {
    my ($base) = @_;
    return ($base, $base * 2, $base * 3);
}
my ($pv1, $pv2, $pv3) = pair_vals(5);
check_num($pv1, 5, "multi-return 1");
check_num($pv2, 10, "multi-return 2");
check_num($pv3, 15, "multi-return 3");

# 5. Anonymous coderef & callback dispatch
my $mul3 = sub {
    my ($v) = @_;
    return $v * 3;
};
check_num($mul3->(9), 27, "anon coderef call");

sub apply_fn {
    my ($fn, $arg) = @_;
    return $fn->($arg);
}
check_num(apply_fn($mul3, 12), 36, "callback dispatch");

# 6. Stateful lexical closures (two independent counters from one factory)
sub make_counter {
    my $start = shift // 0;
    return sub {
        $start++;
        return $start;
    };
}
my $c1 = make_counter(10);
my $c2 = make_counter(100);
check_num($c1->(), 11, "closure c1 #1");
check_num($c1->(), 12, "closure c1 #2");
check_num($c2->(), 101, "closure c2 #1 independent");
check_num($c1->(), 13, "closure c1 #3");
check_num($c2->(), 102, "closure c2 #2");

my $t_total = $t_pass + $t_fail;
print "RESULT: PASS $t_pass/$t_total FAIL $t_fail\n";
exit($t_fail > 0 ? 1 : 0);
