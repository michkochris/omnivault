#!/usr/local/bin/perlz
use strict;
use warnings;

# Suite 04: Arrays, Slices & List Builtins (100% self-contained)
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

# 1. Creation, scalar length, $#arr, positive & negative indexing
my @arr = (10, 20, 30, 40);
check_num(scalar(@arr), 4, "scalar(@arr)");
check_num($#arr, 3, "array last index");
check_num($arr[0], 10, "arr[0]");
check_num($arr[2], 30, "arr[2]");
check_num($arr[-1], 40, "arr[-1] negative index");
check_num($arr[-2], 30, "arr[-2] negative index");

# 2. Slices (@arr[0, 2], @arr[1, 2, 3])
my @sl1 = @arr[0, 2];
check_str(join(",", @sl1), "10,30", "array slice [0, 2]");
my @sl2 = @arr[1, 2, 3];
check_str(join(",", @sl2), "20,30,40", "array slice [1, 2, 3]");

# 3. push / pop / unshift / shift
push(@arr, 50);
check_num(scalar(@arr), 5, "push length");
check_num($arr[-1], 50, "push tail");

my $p1 = pop(@arr);
check_num($p1, 50, "pop value");
check_num(scalar(@arr), 4, "pop shrinks");

unshift(@arr, 5);
check_num($arr[0], 5, "unshift head");
check_num(scalar(@arr), 5, "unshift length");

my $s1 = shift(@arr);
check_num($s1, 5, "shift value");
check_num(scalar(@arr), 4, "shift shrinks");

# 4. splice (remove + replace)
my @sp = qw(a b c d e);
my @rem = splice(@sp, 1, 2, "X", "Y");
check_str(join(",", @rem), "b,c", "splice removed items");
check_str(join(",", @sp), "a,X,Y,d,e", "splice updated array");

# 5. reverse
my @rev = reverse(1, 2, 3, 4);
check_str(join(",", @rev), "4,3,2,1", "reverse list");

# 6. sort (ASCII default, numeric asc/desc, lex desc)
my @uns = (10, 2, 30, 4);
my @s_lex = sort @uns;
check_str(join(",", @s_lex), "10,2,30,4", "sort ASCII default");
my @s_num = sort { $a <=> $b } @uns;
check_str(join(",", @s_num), "2,4,10,30", "sort numeric asc");
my @s_desc = sort { $b <=> $a } @uns;
check_str(join(",", @s_desc), "30,10,4,2", "sort numeric desc");
my @words = qw(alpha charlie bravo);
my @w_desc = sort { $b cmp $a } @words;
check_str(join(",", @w_desc), "charlie,bravo,alpha", "sort lex desc");

# 7. map and grep
my @nums = (1, 2, 3, 4, 5);
my @dbl = map { $_ * 2 } @nums;
check_str(join("-", @dbl), "2-4-6-8-10", "map block");
my @evn = grep { $_ % 2 == 0 } @nums;
check_str(join("-", @evn), "2-4", "grep block");

# 8. List assignment with @rest and swap ($x, $y) = ($y, $x)
my @src = (100, 200, 300, 400);
my ($first, $second, @rest) = @src;
check_num($first, 100, "list assign first");
check_num($second, 200, "list assign second");
check_str(join(",", @rest), "300,400", "list assign @rest");

my $sw_a = 11;
my $sw_b = 22;
($sw_a, $sw_b) = ($sw_b, $sw_a);
check_num($sw_a, 22, "swap a");
check_num($sw_b, 11, "swap b");

my $t_total = $t_pass + $t_fail;
print "RESULT: PASS $t_pass/$t_total FAIL $t_fail\n";
exit($t_fail > 0 ? 1 : 0);
