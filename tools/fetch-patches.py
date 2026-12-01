#!/usr/bin/env python3
"""Fetch SSL CA-verification patch rules from borntohonk/Switch-Ghidra-Guides
and generate Atmosphere IPS32 patches from firmware SSL NSO0 binaries.

Upstream replaced patch_database/ssl_ips_patches.txt (pre-built IPS rows) with
patch_database/swipc_patches.json (pattern rules applied to extracted binaries).
Existing checked-in exefs_patches/disable_ca_verification and
nro_patches/disable_browser_ca_verification files stay intact; this script adds
new SSL ExeFS patches as new firmwares ship:

    # Verify the upstream rule database is reachable and print the SSL rules:
    python3 tools/fetch-patches.py

    # Generate disable_ca_verification IPS32 files from one or more SSL NSO0s
    # (compressed exefs/main or uncompressed NSO0):
    python3 tools/fetch-patches.py --nso path/to/ssl/exefs/main

    # Preview without writing (compares against any existing checked-in .ips):
    python3 tools/fetch-patches.py --dry-run --nso path/to/ssl/exefs/main

Filenames are the 40-character NSO0 build id plus its 64-character zero-padded
form, because different Atmosphere loader versions look for different lengths.
"""
import argparse
import json
import pathlib
import re
import struct
import subprocess
import sys

DB = "repos/borntohonk/Switch-Ghidra-Guides/contents/patch_database/swipc_patches.json"
ROOT = pathlib.Path(__file__).resolve().parent.parent / "romfs" / "patches"
SSL_DIR = ROOT / "exefs_patches" / "disable_ca_verification"


def fetch_database(rules_file: pathlib.Path | None = None) -> dict:
    if rules_file is not None:
        return json.loads(rules_file.read_text(encoding="utf-8"))
    raw = subprocess.run(
        ["gh", "api", DB, "-H", "Accept: application/vnd.github.raw"],
        capture_output=True,
        text=True,
        check=True,
    ).stdout
    return json.loads(raw)


def load_ssl_rules(db: dict) -> list[dict]:
    entry = db.get("ssl")
    if not isinstance(entry, dict) or not isinstance(entry.get("rules"), list) or not entry["rules"]:
        raise ValueError("swipc_patches.json is missing a non-empty 'ssl.rules' list")
    rules = entry["rules"]
    for i, rule in enumerate(rules):
        pat = rule.get("pattern")
        patch = rule.get("patch")
        off = rule.get("offset")
        if not isinstance(pat, str) or len(pat) % 2 != 0 or not re.fullmatch(r"[0-9A-Fa-f?]+", pat):
            raise ValueError(f"ssl rule {i}: invalid pattern {pat!r}")
        if not isinstance(patch, str) or len(patch) == 0 or len(patch) % 2 != 0 or not re.fullmatch(r"[0-9A-Fa-f]+", patch):
            raise ValueError(f"ssl rule {i}: invalid patch {patch!r}")
        if not isinstance(off, int):
            raise ValueError(f"ssl rule {i}: invalid offset {off!r}")
    return rules


def lz4_decompress_block(src: bytes, expected_size: int) -> bytes:
    try:
        import lz4.block  # type: ignore[import-not-found]
        return lz4.block.decompress(src, uncompressed_size=expected_size)
    except ImportError:
        pass

    out = bytearray()
    pos = 0
    n = len(src)
    while pos < n:
        token = src[pos]
        pos += 1
        lit_len = token >> 4
        if lit_len == 15:
            while True:
                b = src[pos]
                pos += 1
                lit_len += b
                if b != 255:
                    break
        out.extend(src[pos : pos + lit_len])
        pos += lit_len
        if pos >= n:
            break
        offset = src[pos] | (src[pos + 1] << 8)
        pos += 2
        if offset == 0 or offset > len(out):
            raise ValueError(f"corrupt LZ4 match offset {offset} at output size {len(out)}")
        match_len = (token & 0x0F) + 4
        if (token & 0x0F) == 15:
            while True:
                b = src[pos]
                pos += 1
                match_len += b
                if b != 255:
                    break
        start = len(out) - offset
        if offset >= match_len:
            out.extend(out[start : start + match_len])
        else:
            for i in range(match_len):
                out.append(out[start + i])
    if len(out) != expected_size:
        raise ValueError(f"LZ4 decompressed size {len(out)} != expected {expected_size}")
    return bytes(out)


def load_nso_image(path: pathlib.Path) -> tuple[str, bytes]:
    raw = path.read_bytes()
    if len(raw) < 0x100 or raw[:4] != b"NSO0":
        raise ValueError(f"{path}: not an NSO0 binary")
    build_id = raw[0x40:0x54].hex().upper()
    flags = struct.unpack_from("<I", raw, 0x0C)[0]
    segs = []
    max_end = 0x100
    for idx, (hdr_off, comp_off) in enumerate(((0x10, 0x60), (0x20, 0x64), (0x30, 0x68))):
        file_off, mem_off, decomp_size = struct.unpack_from("<III", raw, hdr_off)
        comp_size = struct.unpack_from("<I", raw, comp_off)[0]
        compressed = bool(flags & (1 << idx))
        if compressed:
            seg = lz4_decompress_block(raw[file_off : file_off + comp_size], decomp_size)
        else:
            seg = raw[file_off : file_off + decomp_size]
            if len(seg) != decomp_size:
                raise ValueError(f"{path}: truncated segment {idx}")
        segs.append((0x100 + mem_off, seg))
        max_end = max(max_end, 0x100 + mem_off + decomp_size)
    image = bytearray(max_end)
    image[:0x100] = raw[:0x100]
    for dst_off, seg in segs:
        image[dst_off : dst_off + len(seg)] = seg
    return build_id, bytes(image)


def build_ssl_ips(image: bytes, rules: list[dict]) -> tuple[bytes, list[tuple[int, bytes]]]:
    hex_data = image.hex().upper()
    records: list[tuple[int, bytes]] = []
    for i, rule in enumerate(rules):
        pat = rule["pattern"].upper().replace("?", ".")
        matches = [m for m in re.finditer(pat, hex_data) if m.start() % 2 == 0]
        pos = rule.get("match_position", 0)
        if pos >= len(matches):
            raise ValueError(
                f"ssl rule {i} ({rule['pattern']}): wanted match #{pos}, found {len(matches)}"
            )
        off = matches[pos].start() // 2 + rule["offset"]
        if off < 0 or off > 0xFFFFFFFF:
            raise ValueError(f"ssl rule {i}: patch offset 0x{off:x} out of IPS32 range")
        patch_bytes = bytes.fromhex(rule["patch"])
        records.append((off, patch_bytes))

    blob = bytearray(b"IPS32")
    for off, patch_bytes in records:
        blob += off.to_bytes(4, "big")
        blob += len(patch_bytes).to_bytes(2, "big")
        blob += patch_bytes
    blob += b"EEOF"
    return bytes(blob), records


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--nso", type=pathlib.Path, action="append", default=[],
                    help="SSL NSO0 binary (compressed or uncompressed) to generate IPS32 patches for")
    ap.add_argument("--out-dir", type=pathlib.Path, default=SSL_DIR,
                    help=f"Output directory for disable_ca_verification IPS32 files (default: {SSL_DIR})")
    ap.add_argument("--rules-file", type=pathlib.Path, default=None,
                    help="Local swipc_patches.json override instead of fetching from GitHub")
    ap.add_argument("--dry-run", action="store_true",
                    help="Validate and report generated patches without writing any files")
    ap.add_argument("--check", action="store_true",
                    help="Fetch and validate upstream swipc_patches.json SSL rules only")
    args = ap.parse_args(argv)

    db = fetch_database(args.rules_file)
    rules = load_ssl_rules(db)

    if args.check or not args.nso:
        source = str(args.rules_file) if args.rules_file else DB
        print(f"Loaded {len(rules)} SSL CA-verification rules from {source}:")
        for i, r in enumerate(rules):
            print(f"  [{i}] pattern={r['pattern']} offset={r['offset']:+d} "
                  f"match={r.get('match_position', 0)} patch={r['patch']}")
        if not args.nso:
            print("\nPass --nso <path/to/ssl/exefs/main> to generate .ips files for a firmware dump.")
        return 0

    written = 0
    for nso_path in args.nso:
        build_id, image = load_nso_image(nso_path)
        blob, records = build_ssl_ips(image, rules)
        names = [build_id, build_id.ljust(64, "0")]
        if not args.dry_run:
            args.out_dir.mkdir(parents=True, exist_ok=True)
        for name in names:
            dest = args.out_dir / f"{name}.ips"
            if dest.exists() and dest.read_bytes() == blob:
                status = "unchanged"
            elif args.dry_run:
                status = "would update" if dest.exists() else "would create"
            else:
                dest.write_bytes(blob)
                written += 1
                status = "written"
            rec_desc = ", ".join(f"0x{off:x}={pb.hex()}" for off, pb in records)
            print(f"{status:>12}  {dest.name}  ({rec_desc})")
    if not args.dry_run:
        print(f"\n{written} patch file(s) written under {args.out_dir}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
