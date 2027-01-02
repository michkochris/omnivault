#!/usr/local/bin/perlz
use strict;
use warnings;

# Suite 02: Strings, Interpolation & Quote-Likes (100% self-contained)
my $t_pass = 0;
my $t_fail = 0;

sub check_str {
    my ($got, $exp, $label) = @_;
    if (defined $got && defined $exp && $got eq $exp) {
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

# 1. Single vs double quotes & escapes
my $s1 = "hello";
my $s2 = "world";
check_str("$s1 $s2", "hello world", "double quote var interp");
check_str("$s1\t$s2", "hello\tworld", "tab escape interp");
check_str('$s1\t$s2', '$s1\t$s2', "single quote literal");
check_str("a\"b", 'a"b', "escaped double quote");
check_str("a\\b", 'a\b', "escaped backslash");
check_str("cost=\$5", 'cost=$5', "escaped dollar");

# 2. Braced & deref interpolation
my $tag = "Layer-0";
my $user = {
    name   => "zenith",
    scores => [10, 42, 99],
};
check_str("on ${tag}!", "on Layer-0!", "braced var interp");
check_str("u=$user->{name}", "u=zenith", "hashref interp");
check_str("s=$user->{scores}->[1]", "s=42", "nested arrayref interp");

# 3. Quote-likes: q[], qq{}, qw()
my $q_raw = q[raw literal: $not_expanded];
check_str($q_raw, 'raw literal: $not_expanded', "q[] literal");
my $qq_val = qq{tag=${tag} s1=$s1};
check_str($qq_val, "tag=Layer-0 s1=hello", "qq{} interp");
my @words = qw(arch-utils a-de-regt perlz);
check_num(scalar(@words), 3, "qw() count");
check_str($words[0], "arch-utils", "qw() elem 0");
check_str($words[2], "perlz", "qw() elem 2");

# 4. Concatenation & repetition
my $cat = $s1 . " " . $s2;
check_str($cat, "hello world", "concat .");
$cat .= "!";
check_str($cat, "hello world!", "compound .=");
check_str("ab" x 3, "ababab", "repeat x");
check_str("z" x 0, "", "repeat x 0");
my $rep = "ok";
$rep x= 3;
check_str($rep, "okokok", "compound x=");

# 5. String builtins
check_num(length("perl5"), 5, "length");
check_num(length(""), 0, "length empty");
check_str(substr("abcdef", 2, 3), "cde", "substr 3-arg");
check_str(substr("abcdef", 3), "def", "substr 2-arg");
check_num(index("hello world", "world"), 6, "index found");
check_num(index("hello world", "xyz"), -1, "index missing");
check_num(rindex("ababa", "ba"), 3, "rindex found");
check_num(rindex("ababa", "zz"), -1, "rindex missing");
check_str(uc("perlZ"), "PERLZ", "uc");
check_str(lc("PERLz"), "perlz", "lc");
check_str(ucfirst("perl"), "Perl", "ucfirst");
check_str(lcfirst("PERL"), "pERL", "lcfirst");
check_str(sprintf("%s=%d", "x", 42), "x=42", "sprintf");

my $ch = "line\n";
chomp($ch);
check_str($ch, "line", "chomp removes newline");
chomp($ch);
check_str($ch, "line", "chomp idempotent");

# 6. split & join
my @parts = split(":", "a:bb:ccc");
check_num(scalar(@parts), 3, "split count");
check_str($parts[1], "bb", "split elem 1");
check_str(join("-", @parts), "a-bb-ccc", "join");

my $t_total = $t_pass + $t_fail;
print "RESULT: PASS $t_pass/$t_total FAIL $t_fail\n";
exit($t_fail > 0 ? 1 : 0);
