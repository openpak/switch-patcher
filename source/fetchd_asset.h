// SPDX-License-Identifier: AGPL-3.0-only
// Written by tools/build-fetchd.sh; do not edit by hand. system.c refuses to install a
// romfs:/system/openpak-fetchd.nsp whose sha256 is not this one, and tools/test-system.py fails
// when the two disagree, so a binary swapped without the script cannot ship.
// SOURCE_SHA256 is over openpak-fetchd's Makefile, main.json and source/*.{c,h}.
#define OPENPAK_FETCHD_SHA256 "6cbaa123ff9ff6926929097528c33e5e7147c21afa2860d067dbdb7fc54a3897"
#define OPENPAK_FETCHD_SOURCE_SHA256 "8f0de11620d8694a78d801311cd8b5d1fbf0482a26721235ce1d4e7562952254"
