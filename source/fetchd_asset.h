// SPDX-License-Identifier: AGPL-3.0-only
// Written by tools/build-fetchd.sh; do not edit by hand. system.c refuses to install a
// romfs:/system/openpak-fetchd.nsp whose sha256 is not this one, and tools/test-system.py fails
// when the two disagree, so a binary swapped without the script cannot ship.
// SOURCE_SHA256 is over openpak-fetchd's Makefile, main.json and source/*.{c,h}.
#define OPENPAK_FETCHD_SHA256 "bc90a4b912532911babdfb680ae04e1fff76b4695038f864cc940d3c5b612d56"
#define OPENPAK_FETCHD_SOURCE_SHA256 "115091966c55bb824ca236ade9250e590a9210ea57f0710934d77376f266512c"
