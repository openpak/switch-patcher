// SPDX-License-Identifier: AGPL-3.0-only
// Written by tools/build-fetchd.sh; do not edit by hand. system.c refuses to install a
// romfs:/system/openpak-fetchd.nsp whose sha256 is not this one, and tools/test-system.py fails
// when the two disagree, so a binary swapped without the script cannot ship.
// SOURCE_SHA256 is over openpak-fetchd's Makefile, main.json and source/*.{c,h}.
#define OPENPAK_FETCHD_SHA256 "56a152dab3c48a007a6a876c18cda4d6505295271877ee18c0e44ef7e76a9f15"
#define OPENPAK_FETCHD_SOURCE_SHA256 "d1baa05f2c36d6c9062980b5728425bcfd7ad38af87e5cb8feeb8f71c74ba288"
