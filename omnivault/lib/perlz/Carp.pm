package Carp;
use strict;
use warnings;
use Exporter 'import';
our @EXPORT = qw(carp croak confess);

sub carp ($msg) {
    my $where = caller();
    my $out = $msg . " at " . $where . "\n";
    warn($out);
    return 1;
}

sub croak ($msg) {
    my $where = caller();
    die($msg . " at " . $where . "\n");
}

sub confess ($msg) {
    my $where = caller();
    die("CONFESS: " . $msg . " at " . $where . "\n");
}

1;
