#!/usr/local/bin/perlz
use strict;
use warnings;

# Suite 12: Cross-Subsystem Determinism, Modules & Embedded Parity
use MockMod;
use File::Basename;
use File::Spec;
use List::Util;
use Scalar::Util;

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

# 1. Combined pipeline: MockMod + File::Spec + File::Basename + Pike-VM regex
my $joined = File::Spec::catfile("/srv", "lib", "arch-utils_dir");
check_str(basename($joined), "arch-utils_dir", "catfile + basename");
check_str(dirname($joined), "/srv/lib", "catfile + dirname");

my $id = mock_tag();
$id =~ s/MOCK/PERLZ/;
check_str($id, "PERLZ-LAYER0", "MockMod + s///");
check_ok(mock_is_ident("omnivault_layer0"), "MockMod regex ident");

# 2. Deterministic multi-pass workload: arithmetic + closures + refs + sort + map + grep
sub make_step {
    my ($base) = @_;
    return sub {
        my ($n) = @_;
        $base = ($base + $n) % 1000;
        return $base;
    };
}

my $st = make_step(7);
my @vals = ();
for (my $i = 1; $i <= 10; $i++) {
    push(@vals, $st->($i ** 2));
}
check_num(scalar(@vals), 10, "10-step closure workload count");
check_num(List::Util::min(\@vals), 8, "min closure output");
check_num(List::Util::max(\@vals), 392, "max closure output");

my @evens = grep { $_ % 2 == 0 } @vals;
my @sorted_evens = sort { $a <=> $b } @evens;
check_num(scalar(@sorted_evens), 6, "grep + numeric sort count");
check_num($sorted_evens[0], 8, "sorted evens min");
check_num($sorted_evens[-1], 392, "sorted evens max");

# 3. Hash + eval trapping + Scalar::Util
my $rec = {
    tag   => $id,
    total => List::Util::sum(\@vals),
    ok    => 1,
};
check_ok(Scalar::Util::looks_like_number($rec->{total}), "sum looks_like_number");
check_num($rec->{total}, 1280, "deterministic closure sum");

my $trapped = eval {
    die "parity_trap\n";
};
check_ok(!defined($trapped), "eval traps die");
check_ok(defined($@) && $@ =~ /parity_trap/, "eval \$@ matches");

my $t_total = $t_pass + $t_fail;
print "RESULT: PASS $t_pass/$t_total FAIL $t_fail\n";
exit($t_fail > 0 ? 1 : 0);
