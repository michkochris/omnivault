#!/usr/local/bin/perlz
use strict;
use warnings;

# Suite 01: Scalars, Literals & Arithmetic (100% self-contained)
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

sub check_float {
    my ($got, $exp, $label) = @_;
    my $diff = $got - $exp;
    if ($diff < 0) {
        $diff = -$diff;
    }
    if ($diff < 0.0001) {
        $t_pass++;
    } else {
        $t_fail++;
        print "FAIL: $label\n";
    }
}

# 1. Basic integer arithmetic & precedence
my $a = 10;
my $b = 3;
check_num($a + $b, 13, "int add");
check_num($a - $b, 7, "int sub");
check_num($a * $b, 30, "int mul");
check_num(84 / 2, 42, "int div");
check_num($a % $b, 1, "int mod");
check_num(2 + 3 * 4, 14, "mul before add");
check_num((2 + 3) * 4, 20, "paren override");
check_num(-$a, -10, "unary minus");
check_num(+$a, 10, "unary plus");
check_num(-(-5), 5, "double unary minus");

# 2. Hex and octal literals
my $hx = 0xFF;
my $oc = 0755;
check_num($hx, 255, "hex literal 0xFF");
check_num($oc, 493, "octal literal 0755");
check_num(0x10 + 010, 24, "hex + octal");

# 3. Floats
my $f1 = 1.5;
my $f2 = 2.25;
check_float($f1 + $f2, 3.75, "float add");
check_float($f2 - $f1, 0.75, "float sub");
check_float($f1 * 4.0, 6.0, "float mul");
check_float(7.5 / 2.5, 3.0, "float div");

# 4. Exponentiation (** and **=): precedence, right-assoc, negative exp
check_num(2 ** 0, 1, "pow zero");
check_num(2 ** 1, 2, "pow one");
check_num(2 ** 8, 256, "pow 2**8");
check_num(3 ** 5, 243, "pow 3**5");
check_num(-2 ** 4, -16, "pow tighter than unary minus (-2**4 == -16)");
check_num((-2) ** 4, 16, "paren negative base ((-2)**4 == 16)");
check_num(2 ** 3 ** 2, 512, "pow right-associative (2**3**2 == 512)");
check_float(2 ** -3, 0.125, "pow negative exponent (2**-3 == 0.125)");
my $pw = 3;
$pw **= 4;
check_num($pw, 81, "compound **=");

# 5. Bitwise operators
check_num(0x0F & 0x3C, 0x0C, "bitwise &");
check_num(0x0F | 0x30, 0x3F, "bitwise |");
check_num(0x0F ^ 0x05, 0x0A, "bitwise ^");
check_num(1 << 8, 256, "left shift <<");
check_num(256 >> 3, 32, "right shift >>");
check_num((~0) & 0xFF, 0xFF, "bitwise ~ masked");

# 6. Compound assignments
my $acc = 10;
$acc += 5;
check_num($acc, 15, "compound +=");
$acc -= 3;
check_num($acc, 12, "compound -=");
$acc *= 4;
check_num($acc, 48, "compound *=");
$acc /= 6;
check_num($acc, 8, "compound /=");
$acc %= 5;
check_num($acc, 3, "compound %=");
$acc <<= 3;
check_num($acc, 24, "compound <<=");
$acc >>= 1;
check_num($acc, 12, "compound >>=");
$acc |= 3;
check_num($acc, 15, "compound |=");
$acc &= 6;
check_num($acc, 6, "compound &=");
$acc ^= 5;
check_num($acc, 3, "compound ^=");

# 7. Pre/post increment and decrement
my $inc = 5;
check_num(++$inc, 6, "pre-increment");
check_num($inc++, 6, "post-increment returns old");
check_num($inc, 7, "post-increment updated");
check_num(--$inc, 6, "pre-decrement");
check_num($inc--, 6, "post-decrement returns old");
check_num($inc, 5, "post-decrement updated");
$inc++;
check_num($inc, 6, "stmt post-increment");
$inc--;
check_num($inc, 5, "stmt post-decrement");

my $t_total = $t_pass + $t_fail;
print "RESULT: PASS $t_pass/$t_total FAIL $t_fail\n";
exit($t_fail > 0 ? 1 : 0);
