#!/usr/local/bin/perlz
use strict;
use warnings;

# Suite 10: Confined File I/O, Exceptions & OS Boundaries (zero PIDs in stdout!)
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

# 1. Confined scratch directory inside /tmp (NEVER print paths or PIDs to stdout)
my $dir = "/tmp/perlz_test_io_scratch";
mkdir($dir);
my $fpath = "$dir/sample.txt";

# 2. 3-arg open '>' + print $fh + close
open(my $wfh, ">", $fpath) or die "write open failed\n";
print $wfh "alpha\n";
print $wfh "beta\n";
close($wfh);

check_ok(-e $dir, "-e directory exists");
check_ok(-d $dir, "-d is directory");
check_ok(-e $fpath, "-e file exists");
check_ok(-f $fpath, "-f is regular file");
check_ok((-s $fpath) > 0, "-s file non-empty");

# 3. Append '>>'
open(my $afh, ">>", $fpath) or die "append open failed\n";
print $afh "gamma\n";
close($afh);

# 4. Read '<' via <$fh> + chomp(@lines)
open(my $rfh, "<", $fpath) or die "read open failed\n";
my @lines = <$rfh>;
close($rfh);
chomp(@lines);
check_num(scalar(@lines), 3, "read 3 lines after write+append");
check_str(join("|", @lines), "alpha|beta|gamma", "file contents exact");

# 5. Cleanup scratch file & dir
unlink($fpath);
check_ok(!(-e $fpath), "unlink removed file");
rmdir($dir);
check_ok(!(-d $dir), "rmdir removed dir");

# 6. eval { die ... } and $@ trapping + clean eval clearing $@
my $bad = eval {
    die "boom_trapped\n";
};
check_ok(!defined($bad), "eval returns undef on die");
check_ok(defined($@) && $@ =~ /boom_trapped/, "dollar-at captures die msg");

my $good_val = 0;
my $good = eval {
    $good_val = 99;
};
check_ok(defined($good), "clean eval returns truthy");
check_num($good_val, 99, "clean eval body ran");
check_str($@, "", "clean eval clears dollar-at");

my $t_total = $t_pass + $t_fail;
print "RESULT: PASS $t_pass/$t_total FAIL $t_fail\n";
exit($t_fail > 0 ? 1 : 0);
