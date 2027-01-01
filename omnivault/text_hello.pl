#######!/usr/local/bin/perlz

my $tag = "Layer-0";
my $user = {
    name   => "zenith",
    scores => [10, 42, 99],
};

say "hello from perlz ($user->{name}) on ${tag}!";
say "top score = $user->{scores}->[1]";

# Division '/' right next to regex 'm{...}' and 's{...}{...}g'
my $ratio = 84 / 2;
my $msg = q[raw literal: $not_expanded];
my $line = qq{status: ugly_perlz ratio=$ratio};
$line =~ s{ugly_perlz}{clean_perlz}g;
say $msg;
say $line if $line =~ m{clean_perlz};

# Arrayref & hashref deref + trailing modifiers
my $items = [ "arch-utils", "a-de-regt", "perlz" ];
for my $item (@$items) {
    next if $item eq "a-de-regt";
    say "active => $item";
}

my @k = keys %$user;
say "user keys count = " . scalar(@k);
