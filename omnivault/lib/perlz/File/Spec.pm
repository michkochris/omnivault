package File::Spec;
use strict;
use warnings;

our $VERSION = "1.00";

sub curdir () { return "."; }
sub updir  () { return ".."; }
sub rootdir () { return "/"; }

sub catdir ($a, $b, $c) {
    my @parts = ();
    if (defined($a) && $a ne "") { push(@parts, $a); }
    if (defined($b) && $b ne "") { push(@parts, $b); }
    if (defined($c) && $c ne "") { push(@parts, $c); }
    my $out = "";
    foreach my $p (@parts) {
        if ($out eq "") {
            $out = $p;
        } else {
            $out =~ s/\/+$//;
            my $q = $p;
            $q =~ s/^\/+//;
            $out = $out . "/" . $q;
        }
    }
    return $out;
}

sub catfile ($a, $b, $c) {
    return File::Spec::catdir($a, $b, $c);
}

sub splitpath ($path) {
    my $p = defined($path) ? $path : "";
    if ($p =~ /^(.*\/)([^\/]*)$/) {
        return ["", $1, $2];
    }
    return ["", "", $p];
}

1;
