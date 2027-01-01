package Cwd;
use strict;
use warnings;
use Exporter 'import';
our @EXPORT = qw(getcwd cwd abs_path);
our $VERSION = "1.00";

sub getcwd {
    return ".";
}

sub cwd {
    return getcwd();
}

sub abs_path ($p) {
    my $path = defined($p) ? $p : ".";
    $path =~ s/\/+/\//g;
    return $path;
}

1;
