package File::Copy;
use strict;
use warnings;
use Exporter 'import';
our @EXPORT = qw(copy move);
our $VERSION = "1.00";

sub copy ($src, $dst) {
    return 0 if !defined($src) || !defined($dst);
    my $in_fh = open("rb", $src);
    return 0 if !defined($in_fh);
    my $out_fh = open("wb", $dst);
    if (!defined($out_fh)) {
        close($in_fh);
        return 0;
    }
    my $line = readline($in_fh);
    while (defined($line)) {
        file_write($out_fh, $line);
        $line = readline($in_fh);
    }
    close($in_fh);
    close($out_fh);
    return 1;
}

sub move ($src, $dst) {
    return 0 if !defined($src) || !defined($dst);
    if (rename($src, $dst)) {
        return 1;
    }
    if (copy($src, $dst)) {
        unlink($src);
        return 1;
    }
    return 0;
}

1;
