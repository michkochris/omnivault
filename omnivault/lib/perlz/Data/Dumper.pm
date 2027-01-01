package Data::Dumper;
use strict;
use warnings;
use Exporter 'import';
our @EXPORT = qw(Dumper);
our $VERSION = "1.00";

sub _dump_val ($v) {
    if (!defined($v)) {
        return "undef";
    }
    my $r = ref($v);
    if ($r eq "ARRAY") {
        my @parts = ();
        my $n = scalar($v);
        my $i = 0;
        while ($i < $n) {
            push(@parts, _dump_val($v->[$i]));
            $i = $i + 1;
        }
        return "[" . join(", ", @parts) . "]";
    }
    if ($r eq "HASH") {
        my @parts = ();
        my @ks = sort(keys($v));
        foreach my $k (@ks) {
            push(@parts, "'" . $k . "' => " . _dump_val($v->{$k}));
        }
        return "{" . join(", ", @parts) . "}";
    }
    if ($v =~ /^[+-]?[0-9]+$/) {
        return $v;
    }
    return "'" . $v . "'";
}

sub Dumper ($v) {
    return "\$VAR1 = " . _dump_val($v) . ";\n";
}

1;
