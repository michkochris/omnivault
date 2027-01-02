#!/usr/local/bin/perlz
use strict;
use warnings;

# Suite 06: Control Flow & Lexical Scoping (100% self-contained)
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

# 1. if / elsif / else
my $val = 15;
my $branch = "";
if ($val < 10) {
    $branch = "low";
} elsif ($val < 20) {
    $branch = "mid";
} else {
    $branch = "high";
}
check_str($branch, "mid", "if/elsif/else");

# 2. unless
my $flag = 0;
my $hit = 0;
unless ($flag) {
    $hit = 1;
}
check_ok($hit, "unless false");

# 3. Statement modifiers (if / unless)
my $mod_v = 0;
$mod_v = 10 if 1;
check_num($mod_v, 10, "stmt modifier if true");
$mod_v = 20 if 0;
check_num($mod_v, 10, "stmt modifier if false");
$mod_v = 30 unless 0;
check_num($mod_v, 30, "stmt modifier unless false");
$mod_v = 40 unless 1;
check_num($mod_v, 30, "stmt modifier unless true");

# 4. while & until
my $w = 0;
while ($w < 4) {
    $w++;
}
check_num($w, 4, "while loop");
until ($w == 0) {
    $w--;
}
check_num($w, 0, "until loop");

# 5. C-style for with next and last
my $sum = 0;
for (my $ci = 0; $ci < 10; $ci++) {
    next if ($ci % 2 == 0);
    last if ($ci > 6);
    $sum += $ci;
}
check_num($sum, 9, "C-style for with next/last");

# 6. for my $x (@list)
my @xs = (2, 4, 6, 8);
my $xsum = 0;
for my $xv (@xs) {
    next if $xv == 4;
    $xsum += $xv;
}
check_num($xsum, 16, "for my over @list with next");

# 7. redo inside loop
my $rcnt = 0;
my $rtries = 0;
while ($rcnt < 2) {
    $rtries++;
    if ($rtries == 1) {
        redo;
    }
    $rcnt++;
}
check_num($rtries, 3, "redo restarts iteration");
check_num($rcnt, 2, "redo completes loop");

# 8. Nested loops with inner last
my $pairs = 0;
for (my $oi = 0; $oi < 3; $oi++) {
    for (my $ii = 0; $ii < 5; $ii++) {
        last if $ii == 2;
        $pairs++;
    }
}
check_num($pairs, 6, "nested loop inner last");

# 9. Sibling block lexical isolation
my $b_out = 0;
{
    my $sib = 11;
    $b_out += $sib;
}
{
    my $sib = 22;
    $b_out += $sib;
}
check_num($b_out, 33, "sibling block my isolation");

my $t_total = $t_pass + $t_fail;
print "RESULT: PASS $t_pass/$t_total FAIL $t_fail\n";
exit($t_fail > 0 ? 1 : 0);
