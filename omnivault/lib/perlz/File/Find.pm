package File::Find;
use strict;
use warnings;
use Exporter 'import';
our @EXPORT = qw(find_files);

sub _walk_dir ($dir, $cb) {
    my $dh = opendir($dir);
    if (!defined($dh)) {
        return 0;
    }
    my @entries = ();
    my $ent = readdir($dh);
    while (defined($ent)) {
        push(@entries, $ent);
        $ent = readdir($dh);
    }
    my $cl = closedir($dh);
    my @sorted = sort(@entries);
    foreach my $name (@sorted) {
        next if $name eq ".";
        next if $name eq "..";
        my $full = $dir . "/" . $name;
        $cb->($full);
        if (-d $full) {
            File::Find::_walk_dir($full, $cb);
        }
    }
    return 1;
}

sub find_files ($root, $cb) {
    $cb->($root);
    if (-d $root) {
        File::Find::_walk_dir($root, $cb);
    }
    return 1;
}

1;
