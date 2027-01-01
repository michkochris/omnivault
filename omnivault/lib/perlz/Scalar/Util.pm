package Scalar::Util;
use strict;
use warnings;
use Exporter 'import';
our @EXPORT = qw(looks_like_number blessed reftype);
our $VERSION = "1.00";

sub looks_like_number ($v) {
    return 0 if !defined($v);
    if ($v =~ /^[+-]?([0-9]+(\.[0-9]*)?|\.[0-9]+)$/) {
        return 1;
    }
    return 0;
}

sub reftype ($v) {
    return ref($v);
}

sub blessed ($v) {
    my $r = ref($v);
    return undef if !defined($r) || $r eq "";
    return undef if $r eq "SCALAR" || $r eq "ARRAY" || $r eq "HASH" || $r eq "CODE";
    return $r;
}

1;
