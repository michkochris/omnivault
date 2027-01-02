#!/usr/local/bin/perlz
use strict;
use warnings;

# Suite 05: Hashes, References & Nested Structures (100% self-contained)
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

# 1. Hash creation, lookup, exists, defined, delete, keys, values
my %h = (
    alpha => 1,
    beta  => 2,
    gamma => 3,
);
check_num($h{beta}, 2, "hash lookup");
check_ok(exists($h{alpha}), "exists true");
check_ok(!exists($h{delta}), "exists false");

$h{delta} = undef;
check_ok(exists($h{delta}), "exists true on undef val");
check_ok(!defined($h{delta}), "defined false on undef val");

my $del = delete($h{beta});
check_num($del, 2, "delete returns old val");
check_ok(!exists($h{beta}), "delete removes key");

my @ks = sort keys(%h);
check_str(join(",", @ks), "alpha,delta,gamma", "sorted keys");
delete($h{delta});
my @vs = sort { $a <=> $b } values(%h);
check_str(join(",", @vs), "1,3", "sorted values");

# 2. Anonymous [] and {} and deep -> chains
my $aref = [10, [20, 30], { key => "val" }];
check_num($aref->[0], 10, "aref->[0]");
check_num($aref->[1]->[1], 30, "aref->[1]->[1]");
check_str($aref->[2]->{key}, "val", "aref->[2]->{key}");

my $href = {
    a => [
        { b => "zero" },
        { b => "deep_hit" },
    ],
    list => [qw(one two three)],
    code => sub { return $_[0] * 3; },
};
check_str($href->{a}->[1]->{b}, "deep_hit", "deep -> chain");
check_str($href->{list}->[2], "three", "arrayref in hashref");
check_num($href->{code}->(7), 21, "coderef in hashref");

# 3. Autovivification
my $auto = {};
$auto->{lvl1}->{lvl2} = 99;
check_num($auto->{lvl1}->{lvl2}, 99, "autovivification 2-level");

# 4. ref() type checks
my $plain = 42;
check_str(ref($plain), "", "ref plain scalar");
check_str(ref($aref), "ARRAY", "ref ARRAY");
check_str(ref($href), "HASH", "ref HASH");
check_str(ref($href->{code}), "CODE", "ref CODE");

# 5. Deref @$r and %$r
my $items = ["x", "y", "z"];
my @copy_items = @$items;
check_num(scalar(@copy_items), 3, "deref @\$items count");
check_str(join(":", @copy_items), "x:y:z", "deref @\$items join");

my $u_ref = { p => 1, q => 2 };
my @uk = sort keys %$u_ref;
check_str(join(",", @uk), "p,q", "keys %\$u_ref");

my $t_total = $t_pass + $t_fail;
print "RESULT: PASS $t_pass/$t_total FAIL $t_fail\n";
exit($t_fail > 0 ? 1 : 0);
