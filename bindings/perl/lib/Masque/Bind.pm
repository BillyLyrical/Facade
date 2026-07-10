package Masque::Bind;

use strict;
use warnings;
use Exporter 'import';

our @EXPORT_OK = qw(Bind);
our $VERSION = '0.1.0';

require XSLoader;
XSLoader::load('Masque::Bind', $VERSION);

1;
