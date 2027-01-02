package MockMod;
use strict;
use warnings;
use Exporter 'import';
our @EXPORT = qw(mock_add mock_tag mock_is_ident);
our $VERSION = "2.50";

sub mock_add {
    my ($a, $b) = @_;
    return $a + $b;
}

sub mock_tag {
    return "MOCK-LAYER0";
}

sub mock_is_ident {
    my ($s) = @_;
    return ($s =~ /^[A-Za-z_][A-Za-z0-9_]*$/) ? 1 : 0;
}

1;
