#!/usr/local/bin/perlz
use strict;
use warnings;

# Suite 08: Regexes & Substitutions — Pike VM (100% self-contained)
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

# 1. Bare /.../ match (=~ and !~)
my $txt = "Order #12345: 42 widgets at \$19.99";
check_ok($txt =~ /widgets/, "bare /.../ match");
check_ok($txt !~ /gadgets/, "bare /.../ negated !~");
check_ok("PeRlZ" =~ /^perlz$/i, "case-insensitive /i");
check_ok("alpha\nbeta" =~ /^beta$/m, "multiline /m anchor");
check_ok("foo\nbar" =~ /foo.bar/s, "dotall /s flag");

# 2. Literal # inside regex + captures $1..$3
if ($txt =~ /Order #(\d+):\s+(\d+)\s+(\w+)/) {
    check_str($1, "12345", "capture \$1 with literal #");
    check_str($2, "42", "capture \$2");
    check_str($3, "widgets", "capture \$3");
} else {
    check_ok(0, "capture regex with literal #");
}

# 3. Escaped delimiters (\/) and paired m{...}
my $path = "/usr/local/bin";
check_ok($path =~ /^\//, "escaped slash /^\\//");
check_ok($path =~ m{/local/}, "paired m{} match");
check_ok($path !~ m{/opt/}, "paired m{} negated");

# 4. Non-capturing (?:...), quantifiers (*, +, ?, {n,m}), classes & shorthands
check_ok("abc123" =~ /^(?:[a-z]{3})([0-9]{2,4})$/, "non-capturing + {n,m}");
check_str($1, "123", "capture after non-capturing group");
check_ok("___" =~ /^\w+$/, "shorthand \\w+");
check_ok("   " =~ /^\s+$/, "shorthand \\s+");
check_ok("987" =~ /^\d+$/, "shorthand \\d+");
check_ok("abc" =~ /^\D+$/, "shorthand \\D+");
check_ok("xyz" =~ /^[^0-9]+$/, "negated char class");
check_ok("abbb" =~ /^ab+$/, "quantifier +");
check_ok("a" =~ /^ab*$/, "quantifier *");
check_ok("color" =~ /^colou?r$/, "quantifier ?");
check_ok("colour" =~ /^colou?r$/, "quantifier ? present");
check_ok("cat in hat" =~ /\bcat\b/, "word boundary \\b");

# 5. Substitutions: s///, s///g, paired s{}{}, test_hello.pl absorption
my $sub_s = "foo bar foo baz";
$sub_s =~ s/foo/qux/;
check_str($sub_s, "qux bar foo baz", "single s///");
$sub_s =~ s/foo/qux/g;
check_str($sub_s, "qux bar qux baz", "global s///g");

my $hello_line = qq{status: ugly_perlz ratio=42};
$hello_line =~ s{ugly_perlz}{clean_perlz}g;
check_str($hello_line, "status: clean_perlz ratio=42", "paired s{}{}g");
check_ok($hello_line =~ m{clean_perlz}, "paired m{} after s{}{}g");

# 6. Transliteration tr///
my $tr_s = "abcde";
$tr_s =~ tr/a-c/1-3/;
check_str($tr_s, "123de", "tr/a-c/1-3/");

# 7. split(/.../, $str)
my @flds = split(/:/, "root:x:0:0:root:/root:/bin/sh");
check_num(scalar(@flds), 7, "split(/:/, ...) count");
check_str($flds[0], "root", "split first");
check_str($flds[6], "/bin/sh", "split last");

my $t_total = $t_pass + $t_fail;
print "RESULT: PASS $t_pass/$t_total FAIL $t_fail\n";
exit($t_fail > 0 ? 1 : 0);
