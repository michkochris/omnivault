package Text::ParseWords;
use strict;
use warnings;
use Exporter 'import';
our @EXPORT = qw(shellwords);

sub shellwords ($line) {
    my @words = ();
    my $len = length($line);
    my $i = 0;
    my $cur = "";
    my $in_word = 0;
    my $in_sq = 0;
    my $in_dq = 0;

    while ($i < $len) {
        my $ch = substr($line, $i, 1);
        if ($in_sq) {
            if ($ch eq "'") {
                $in_sq = 0;
            } else {
                $cur .= $ch;
            }
            $i++;
            next;
        }
        if ($in_dq) {
            if ($ch eq "\\") {
                if ($i + 1 < $len) {
                    $i++;
                    $cur .= substr($line, $i, 1);
                }
            } elsif ($ch eq "\"") {
                $in_dq = 0;
            } else {
                $cur .= $ch;
            }
            $i++;
            next;
        }
        if ($ch eq " " || $ch eq "\t" || $ch eq "\n" || $ch eq "\r") {
            if ($in_word) {
                push(@words, $cur);
                $cur = "";
                $in_word = 0;
            }
        } elsif ($ch eq "'") {
            $in_sq = 1;
            $in_word = 1;
        } elsif ($ch eq "\"") {
            $in_dq = 1;
            $in_word = 1;
        } elsif ($ch eq "\\") {
            $in_word = 1;
            if ($i + 1 < $len) {
                $i++;
                $cur .= substr($line, $i, 1);
            }
        } else {
            $cur .= $ch;
            $in_word = 1;
        }
        $i++;
    }
    if ($in_word) {
        push(@words, $cur);
    }
    return @words;
}

1;
