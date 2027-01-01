package DynaLoader;
use strict;
use warnings;
use Exporter 'import';
our @EXPORT = qw(bootstrap load_so);

sub load_so ($so_path) {
    return DynaLoader::_dl_load_module($so_path);
}

sub bootstrap ($mod) {
    if ($mod =~ /\.\./) {
        die("DynaLoader: path traversal rejected\n");
    }
    my $rel = $mod;
    $rel =~ s/::/\//g;
    my @parts = split("/", $rel);
    my $leaf = $parts[scalar(@parts) - 1];
    my $suffix = "auto/" . $rel . "/" . $leaf . ".so";
    foreach my $dir (@INC) {
        my $cand = $dir . "/" . $suffix;
        if (-f $cand) {
            return DynaLoader::_dl_load_module($cand);
        }
    }
    die("DynaLoader: cannot locate " . $suffix . " in \@INC\n");
}

1;
