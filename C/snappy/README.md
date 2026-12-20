Snappy - a fast compressor/decompressor
=======================================

This directory contains the unmodified Google Snappy core library v1.3.1
(snappy.cc, snappy-c.cc, snappy-sinksource.cc and their headers), taken from
https://github.com/google/snappy .

Only `snappy-stubs-public.h` and `config.h` are local, portable replacements
for files that upstream normally generates with CMake. `snappy-stubs-public.h`
retains the upstream Google BSD 3-Clause notice; `config.h` is a local 7-Zip ZS
addition licensed under the GNU LGPL like the rest of the project.

See `COPYING` for the upstream BSD 3-Clause license.
