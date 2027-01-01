package List::Util;
use strict;
use warnings;
use Exporter 'import';
our @EXPORT = qw(sum min max first any all uniq);
our $VERSION = "1.00";

sub sum ($arr) {
    my $total = 0;
    my $n = scalar($arr);
    my $i = 0;
    while ($i < $n) {
        $total = $total + $arr->[$i];
        $i = $i + 1;
    }
    return $total;
}

sub min ($arr) {
    my $n = scalar($arr);
    return undef if $n == 0;
    my $m = $arr->[0];
    my $i = 1;
    while ($i < $n) {
        if ($arr->[$i] < $m) { $m = $arr->[$i]; }
        $i = $i + 1;
    }
    return $m;
}

sub max ($arr) {
    my $n = scalar($arr);
    return undef if $n == 0;
    my $m = $arr->[0];
    my $i = 1;
    while ($i < $n) {
        if ($arr->[$i] > $m) { $m = $arr->[$i]; }
        $i = $i + 1;
    }
    return $m;
}

sub first ($cb, $arr) {
    my $n = scalar($arr);
    my $i = 0;
    while ($i < $n) {
        if ($cb->($arr->[$i])) {
            return $arr->[$i];
        }
        $i = $i + 1;
    }
    return undef;
}

sub any ($cb, $arr) {
    my $n = scalar($arr);
    my $i = 0;
    while ($i < $n) {
        if ($cb->($arr->[$i])) {
            return 1;
        }
        $i = $i + 1;
    }
    return 0;
}

sub all ($cb, $arr) {
    my $n = scalar($arr);
    my $i = 0;
    while ($i < $n) {
        if (!$cb->($arr->[$i])) {
            return 0;
        }
        $i = $i + 1;
    }
    return 1;
}

sub uniq ($arr) {
    my %seen = ();
    my @out = ();
    my $n = scalar($arr);
    my $i = 0;
    while ($i < $n) {
        my $x = $arr->[$i];
        if (!$seen{$x}) {
            $seen{$x} = 1;
            push(@out, $x);
        }
        $i = $i + 1;
    }
    return @out;
}

1;
