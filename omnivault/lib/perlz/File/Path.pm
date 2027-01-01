package File::Path;
use strict;
use warnings;
use Exporter 'import';
our @EXPORT = qw(make_path mkpath remove_tree rmtree);
our $VERSION = "1.00";

sub make_path ($path) {
    return 0 if !defined($path) || $path eq "";
    return 1 if -d $path;
    my @parts = split("/", $path);
    my $cur = "";
    my $created = 0;
    if ($path =~ /^\//) {
        $cur = "/";
    }
    foreach my $seg (@parts) {
        next if $seg eq "";
        if ($cur eq "" || $cur eq "/") {
            $cur = $cur . $seg;
        } else {
            $cur = $cur . "/" . $seg;
        }
        if (!-d $cur) {
            if (mkdir($cur)) {
                $created = $created + 1;
            }
        }
    }
    return $created;
}

sub mkpath ($path) {
    return make_path($path);
}

sub remove_tree ($root) {
    return 0 if !defined($root) || $root eq "";
    if (!-e $root) {
        return 0;
    }
    if (!-d $root) {
        return unlink($root) ? 1 : 0;
    }
    my $count = 0;
    my $dh = opendir($root);
    if (defined($dh)) {
        my $ent = readdir($dh);
        while (defined($ent)) {
            if ($ent ne "." && $ent ne "..") {
                my $full = $root . "/" . $ent;
                $count = $count + remove_tree($full);
            }
            $ent = readdir($dh);
        }
        my $cl = closedir($dh);
    }
    if (rmdir($root)) {
        $count = $count + 1;
    }
    return $count;
}

sub rmtree ($root) {
    return remove_tree($root);
}

1;
