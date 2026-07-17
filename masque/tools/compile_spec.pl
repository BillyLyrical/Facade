#!/usr/bin/perl
#
# Generate C opcodes header and lookup functions from master spec files.
# Run from masque/ directory.
#
# Reads:  spec/widgets.master
#         spec/properties.master
# Writes: src/masqued/parse/opcodes.h
#         src/masqued/parse/lookups.c
#         src/masqued/parse/reverse_opcodes.h

use strict;
use warnings;

my $WidgetMaster = 'spec/widgets.master';
my $PropMaster   = 'spec/properties.master';
my $header       = 'src/masqued/parse/opcodes.h';
my $lookups      = 'src/masqued/parse/lookups.c';

# ------------------------------------------
# Parse widget master spec

my (@widgets, %wByID);
open my $fh, '<', $WidgetMaster or die "Cannot open $WidgetMaster: $!";
while (<$fh>) {
    chomp;
    next if /^\s*#/ || /^\s*$/;
    if (/Widget\(id\((-?\d+)\)\s+name\((\w+)\)/) {
        my ($id, $name) = ($1 + 0, $2);
        push @widgets, { id => $id, name => $name };
        $wByID{$id} = $name;
    }
}
close $fh;

# ------------------------------------------
# Parse property master spec

my (@properties, %pByID);
open $fh, '<', $PropMaster or die "Cannot open $PropMaster: $!";
while (<$fh>) {
    chomp;
    next if /^\s*#/ || /^\s*$/;
    if (/Property\(id\((-?\d+)\)\s+name\((\w+)\)\s+type\((.*?)\)/) {
        my ($id, $name, $type) = ($1 + 0, $2, $3);
        push @properties, { id => $id, name => $name, type => $type };
        $pByID{$id} = $name;
    }
}
close $fh;

# ------------------------------------------
# Generate opcodes.h

open my $out, '>', $header or die "Cannot write $header: $!";
print $out <<EOF;
/* Automatically generated from spec — DO NOT EDIT */
#ifndef MASQUE_OPCODES_H
#define MASQUE_OPCODES_H

#include <stdint.h>

EOF

# Widget opcodes
print $out "/* Widget opcodes — positive: runtime (Facade sees), negative: parser directives */\n";
for my $w (@widgets) {
    my $define = uc("WIDGET_" . $w->{name});
    printf $out "#define %-32s %d\n", $define, $w->{id};
}
print $out "\n";

# Property opcodes
print $out "/* Property opcodes — positive: runtime, negative: metadata (parser only) */\n";
for my $p (@properties) {
    my $define = uc("PROP_" . $p->{name});
    printf $out "#define %-32s %d\n", $define, $p->{id};
}
print $out "\n";

# Value type tags
print $out <<EOF;
/* Value type tags — signed int8. Positive: literal, negative: Var binding */
#define TAG_END          0
#define TAG_STRING       1
#define TAG_INT          2
#define TAG_FLOAT        3
#define TAG_BOOL         4
#define TAG_BIND_STRING -1
#define TAG_BIND_INT    -2
#define TAG_BIND_FLOAT  -3
#define TAG_BIND_BOOL   -4

#endif /* MASQUE_OPCODES_H */
EOF
close $out;
print "Generated $header\n";

# ------------------------------------------
# Generate lookups.c

open $out, '>', $lookups or die "Cannot write $lookups: $!";
print $out <<EOF;
/* Automatically generated from spec — DO NOT EDIT */
#include <string.h>
#include <stdint.h>
#include "opcodes.h"

EOF

# Widget lookup
print $out "int32_t masque_lookup_widget(const char *str, size_t len) {\n";
print $out "    switch (len) {\n";

my @wsorted = sort { length($a->{name}) <=> length($b->{name}) || $a->{name} cmp $b->{name} } @widgets;
my $prev_len = 0;
for my $w (@wsorted) {
    my $len = length($w->{name});
    my $lname = lc($w->{name});
    if ($len != $prev_len) {
        print $out "        break;\n\n" if $prev_len > 0;
        print $out "        case $len:\n";
        $prev_len = $len;
    }
    printf $out "            if (strncmp(str, \"%s\", %d) == 0) return %s;\n",
        $w->{name}, $len, uc("WIDGET_" . $w->{name});
}
print $out "        break;\n";
print $out "        default: break;\n";
print $out "    }\n";
print $out "    return 0;\n}\n\n";

# Property lookup
print $out "int32_t masque_lookup_property(const char *str, size_t len) {\n";
print $out "    switch (len) {\n";

my @psorted = sort { length($a->{name}) <=> length($b->{name}) || $a->{name} cmp $b->{name} } @properties;
$prev_len = 0;
for my $p (@psorted) {
    my $len = length($p->{name});
    my $lname = lc($p->{name});
    if ($len != $prev_len) {
        print $out "        break;\n\n" if $prev_len > 0;
        print $out "        case $len:\n";
        $prev_len = $len;
    }
    printf $out "            if (strncmp(str, \"%s\", %d) == 0) return %s;\n",
        $lname, $len, uc("PROP_" . $p->{name});
}
print $out "        break;\n";
print $out "        default: break;\n";
print $out "    }\n";
print $out "    return 0;\n}\n";

close $out;
print "Generated $lookups\n";

# ------------------------------------------
# Generate reverse_opcodes.h

my $reverse = 'src/masqued/parse/reverse_opcodes.h';
open $out, '>', $reverse or die "Cannot write $reverse: $!";
print $out <<EOF;
/* Automatically generated from spec — DO NOT EDIT */
/* Regenerate: cd masque && perl tools/compile_spec.pl */
#ifndef MASQUE_REVERSE_OPCODES_H
#define MASQUE_REVERSE_OPCODES_H

#include "opcodes.h"

EOF

# Widget reverse lookup
print $out "static inline const char *widget_name(int32_t opcode) {\n";
print $out "    switch (opcode) {\n";
for my $w (sort { $a->{id} <=> $b->{id} } @widgets) {
    printf $out "        case %-32s return \"%s\";\n",
        uc("WIDGET_" . $w->{name}) . ":", $w->{name};
}
print $out "        default:                        return \"Unknown\";\n";
print $out "    }\n}\n\n";

# Property reverse lookup
print $out "static inline const char *property_name(int32_t opcode) {\n";
print $out "    switch (opcode) {\n";
for my $p (sort { $a->{id} <=> $b->{id} } @properties) {
    printf $out "        case %-32s return \"%s\";\n",
        uc("PROP_" . $p->{name}) . ":", $p->{name};
}
print $out "        default:                        return \"unknown\";\n";
print $out "    }\n}\n\n";

print $out "#endif /* MASQUE_REVERSE_OPCODES_H */\n";
close $out;
print "Generated $reverse\n";

exit 0;
