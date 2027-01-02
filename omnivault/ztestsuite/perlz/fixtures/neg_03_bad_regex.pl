#!/usr/local/bin/perlz
use strict;
use warnings;

my $s = "abc";
if ($s =~ /([a-z/) {
    print "bad\n";
}
