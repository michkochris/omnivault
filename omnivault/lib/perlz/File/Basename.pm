package File::Basename;
use strict;
use warnings;
use Exporter 'import';
our @EXPORT = qw(basename dirname);
our $VERSION = "1.00";

sub basename ($path) {
    my $p = defined($path) ? $path : "";
    $p =~ s/\/+$//;
    if ($p =~ /([^\/]+)$/) {
        return $1;
    }
    return $p;
}

sub dirname ($path) {
    my $p = defined($path) ? $path : "";
    $p =~ s/\/+$//;
    if ($p =~ /^(.*)\/[^\/]+$/) {
        my $d = $1;
        return ($d eq "") ? "/" : $d;
    }
    return ".";
}

1;
