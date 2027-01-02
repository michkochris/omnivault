#!/usr/local/bin/perlz
use strict;
use warnings;

# Suite 09: Modules, -I, PERLZ_PATH & lib/perlz/*.pm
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

# 1. MockMod exported & package-qualified calls + idempotent require
check_num(mock_add(19, 23), 42, "MockMod exported mock_add");
check_str(mock_tag(), "MOCK-LAYER0", "MockMod exported mock_tag");
check_ok(mock_is_ident("arch_utils_0"), "MockMod regex helper true");
check_ok(!mock_is_ident("9bad"), "MockMod regex helper false");
check_num(MockMod::mock_add(5, 6), 11, "MockMod qualified call");

require MockMod;
check_num(MockMod::mock_add(2, 3), 5, "idempotent double require");

# 2. File::Basename smoke tests
check_str(basename("/usr/local/bin/perlz"), "perlz", "File::Basename::basename");
check_str(dirname("/usr/local/bin/perlz"), "/usr/local/bin", "File::Basename::dirname");
check_str(dirname("/perlz"), "/", "File::Basename::dirname root");
check_str(dirname("bare"), ".", "File::Basename::dirname bare");

# 3. File::Spec smoke tests
check_str(File::Spec::curdir(), ".", "File::Spec::curdir");
check_str(File::Spec::updir(), "..", "File::Spec::updir");
check_str(File::Spec::rootdir(), "/", "File::Spec::rootdir");
check_str(File::Spec::catdir("/srv", "lib", "arch-utils_dir"), "/srv/lib/arch-utils_dir", "File::Spec::catdir");
check_str(File::Spec::catfile("/usr", "bin", "perlz"), "/usr/bin/perlz", "File::Spec::catfile");

# 4. List::Util & Scalar::Util smoke tests
check_num(List::Util::sum([1, 2, 3, 4]), 10, "List::Util::sum");
check_num(List::Util::min([9, 2, 7]), 2, "List::Util::min");
check_num(List::Util::max([9, 2, 7]), 9, "List::Util::max");
check_ok(Scalar::Util::looks_like_number("42"), "Scalar::Util::looks_like_number true");
check_ok(!Scalar::Util::looks_like_number("abc"), "Scalar::Util::looks_like_number false");

my $t_total = $t_pass + $t_fail;
print "RESULT: PASS $t_pass/$t_total FAIL $t_fail\n";
exit($t_fail > 0 ? 1 : 0);
