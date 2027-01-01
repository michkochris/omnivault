package Getopt::Long;
use strict;
use warnings;
use Exporter 'import';
our @EXPORT = qw(GetOptionsFromArray);

# Parse GNU-style --key=val, --key val, --flag options into a hashref
sub GetOptionsFromArray ($argv_ref, $spec_ref) {
    my $out = { "_rest" => [] };
    my @rest = ();
    my $n = scalar($argv_ref);
    my $i = 0;
    while ($i < $n) {
        my $arg = $argv_ref->[$i];
        if ($arg eq "--") {
            $i++;
            while ($i < $n) {
                push(@rest, $argv_ref->[$i]);
                $i++;
            }
            last;
        }
        if ($arg =~ /^--([A-Za-z0-9_-]+)=(.*)$/) {
            my $k = $1;
            my $v = $2;
            $out->{$k} = $v;
        } elsif ($arg =~ /^--([A-Za-z0-9_-]+)$/) {
            my $k = $1;
            my $want = $spec_ref->{$k} // "flag";
            if ($want eq "s" || $want eq "i") {
                if ($i + 1 < $n) {
                    $i++;
                    $out->{$k} = $argv_ref->[$i];
                } else {
                    die("Option --" . $k . " requires an argument\n");
                }
            } else {
                $out->{$k} = 1;
            }
        } else {
            push(@rest, $arg);
        }
        $i++;
    }
    $out->{"_rest"} = @rest;
    return $out;
}

1;
