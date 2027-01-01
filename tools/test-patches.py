#!/usr/bin/env python3
# Host-side checks for the shipped IPS patch artifacts. No console needed. Run from the repo
# root (make test).
import hashlib
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BCAT_BUILD = "6D9772A733E2370B3F401EFEB7CA8F664309BD66000000000000000000000000"

fails = []


def check(cond, msg):
    if not cond:
        fails.append(msg)


def parse_ips(path):
    """Return list of (offset, data) records, asserting a well-formed IPS."""
    b = open(path, "rb").read()
    assert b[:5] == b"PATCH", f"{path}: bad magic"
    assert b[-3:] == b"EOF", f"{path}: no EOF"
    i, recs = 5, []
    while i < len(b) - 3:
        off = int.from_bytes(b[i:i + 3], "big")
        size = int.from_bytes(b[i + 3:i + 5], "big")
        assert size != 0, f"{path}: RLE record unexpected"
        data = b[i + 5:i + 5 + size]
        assert len(data) == size, f"{path}: truncated record"
        recs.append((off, data))
        i += 5 + size
    assert i == len(b) - 3, f"{path}: trailing bytes before EOF"
    return recs


def parse_ips32(path):
    """Return list of (offset, data) records for an IPS32 patch (32-bit offsets)."""
    b = open(path, "rb").read()
    assert b[:5] == b"IPS32", f"{path}: bad magic"
    assert b[-4:] == b"EEOF", f"{path}: no EEOF"
    i, recs = 5, []
    while i < len(b) - 4:
        off = int.from_bytes(b[i:i + 4], "big")
        size = int.from_bytes(b[i + 4:i + 6], "big")
        assert size != 0, f"{path}: RLE record unexpected"
        data = b[i + 6:i + 6 + size]
        assert len(data) == size, f"{path}: truncated record"
        recs.append((off, data))
        i += 6 + size
    assert i == len(b) - 4, f"{path}: trailing bytes before EEOF"
    return recs


# 1. News list-fetch edge-token patch: two 8-byte records at the documented NSO
#    offsets, replacing the call site with 'strb wzr,[x0]; mov w0,wzr'.
list_ips = os.path.join(
    ROOT, "romfs/patches/exefs_patches/openpak_news_list_no_dauth", BCAT_BUILD + ".ips")
check(os.path.exists(list_ips), "news_list_no_dauth IPS missing")
if os.path.exists(list_ips):
    recs = parse_ips(list_ips)
    NEW = bytes.fromhex("1f00003 9e0031f2a".replace(" ", ""))
    want = {0x114098: NEW, 0x117380: NEW}  # titles/topics, list fetch
    got = {off: data for off, data in recs}
    check(got == want, f"news_list_no_dauth records {got!r} != {want!r}")

# 1b. The same patch for 23.0.0/23.0.1's bcat (same instruction shape, moved +0x3fd0).
BCAT_23 = "84EF6747BB15A01707B883B29A2A1CE5FC1734C2000000000000000000000000"
list23 = os.path.join(ROOT, "romfs/patches/exefs_patches/openpak_news_list_no_dauth", BCAT_23 + ".ips")
check(os.path.exists(list23), "news_list_no_dauth 23.x IPS missing")
if os.path.exists(list23):
    got = {off: data for off, data in parse_ips(list23)}
    want = {0x118068: bytes.fromhex("1f000039e0031f2a"), 0x11b350: bytes.fromhex("1f000039e0031f2a")}
    check(got == want, f"news_list_no_dauth 23.x records {got!r} != {want!r}")
dauth23 = os.path.join(ROOT, "romfs/patches/exefs_patches/openpak_news_no_dauth", BCAT_23 + ".ips")
check(os.path.exists(dauth23), "news_no_dauth 23.x IPS missing")
if os.path.exists(dauth23):
    recs = parse_ips(dauth23)
    check(recs == [(0x100074, bytes.fromhex("bf020039e0031f2a"))], f"news_no_dauth 23.x record unexpected: {recs!r}")
key23 = os.path.join(ROOT, "romfs/patches/exefs_patches/openpak_bcat_key", BCAT_23 + ".ips")
check(os.path.exists(key23), "bcat_key 23.x IPS missing")
if os.path.exists(key23):
    k22 = parse_ips(os.path.join(ROOT, "romfs/patches/exefs_patches/openpak_bcat_key", BCAT_BUILD + ".ips"))
    k23 = parse_ips(key23)
    check(len(k23) == 1 and k23[0][0] == 0x225254 and k23[0][1] == k22[0][1],
          "bcat_key 23.x must write the same OpenPak modulus at 0x225254")

# 1c. The same three patches for 23.5.0 and 23.6.0's bcat (4D80DF3395AEEF4E...,
# byte-identical between 23.5.0 and 23.6.0): the code layout is unchanged, so both
# edge-token skips sit at the 23.0.x offsets; the key moved with .rodata (+0x1000
# to 0x226254). Same OpenPak modulus everywhere.
BCAT_235 = "4D80DF3395AEEF4E747EF9733A6AD246C8F384CE" + "0" * 24
check(len(BCAT_235) == 64, f"BCAT_235 build id must be 64 hex chars, got {len(BCAT_235)}")
list235 = os.path.join(ROOT, "romfs/patches/exefs_patches/openpak_news_list_no_dauth", BCAT_235 + ".ips")
check(os.path.exists(list235), "news_list_no_dauth 23.5.0 IPS missing")
if os.path.exists(list235):
    got = {off: data for off, data in parse_ips(list235)}
    want = {0x118068: bytes.fromhex("1f000039e0031f2a"), 0x11b350: bytes.fromhex("1f000039e0031f2a")}
    check(got == want, f"news_list_no_dauth 23.5.0 records {got!r} != {want!r}")
dauth235 = os.path.join(ROOT, "romfs/patches/exefs_patches/openpak_news_no_dauth", BCAT_235 + ".ips")
check(os.path.exists(dauth235), "news_no_dauth 23.5.0 IPS missing")
if os.path.exists(dauth235):
    recs = parse_ips(dauth235)
    check(recs == [(0x100074, bytes.fromhex("bf020039e0031f2a"))], f"news_no_dauth 23.5.0 record unexpected: {recs!r}")
key235 = os.path.join(ROOT, "romfs/patches/exefs_patches/openpak_bcat_key", BCAT_235 + ".ips")
check(os.path.exists(key235), "bcat_key 23.5.0 IPS missing")
if os.path.exists(key235):
    k22 = parse_ips(os.path.join(ROOT, "romfs/patches/exefs_patches/openpak_bcat_key", BCAT_BUILD + ".ips"))
    k235 = parse_ips(key235)
    check(len(k235) == 1 and k235[0][0] == 0x226254 and k235[0][1] == k22[0][1],
          "bcat_key 23.5.0 must write the same OpenPak modulus at 0x226254")

# 1d. SSL CA-verification patches for 23.0.x/23.5.0 (A60F1784...) and 23.6.0 (FCBFCD48...):
#     both 40-char and 64-char zero-padded IPS32 files ship with the exact three records
#     from swipc_patches.json.
SSL_23_RECS = [
    (0x1081E8, bytes.fromhex("080080d2")),
    (0x109234, bytes.fromhex("13000014")),
    (0x109288, bytes.fromhex("08000852")),
]
for label, bid in (
    ("23.0.x/23.5.0", "A60F17844E189167A4E4768F9F15ACF0A9619384"),
    ("23.6.0", "FCBFCD484A9B4B6B6187CBBE4A838E9F064E694E"),
):
    for name in (bid, bid.ljust(64, "0")):
        ssl_ips = os.path.join(ROOT, "romfs/patches/exefs_patches/disable_ca_verification", name + ".ips")
        check(os.path.exists(ssl_ips), f"disable_ca_verification {label} ({name}) IPS missing")
        if os.path.exists(ssl_ips):
            recs = parse_ips32(ssl_ips)
            check(recs == SSL_23_RECS, f"disable_ca_verification {label} ({name}) records unexpected: {recs!r}")

# 1e. Browser core_3 webkit_wkc.nro CA-verification patches for all supported firmwares:
#     Atmosphere's ro::ModuleId matcher compares all 32 bytes (zero-filling omitted trailing
#     bytes), so 32-hex filenames never match 20-byte GNU build IDs. Ship full 40-hex
#     IPS32+EEOF patches NOPing the tbz w21,#0 branch before CURLOPT_SSL_VERIFYHOST.
BROWSER_DIR = os.path.join(ROOT, "romfs/patches/nro_patches/disable_browser_ca_verification")
ARM64_NOP = bytes.fromhex("1f2003d5")
for bad_name in (
    "0EAD6D768D4A11E90B37D43E57DF304F.ips",
    "9069ED81FA5CE2493F1DBF934D9791D4.ips",
    "9438504C378C0CEFA0337113AB93DA17.ips",
    "B9D56879C3C08E3E2FD79DF952715D38.ips",
):
    check(not os.path.exists(os.path.join(BROWSER_DIR, bad_name)),
          f"disable_browser_ca_verification must not ship malformed legacy {bad_name}")
for label, bid, want_off in (
    ("22.5.0", "E473F7D6298D8883E94A9AFE4F7D3A402A63DA0C", 0x0193B708),
    ("23.0.x", "FED959FD18EAD21B0339B52520B607262E62179A", 0x0193BEFC),
    ("23.5.0", "B737C8C2EE93AB3DF72779D38FFC877F45BDC49D", 0x0193CE8C),
    ("23.6.0", "D50BEC049FC1AFE75BC33028213CF9BE8772D2CF", 0x0193E360),
):
    check(len(bid) == 40, f"browser {label} build id must be 40 hex chars, got {len(bid)}")
    b_ips = os.path.join(BROWSER_DIR, bid + ".ips")
    check(os.path.exists(b_ips), f"disable_browser_ca_verification {label} ({bid}) IPS missing")
    if os.path.exists(b_ips):
        recs = parse_ips32(b_ips)
        check(recs == [(want_off, ARM64_NOP)],
              f"disable_browser_ca_verification {label} records unexpected: {recs!r}")

# 2. News memory-download patch still there and well-formed (gating unchanged).
dauth_ips = os.path.join(
    ROOT, "romfs/patches/exefs_patches/openpak_news_no_dauth", BCAT_BUILD + ".ips")
check(os.path.exists(dauth_ips), "news_no_dauth IPS missing")
if os.path.exists(dauth_ips):
    recs = parse_ips(dauth_ips)
    check(len(recs) == 1 and recs[0][0] == 0xfc8a4 and len(recs[0][1]) == 8,
          f"news_no_dauth record unexpected: {recs!r}")

# 2b. Duck Game patch (owner-approved 2026-10-25, revised the same day): NEX keeps its declared
# 0x10C800 pool; the zlib packet output buffer moves to main+0x821F800 with half the capacity
# (switch-nex tools/duck-game-zlib-move, commit 15afb8e). 20 instructions, all inside the zlib send/recv code.
DUCK_BUILD = "D5446193E5BC2E4C17F552597E14DDB7" + "0" * 32
duck_ips = os.path.join(ROOT, "romfs/patches/exefs_patches/openpak_duck_game_nex_heap", DUCK_BUILD + ".ips")
check(os.path.exists(duck_ips), "duck_game_nex_heap IPS missing")
if os.path.exists(duck_ips):
    recs = parse_ips(duck_ips)
    check(all(0xEDA600 <= off <= 0xEDAF00 and len(b) == 4 for off, b in recs) and len(recs) == 20,
          "duck_game_nex_heap must be the 20-instruction zlib-buffer move")
    check((0xED9B18, bytes.fromhex("080080d2")) not in recs,
          "duck_game_nex_heap must not shrink the NEX heap (that version broke online)")

# 2c. Among Us DTLS trust patch (owner-approved 2026-10-24, reconfirmed 2026-10-25): an IPS32
#     patch that re-pins the title's Hazel DTLS trust to OpenPak's certificate, and only it.
#     Verified structurally so a re-generated per-update file still passes: exactly three records
#     (OpenPak's DER into .rodata, the pinning routine into the .text code cave, and the redirected
#     Contains call), the 843-byte DER record must be OpenPak's exact certificate, and the 4-byte
#     record must be a BL whose target is the cave record (Contains -> OpenPak pin).
AMONG_BUILD = "19A77A3165441065F8B2B43A54A4F2AB" + "0" * 8
# SHA-256 of OpenPak's DTLS certificate DER (O=OpenPak, CN=OpenPak Among Us DTLS).
AMONG_DER_SHA256 = "f69ce61d6bfc2ceb001852b3548bfaea9b7b4a53911e8c70699d33e264bacc84"
among_ips = os.path.join(ROOT, "romfs/patches/exefs_patches/openpak_among_us_dtls", AMONG_BUILD + ".ips")
check(os.path.exists(among_ips), "among_us_dtls IPS missing")
if os.path.exists(among_ips):
    recs = parse_ips32(among_ips)
    check(len(recs) == 3, f"among_us_dtls must have 3 records, got {len(recs)}")
    der = [d for _, d in recs if len(d) == 843]
    check(len(der) == 1 and hashlib.sha256(der[0]).hexdigest() == AMONG_DER_SHA256,
          "among_us_dtls must embed OpenPak's exact 843-byte DTLS certificate DER")
    cave = [(o, d) for o, d in recs if 8 <= len(d) <= 256 and len(d) % 4 == 0 and len(d) != 4]
    bl = [(o, d) for o, d in recs if len(d) == 4]
    check(len(cave) == 1 and len(bl) == 1, "among_us_dtls must have one cave record and one 4-byte BL")
    if len(cave) == 1 and len(bl) == 1:
        bl_off, bl_data = bl[0]
        word = int.from_bytes(bl_data, "little")
        check((word >> 26) == 0b100101, "among_us_dtls patched call must be a BL")
        imm = word & 0x03FFFFFF
        if imm & 0x02000000:
            imm -= 0x04000000
        target = bl_off + imm * 4
        check(target == cave[0][0], "among_us_dtls BL must target the code-cave routine")

# 2d. Diablo II: Resurrected game-server CA trust patches (base + update v1.0.34.0):
#     each IPS32 replaces the title's embedded DigiCert PEM bundle with romfs/ca.pem,
#     newline-padded to the original slot size. Build-id stems must be even-length hex
#     (Atmosphere's IsIpsFileForModule rejects odd-length filenames like the 39-char stem).
d2r_dir = os.path.join(ROOT, "romfs/patches/exefs_patches/openpak_d2r_trust")
ca_pem = open(os.path.join(ROOT, "romfs/ca.pem"), "rb").read().replace(b"\r\n", b"\n")
check(not os.path.exists(os.path.join(d2r_dir, "DB0507F36B84200AC05F75D76ED5026F903E6C9.ips")),
      "openpak_d2r_trust must not ship the odd-length 39-char update build id")
for label, bid, want_off, want_size in (
    ("base", "4DE22400C997ED2373F0643E9FE9B079DB0E8D72", 0x1B00133, 4741),
    ("v1.0.34.0", "DB0507F36B84200AC05F75D76ED5026F903E6C90", 0x1D6549A, 13093),
    ("v1.0.35.0", "721F42EA94FE5F6F1AF00BA3836032A88FB576DC", 0x1D6C7CE, 13093),
):
    d2r_ips = os.path.join(d2r_dir, bid + ".ips")
    check(os.path.exists(d2r_ips), f"openpak_d2r_trust {label} ({bid}) IPS missing")
    if os.path.exists(d2r_ips):
        recs = parse_ips32(d2r_ips)
        check(len(recs) == 1 and recs[0][0] == want_off and len(recs[0][1]) == want_size,
              f"openpak_d2r_trust {label} record offset/size unexpected")
        if len(recs) == 1:
            data = recs[0][1]
            check(data.startswith(ca_pem) and set(data[len(ca_pem):]) <= {0x0A},
                  f"openpak_d2r_trust {label} payload must be romfs/ca.pem newline-padded")

# 2d2. Grounded v1.13 (01006F301AE9C000, build B46B22D9AC7E567BED7F1330B017C107):
#      4-byte IPS32 at header-included offset 0x226588C changing FPlatformUserBridgeSwitch::QueryUserInfo
#      return from `and w0, w19, #0x1` to `mov w0, wzr` (0x2a1f03e0) so ReadFriendList State 11 does not
#      deadlock waiting on a discarded completion delegate in Switch-only mode.
grounded_ips = os.path.join(
    ROOT,
    "romfs/patches/exefs_patches/openpak_grounded_friends",
    "B46B22D9AC7E567BED7F1330B017C10700000000.ips",
)
check(os.path.exists(grounded_ips), "openpak_grounded_friends IPS missing")
if os.path.exists(grounded_ips):
    recs = parse_ips32(grounded_ips)
    check(len(recs) == 1 and recs[0] == (0x226588C, b"\xE0\x03\x1F\x2A"),
          f"openpak_grounded_friends IPS record unexpected: {recs!r}")

# 2e. Every shipped .ips filename must satisfy Atmosphere's IsIpsFileForModule rules:
#     valid hex build id, even length, 2..64 hex chars (1..32 bytes), and every file
#     must parse cleanly as IPS (PATCH..EOF) or IPS32 (IPS32..EEOF).
for dirpath, _, filenames in os.walk(os.path.join(ROOT, "romfs/patches")):
    for fname in sorted(filenames):
        if not fname.endswith(".ips"):
            continue
        stem = fname[:-4]
        full = os.path.join(dirpath, fname)
        rel = os.path.relpath(full, ROOT)
        check(2 <= len(stem) <= 64 and len(stem) % 2 == 0 and all(c in "0123456789ABCDEFabcdef" for c in stem),
              f"{rel}: build id stem {stem!r} is invalid for Atmosphere (len={len(stem)})")
        hdr = open(full, "rb").read(5)
        try:
            if hdr == b"PATCH":
                parse_ips(full)
            elif hdr == b"IPS32":
                parse_ips32(full)
            else:
                check(False, f"{rel}: unexpected IPS magic {hdr!r}")
        except AssertionError as e:
            check(False, str(e))

# 3. The store-trust FS change is compiled into OpenPak's fusee (romfs/system/fusee-1.12.3.bin,
#    docs/install-trust.md). Atmosphere's fusee (1.11.2 through 1.12.3) reads no /atmosphere/kip_patches, so no
#    kip_patches payload may ship: it would look installed and do nothing.
check(not os.path.exists(os.path.join(ROOT, "romfs/patches/kip_patches")),
      "romfs/patches/kip_patches must not ship (fusee never reads it)")

if fails:
    print("patch/payload checks FAILED:")
    for f in fails:
        print("  -", f)
    sys.exit(1)
print("patch artifacts: all checks passed")
