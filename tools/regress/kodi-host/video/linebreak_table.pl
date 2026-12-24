#!/usr/bin/perl
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# linebreak_table.pl table|ref: the line break classes of UAX #14 that xbmc/guilib/TextLineBreak.h keeps for the
# letters, from the Unicode database of Perl (Line_Break and East_Asian_Width).
#   table: the ranges of the header (first, last, flags), for writing it again after a new Unicode version
#   ref:   "<code point in hex> <flags>" for every code point of the blocks the header covers, which the test
#          compares with the header one by one
# Flags: 1 = a letter of Chinese, Japanese or Korean writing between which and its neighbour a line may break
# (class ID, or a wide or full-width letter of another class that is not Hangul); 2 = no break before it
# (closing marks, small kana, marks that join the letter before, ...); 4 = no break after it (opening marks, ...).
# Hangul is left out on purpose: Korean puts spaces between words, and it keeps wrapping there.
use strict;
use warnings;

my @blocks = ([0x0000, 0x00FF], [0x0300, 0x036F], [0x2000, 0x206F], [0x2E80, 0xA4CF], [0xF900, 0xFAFF],
              [0xFE00, 0xFE1F], [0xFE30, 0xFE6F], [0xFF00, 0xFFEF], [0x20000, 0x2FFFD], [0x30000, 0x3FFFD]);
my @classes = qw(BK CR LF CM NL WJ ZW GL SP ZWJ B2 BA BB HY CB CL CP EX IN NS OP QU IS NU PO PR SY AI AL CJ EB EM
                 H2 H3 HL ID JL JV JT RI SA XX);
my %nbb = map { $_ => 1 } qw(CL CP EX IS NS CJ CM ZWJ WJ GL IN BA HY QU PO SY ZW);
my %nba = map { $_ => 1 } qw(OP QU PR GL WJ ZWJ BB);
my %notcjk = map { $_ => 1 } qw(H2 H3 JL JV JT AL);

sub flags {
  my $ch = chr(shift);
  my ($lb) = grep { $ch =~ /\p{Lb=$_}/ } @classes;
  die sprintf("no line break class for %04X\n", ord $ch) unless defined $lb;
  my $wide = $ch =~ /\p{Ea=W}|\p{Ea=F}/;
  my $f = 0;
  $f |= 1 if $lb eq 'ID' || ($wide && !$notcjk{$lb});
  $f |= 2 if $nbb{$lb};
  $f |= 4 if $nba{$lb};
  return $f;
}

my $mode = shift // '';
if ($mode eq 'ref') {
  for my $b (@blocks) {
    printf "%04X %d\n", $_, flags($_) for $b->[0] .. $b->[1];
  }
} elsif ($mode eq 'table') {
  my @r;
  for my $b (@blocks) {
    for my $cp ($b->[0] .. $b->[1]) {
      my $f = flags($cp);
      next unless $f;
      if (@r && $r[-1][1] == $cp - 1 && $r[-1][2] == $f) { $r[-1][1] = $cp; } else { push @r, [$cp, $cp, $f]; }
    }
  }
  my @n = ('', 'kCjk', 'kNoBreakBefore', 'kCjk | kNoBreakBefore', 'kNoBreakAfter', 'kCjk | kNoBreakAfter',
           'kNoBreakBefore | kNoBreakAfter', 'kCjk | kNoBreakBefore | kNoBreakAfter');
  printf "    {0x%04X, 0x%04X, %s},\n", @$_[0, 1], $n[$_->[2]] for @r;
  printf STDERR "%d ranges, Unicode %s\n", scalar @r, do { require Unicode::UCD; Unicode::UCD::UnicodeVersion() };
} else {
  die "usage: linebreak_table.pl table|ref\n";
}
