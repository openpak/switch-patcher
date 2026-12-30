#!/usr/bin/env python3
"""Render clean-room OpenPak Switch HOME & eShop loading branding and pack romfs/qlaunch_brand.bin.

Payload format (v4, 49,952 bytes, magic "OPQB", CRC32 over body):
  Header (16 B):
    char     magic[4]         = "OPQB"
    uint32_t version          = 4
    uint32_t flags            = bit0=shop_icon, bit1=lhub_icon_bc1, bit2=shop_label,
                                bit3=lhub_label, bit4=lhub_colors, bit5=lion_logos,
                                bit6=overlay_msg, bit7=splay_brand, bit8=theme_chat
    uint32_t crc32            = IEEE CRC32 over bytes [16..49952)
  Body (49,936 B):
    uint8_t  shop_bc4[1024]        -- RdtIcoShop^s (20x40 mirrored BC4_UNORM, bh_log2=0)
    uint8_t  lhub_bc1[2048]        -- RdtIcoLR_00^s (40x40 full-color BC1_UNORM, bh_log2=0)
    char     shop_label[64]        -- UTF-8 NUL-terminated: "OpenPak eShop"
    char     lhub_label[64]        -- UTF-8 NUL-terminated: "OpenPak Chat"
    uint8_t  lhub_bg_rgba[4]       -- RdtBtnLR P_PictBase whiteColor (#10283AFF)
    uint8_t  lhub_fx_rgba[4]       -- RdtBtnLR P_Effect & RdtBtnShop P_Pict/P_Effect (#53D3C4FF)
    uint8_t  lion_bg_rgba[4]       -- LionStartHome P_SideMenuLogo whiteColor (#10283AFF)
    uint8_t  lion_home_bc1[11264]  -- LionStartHome_Logo^o (325x53 BC1_UNORM, bh_log2=1)
    uint8_t  lion_full_bc1[30720]  -- LionStart_Logo^o (450x90 BC1_UNORM, bh_log2=2)
    char     overlay_msg_label[64] -- UTF-8 NUL-terminated: "Sent a new message"
    uint8_t  overlay_badge_bc3[4096] -- OvlIcoVoicechatSmpB_64^t (64x64 BC3_UNORM, bh_log2=1)
    uint8_t  splay_bc4[512]        -- RdtIcoHomeSplayFrame^s (20x32 mirrored BC4_UNORM, bh_log2=0)
    char     splay_label[64]       -- UTF-8 NUL-terminated: "OpenPak Rewards"
    uint8_t  splay_fg_rgba[4]      -- RdtBtnSplay P_Pict_00 & P_Effect whiteColor (#F4C542FF)

All artwork is clean-room OpenPak SVG rendered via rsvg-convert; no Nintendo assets are used.
"""
from __future__ import annotations

import argparse
import io
import struct
import subprocess
import sys
import zlib
from pathlib import Path
from PIL import Image

MAGIC = b"OPQB"
VERSION = 4
FLAG_SHOP_ICON = 1 << 0
FLAG_LHUB_ICON = 1 << 1
FLAG_SHOP_LABEL = 1 << 2
FLAG_LHUB_LABEL = 1 << 3
FLAG_LHUB_COLORS = 1 << 4
FLAG_LION_LOGOS = 1 << 5
FLAG_OVERLAY_MSG = 1 << 6
FLAG_SPLAY_BRAND = 1 << 7
FLAG_THEME_CHAT = 1 << 8

SHOP_LABEL = "OpenPak eShop"
LHUB_LABEL = "OpenPak Chat"
OVERLAY_MSG_LABEL = "Sent a new message"
SPLAY_LABEL = "OpenPak Rewards"

# Exact RGB565-representable OpenPak deep navy (#102838 == from_rgb565(to_rgb565(0x14,0x29,0x38)))
# so BC1 opaque blocks blend with zero visible seam against BFLYT solid fills.
BG_NAVY = (0x10, 0x28, 0x3A, 0xFF)
TEAL = (0x53, 0xD3, 0xC4, 0xFF)
BLURPLE = (0x58, 0x65, 0xF2, 0xFF)
GOLD = (0xE8, 0xA8, 0x18, 0xFF)
BG_HEX = "#10283a"
TEAL_HEX = "#53d3c4"

# Clean-room 40x40 symmetrical shopping bag with OpenPak's twin-dot capsule motif inside.
SHOP_ICON_SVG = """<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 40 40" width="160" height="160" fill="none">
  <path d="M13.5 13V9.5C13.5 5.91 16.41 3 20 3C23.59 3 26.5 5.91 26.5 9.5V13"
        stroke="#fff" stroke-width="3.2" stroke-linecap="round"/>
  <path d="M7.2 12.2H32.8C33.6 12.2 34.25 12.8 34.35 13.6L36.2 33.4C36.32 34.7 35.3 35.8 34 35.8H6C4.7 35.8 3.68 34.7 3.8 33.4L5.65 13.6C5.75 12.8 6.4 12.2 7.2 12.2Z"
        stroke="#fff" stroke-width="3.1" stroke-linejoin="round"/>
  <rect x="11.2" y="19.5" width="17.6" height="9.4" rx="4.7" stroke="#fff" stroke-width="2.4"/>
  <circle cx="16.2" cy="24.2" r="2.1" fill="#fff"/>
  <circle cx="23.8" cy="24.2" r="2.1" fill="#fff"/>
</svg>
"""

# Community speech bubbles from assets/images/openpak-mark.svg.
LHUB_ICON_SVG = """<svg xmlns="http://www.w3.org/2000/svg" viewBox="18 18 74 74">
  <path fill="#53D3C4" fill-rule="evenodd" d="M43 28H58C68 28 75 35 75 45V48C75 58 68 65 58 65H48L35 73V63C29 60 26 55 26 48V45C26 35 33 28 43 28Z M38 46a4 4 0 1 0 8 0a4 4 0 1 0 -8 0Z M55 46a4 4 0 1 0 8 0a4 4 0 1 0 -8 0Z"/>
  <path fill="#FFFFFF" d="M80 46C86 50 87 59 83 66Q81 70 76 73V81L64 74H54Q49 74 46 72L50 70H58C71 70 80 61 80 48Z"/>
</svg>
"""

# LionStartHome_Logo^o (325x53 opaque) — sidebar header logo during eShop load from HOME.
LION_HOME_SVG = f"""<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 325 53" width="650" height="106" fill="none">
  <rect width="325" height="53" fill="{BG_HEX}"/>
  <g transform="translate(46, 8.5) scale(0.28125)">
    <g transform="rotate(-35 64 64)">
      <path fill="{TEAL_HEX}" d="M60 6H69C92 6 111 19 119 39H92C86 32 78 29 68 29H60C39 29 28 41 28 62V82H5V62C5 28 26 6 60 6Z"/>
      <path fill="#fff" transform="rotate(180 64 64)" d="M60 6H69C92 6 111 19 119 39H92C86 32 78 29 68 29H60C39 29 28 41 28 62V82H5V62C5 28 26 6 60 6Z"/>
      <circle cx="49" cy="64" r="10.5" fill="{TEAL_HEX}"/>
      <circle cx="79" cy="64" r="10.5" fill="#fff"/>
    </g>
  </g>
  <text x="92" y="34" font-family="Noto Sans, DejaVu Sans, sans-serif" font-size="22" font-weight="700" letter-spacing="0.2">
    <tspan fill="#ffffff">OpenPak</tspan><tspan dx="6" fill="{TEAL_HEX}">eShop</tspan>
  </text>
</svg>
"""

# LionStart_Logo^o (450x90 opaque) — centered logo during full-screen eShop load.
LION_FULL_SVG = f"""<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 450 90" width="900" height="180" fill="none">
  <rect width="450" height="90" fill="{BG_HEX}"/>
  <g transform="translate(36, 13) scale(0.5)">
    <g transform="rotate(-35 64 64)">
      <path fill="{TEAL_HEX}" d="M60 6H69C92 6 111 19 119 39H92C86 32 78 29 68 29H60C39 29 28 41 28 62V82H5V62C5 28 26 6 60 6Z"/>
      <path fill="#fff" transform="rotate(180 64 64)" d="M60 6H69C92 6 111 19 119 39H92C86 32 78 29 68 29H60C39 29 28 41 28 62V82H5V62C5 28 26 6 60 6Z"/>
      <circle cx="49" cy="64" r="10.5" fill="{TEAL_HEX}"/>
      <circle cx="79" cy="64" r="10.5" fill="#fff"/>
    </g>
  </g>
  <text x="116" y="57" font-family="Noto Sans, DejaVu Sans, sans-serif" font-size="36" font-weight="700" letter-spacing="0.4">
    <tspan fill="#ffffff">OpenPak</tspan><tspan dx="10" fill="{TEAL_HEX}">eShop</tspan>
  </text>
</svg>
"""

# OvlIcoVoicechatSmpB_64^t (64x64 BC3_UNORM) — OpenPak teal 58x87 right-side HOME cap for
# top-left DM toast (matching Switch's official OvnFriendInvitation right cap geometry).
# Designed in 58x87 viewBox with preserveAspectRatio="none" so when P_Phone draws the
# 64x64 texture at 58x87 on screen, the HOME circle and icon are 1:1 undistorted.
# Exact RGB565-representable OpenPak teal (#108e84) so BC3 blocks blend with zero seams.
OVERLAY_CAP_TEAL = "#108e84"
OVERLAY_BADGE_SVG = f"""<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 58 87" preserveAspectRatio="none" width="256" height="256" fill="none">
  <rect x="0" y="0" width="58" height="87" fill="{OVERLAY_CAP_TEAL}" fill-opacity="0.95"/>
  <circle cx="29" cy="43.5" r="18.2" stroke="#ffffff" stroke-opacity="0.38" stroke-width="1.6"/>
  <circle cx="29" cy="43.5" r="13.8" fill="#ffffff"/>
  <path d="M29 36.2L21.6 42.8H23.8V49.2H27.3V45.0H30.7V49.2H34.2V42.8H36.4L29 36.2Z" fill="{OVERLAY_CAP_TEAL}"/>
</svg>
"""

# Clean-room 40x32 symmetrical OpenPak Rewards star emblem for RdtIcoHomeSplayFrame^s
# (left 20x32 half encoded as BC4_UNORM and mirrored horizontally by RdtBtnSplay.bflyt P_Pict_00).
SPLAY_ICON_SVG = """<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 40 32" width="160" height="128" fill="none">
  <path d="M20 2.2 L24.55 11.45 L34.75 12.90 L27.35 20.05 L29.10 30.20 L20 25.40 L10.90 30.20 L12.65 20.05 L5.25 12.90 L15.45 11.45 Z"
        fill="#fff" stroke="#fff" stroke-width="2.0" stroke-linejoin="round"/>
</svg>
"""


# Symmetric silhouette with open eye cutouts for the mirrored HOME texture.
DISCORD_ICON_SVG = """<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 40 32">
  <path fill="#fff" fill-rule="evenodd" d="
    M2 24 Q1 14 7 6 Q11 3.5 15 3 L16.3 5.6 Q20 5 23.7 5.6 L25 3
    Q29 3.5 33 6 Q39 14 38 24 Q34 27.5 28 29 L25.5 25
    Q29.5 23.8 31 22 L29.5 21.3 Q20 26 10.5 21.3 L9 22
    Q10.5 23.8 14.5 25 L12 29 Q6 27.5 2 24 Z
    M16.8 16.3 a3 3.6 0 1 1 -6 0 a3 3.6 0 1 1 6 0
    M29.2 16.3 a3 3.6 0 1 1 -6 0 a3 3.6 0 1 1 6 0"/>
</svg>"""


def render_svg_rgba(svg_text: str, width: int, height: int, scale: int = 4) -> list[list[tuple[int, int, int, int]]]:
    png_bytes = subprocess.check_output(
        ["rsvg-convert", "-w", str(width * scale), "-h", str(height * scale)],
        input=svg_text.encode("utf-8"),
    )
    img = Image.open(io.BytesIO(png_bytes)).convert("RGBA")
    img = img.resize((width, height), Image.Resampling.LANCZOS)
    px = img.load()
    return [[px[x, y] for x in range(width)] for y in range(height)]


def get_addr_block_linear(x: int, y: int, width_bytes: int, block_height_gobs: int) -> int:
    """Tegra X1 block-linear addressing (GOB = 64 bytes wide x 8 rows)."""
    image_width_in_gobs = (width_bytes + 63) // 64
    gob_addr = (
        (y // (8 * block_height_gobs)) * 512 * block_height_gobs * image_width_in_gobs
        + (x // 64) * 512 * block_height_gobs
        + ((y % (8 * block_height_gobs)) // 8) * 512
    )
    x &= 63
    y &= 7
    return (
        gob_addr
        + ((x & 32) << 3)
        + ((y & 6) << 5)
        + ((x & 16) << 1)
        + ((y & 1) << 4)
        + (x & 15)
    )


def encode_bc4_block(vals: list[int]) -> bytes:
    lo, hi = min(vals), max(vals)
    if lo == hi:
        return struct.pack("<BB", hi, lo) + b"\x00" * 6
    a0, a1 = hi, lo
    pal = [a0, a1] + [((6 - i) * a0 + (1 + i) * a1) // 7 for i in range(6)]
    bits = 0
    err1 = 0
    for idx_pos, v in enumerate(vals):
        best_i = min(range(8), key=lambda pi: abs(v - pal[pi]))
        err1 += (v - pal[best_i]) ** 2
        bits |= (best_i & 7) << (idx_pos * 3)
    blk1 = struct.pack("<BB", a0, a1) + bits.to_bytes(6, "little")

    non_ext = [v for v in vals if v != 0 and v != 255]
    if non_ext:
        b0, b1 = min(non_ext), max(non_ext)
        pal2 = [b0, b1] + [((4 - i) * b0 + (1 + i) * b1) // 5 for i in range(4)] + [0, 255]
        bits2 = 0
        err2 = 0
        for idx_pos, v in enumerate(vals):
            best_i = min(range(8), key=lambda pi: abs(v - pal2[pi]))
            err2 += (v - pal2[best_i]) ** 2
            bits2 |= (best_i & 7) << (idx_pos * 3)
        if err2 < err1:
            return struct.pack("<BB", b0, b1) + bits2.to_bytes(6, "little")
    return blk1


def encode_bc4_tegra(alpha: list[list[int]], expected_size: int, bh_log2: int = 0) -> bytes:
    h, w = len(alpha), len(alpha[0])
    bw, bh = (w + 3) // 4, (h + 3) // 4
    out = bytearray(expected_size)
    for by in range(bh):
        for bx in range(bw):
            vals = [alpha[min(by * 4 + py, h - 1)][min(bx * 4 + px, w - 1)] for py in range(4) for px in range(4)]
            off = get_addr_block_linear(bx * 8, by, bw * 8, 1 << bh_log2)
            assert off + 8 <= expected_size
            out[off : off + 8] = encode_bc4_block(vals)
    return bytes(out)


def to_rgb565(r: int, g: int, b: int) -> int:
    return ((r * 31 + 127) // 255 << 11) | ((g * 63 + 127) // 255 << 5) | ((b * 31 + 127) // 255)


def from_rgb565(c: int) -> tuple[int, int, int]:
    return (((c >> 11) * 255 + 15) // 31, (((c >> 5) & 63) * 255 + 31) // 63, ((c & 31) * 255 + 15) // 31)


def encode_bc1_opaque_block(pixels: list[tuple[int, int, int]]) -> bytes:
    """Encode 16 opaque RGB pixels into an 8-byte BC1_UNORM block (4-color opaque mode)."""
    # Fast PCA-free luminance-min/max + bounding-box diagonal endpoints
    uniq = set(pixels)
    if len(uniq) == 1:
        c = to_rgb565(*pixels[0])
        # Use 4-color mode (c0 > c1) if possible, else both equal (index 0)
        return struct.pack("<HHI", c, c, 0)

    # Pick endpoints with maximal Euclidean distance in RGB
    pts = list(uniq)
    best_d = -1
    p0 = p1 = pts[0]
    for i in range(len(pts)):
        a = pts[i]
        for j in range(i + 1, len(pts)):
            b = pts[j]
            d = (a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2 + (a[2] - b[2]) ** 2
            if d > best_d:
                best_d = d
                p0, p1 = a, b
    c0, c1 = to_rgb565(*p0), to_rgb565(*p1)
    if c0 < c1:
        c0, c1 = c1, c0
    if c0 == c1:
        return struct.pack("<HHI", c0, c1, 0)
    r0, g0, b0 = from_rgb565(c0)
    r1, g1, b1 = from_rgb565(c1)
    pal = [
        (r0, g0, b0),
        (r1, g1, b1),
        ((2 * r0 + r1 + 1) // 3, (2 * g0 + g1 + 1) // 3, (2 * b0 + b1 + 1) // 3),
        ((r0 + 2 * r1 + 1) // 3, (g0 + 2 * g1 + 1) // 3, (b0 + 2 * b1 + 1) // 3),
    ]
    bits = 0
    for idx_pos, (r, g, b) in enumerate(pixels):
        best_i = 0
        best_e = 10**9
        for pi, (pr, pg, pb) in enumerate(pal):
            e = (r - pr) ** 2 + (g - pg) ** 2 + (b - pb) ** 2
            if e < best_e:
                best_e = e
                best_i = pi
        bits |= (best_i & 3) << (idx_pos * 2)
    return struct.pack("<HHI", c0, c1, bits)


def encode_chat_icon(rgba):
    """BC1 three-color mode reserves index 3 for the HOME background."""
    out = bytearray(2048)
    for by in range(10):
        for bx in range(10):
            bits = 0
            for i in range(16):
                red, _, _, alpha = rgba[4 * by + i // 4][4 * bx + i % 4]
                index = 3 if alpha < 128 else int(red <= 170)
                bits |= index << (2 * i)
            off = get_addr_block_linear(bx * 8, by, 80, 1)
            struct.pack_into("<HHI", out, off, to_rgb565(0x10, 0x98, 0x90), to_rgb565(*TEAL[:3]), bits)
    return bytes(out)


def encode_bc1_tegra(rgba: list[list[tuple[int, int, int, int]]], expected_size: int, bh_log2: int) -> bytes:
    h, w = len(rgba), len(rgba[0])
    bw, bh = (w + 3) // 4, (h + 3) // 4
    out = bytearray(expected_size)
    for by in range(bh):
        for bx in range(bw):
            pixels = [rgba[min(by * 4 + py, h - 1)][min(bx * 4 + px, w - 1)][:3] for py in range(4) for px in range(4)]
            off = get_addr_block_linear(bx * 8, by, bw * 8, 1 << bh_log2)
            assert off + 8 <= expected_size, f"off={off} >= {expected_size}"
            out[off : off + 8] = encode_bc1_opaque_block(pixels)
    return bytes(out)


def encode_bc3_tegra(rgba: list[list[tuple[int, int, int, int]]], expected_size: int, bh_log2: int) -> bytes:
    """Encode RGBA pixels to Tegra X1 block-linear BC3_UNORM (16 bytes per 4x4 block)."""
    h, w = len(rgba), len(rgba[0])
    bw, bh = (w + 3) // 4, (h + 3) // 4
    out = bytearray(expected_size)
    for by in range(bh):
        for bx in range(bw):
            block = [rgba[min(by * 4 + py, h - 1)][min(bx * 4 + px, w - 1)] for py in range(4) for px in range(4)]
            alphas = [p[3] for p in block]
            opaque = [p[:3] for p in block if p[3] >= 16]
            fallback = opaque[0] if opaque else (0, 0, 0)
            rgb = [p[:3] if p[3] >= 16 else fallback for p in block]
            off = get_addr_block_linear(bx * 16, by, bw * 16, 1 << bh_log2)
            assert off + 16 <= expected_size, f"off={off} >= {expected_size}"
            out[off : off + 8] = encode_bc4_block(alphas)
            out[off + 8 : off + 16] = encode_bc1_opaque_block(rgb)
    return bytes(out)


def decode_bc3_tegra(swizzled: bytes, w: int, h: int, bh_log2: int) -> Image.Image:
    bw, bh = (w + 3) // 4, (h + 3) // 4
    img = Image.new("RGBA", (w, h))
    px = img.load()
    for by in range(bh):
        for bx in range(bw):
            off = get_addr_block_linear(bx * 16, by, bw * 16, 1 << bh_log2)
            ablk = swizzled[off : off + 8]
            a0, a1 = ablk[0], ablk[1]
            abits = int.from_bytes(ablk[2:8], "little")
            apal = [a0, a1]
            if a0 > a1:
                apal += [((6 - i) * a0 + (1 + i) * a1) // 7 for i in range(6)]
            else:
                apal += [((4 - i) * a0 + (1 + i) * a1) // 5 for i in range(4)] + [0, 255]
            c0, c1, cbits = struct.unpack("<HHI", swizzled[off + 8 : off + 16])
            r0, g0, b0 = from_rgb565(c0)
            r1, g1, b1 = from_rgb565(c1)
            cpal = [
                (r0, g0, b0),
                (r1, g1, b1),
                ((2 * r0 + r1 + 1) // 3, (2 * g0 + g1 + 1) // 3, (2 * b0 + b1 + 1) // 3),
                ((r0 + 2 * r1 + 1) // 3, (g0 + 2 * g1 + 1) // 3, (b0 + 2 * b1 + 1) // 3),
            ]
            for py in range(4):
                for px_i in range(4):
                    if bx * 4 + px_i < w and by * 4 + py < h:
                        idx = py * 4 + px_i
                        r, g, b = cpal[(cbits >> (idx * 2)) & 3]
                        a = apal[(abits >> (idx * 3)) & 7]
                        px[bx * 4 + px_i, by * 4 + py] = (r, g, b, a)
    return img


def decode_bc1_tegra(swizzled: bytes, w: int, h: int, bh_log2: int) -> Image.Image:
    bw, bh = (w + 3) // 4, (h + 3) // 4
    img = Image.new("RGBA", (w, h))
    px = img.load()
    for by in range(bh):
        for bx in range(bw):
            off = get_addr_block_linear(bx * 8, by, bw * 8, 1 << bh_log2)
            c0, c1, bits = struct.unpack("<HHI", swizzled[off : off + 8])
            r0, g0, b0 = from_rgb565(c0)
            r1, g1, b1 = from_rgb565(c1)
            pal = [
                (r0, g0, b0),
                (r1, g1, b1),
                ((2 * r0 + r1 + 1) // 3, (2 * g0 + g1 + 1) // 3, (2 * b0 + b1 + 1) // 3),
                ((r0 + 2 * r1 + 1) // 3, (g0 + 2 * g1 + 1) // 3, (b0 + 2 * b1 + 1) // 3),
            ]
            if c0 <= c1:
                pal[2] = tuple((v + w) // 2 for v, w in zip(pal[0], pal[1]))
                pal[3] = (0, 0, 0, 0)
            for py in range(4):
                for px_i in range(4):
                    if bx * 4 + px_i < w and by * 4 + py < h:
                        px[bx * 4 + px_i, by * 4 + py] = pal[(bits >> ((py * 4 + px_i) * 2)) & 3]
    return img


def decode_bc4_tegra(swizzled: bytes, w: int, h: int, bh_log2: int = 0) -> list[list[int]]:
    bw, bh = (w + 3) // 4, (h + 3) // 4
    img = [[0] * w for _ in range(h)]
    for by in range(bh):
        for bx in range(bw):
            off = get_addr_block_linear(bx * 8, by, bw * 8, 1 << bh_log2)
            blk = swizzled[off : off + 8]
            a0, a1 = blk[0], blk[1]
            bits = int.from_bytes(blk[2:8], "little")
            pal = [a0, a1]
            if a0 > a1:
                pal += [((6 - i) * a0 + (1 + i) * a1) // 7 for i in range(6)]
            else:
                pal += [((4 - i) * a0 + (1 + i) * a1) // 5 for i in range(4)] + [0, 255]
            for py in range(4):
                for px_i in range(4):
                    if bx * 4 + px_i < w and by * 4 + py < h:
                        img[by * 4 + py][bx * 4 + px_i] = pal[(bits >> ((py * 4 + px_i) * 3)) & 7]
    return img


def pack_label(text: str, field_len: int = 64) -> bytes:
    raw = text.encode("utf-8")
    if len(raw) >= field_len:
        raise ValueError(f"label too long ({len(raw)} >= {field_len}): {text!r}")
    return raw + b"\x00" * (field_len - len(raw))


def build_brand_blob(
    shop_label: str = SHOP_LABEL,
    lhub_label: str = LHUB_LABEL,
    overlay_msg_label: str = OVERLAY_MSG_LABEL,
    splay_label: str = SPLAY_LABEL,
    *, discord: bool = False,
):
    shop_rgba = render_svg_rgba(SHOP_ICON_SVG, 40, 40, scale=4)
    shop_half = [[shop_rgba[y][x][3] for x in range(20)] for y in range(40)]
    shop_bc4 = encode_bc4_tegra(shop_half, expected_size=1024, bh_log2=0)

    lhub_rgba = render_svg_rgba(LHUB_ICON_SVG, 40, 40, scale=4)
    lhub_bc1 = encode_chat_icon(lhub_rgba)

    lion_home_rgba = render_svg_rgba(LION_HOME_SVG, 325, 53, scale=2)
    lion_home_bc1 = encode_bc1_tegra(lion_home_rgba, expected_size=11264, bh_log2=1)

    lion_full_rgba = render_svg_rgba(LION_FULL_SVG, 450, 90, scale=2)
    lion_full_bc1 = encode_bc1_tegra(lion_full_rgba, expected_size=30720, bh_log2=2)

    badge_rgba = render_svg_rgba(OVERLAY_BADGE_SVG, 64, 64, scale=4)
    overlay_badge_bc3 = encode_bc3_tegra(badge_rgba, expected_size=4096, bh_log2=1)

    splay_rgba = render_svg_rgba(DISCORD_ICON_SVG if discord else SPLAY_ICON_SVG, 40, 32, scale=4)
    splay_half = [[splay_rgba[y][x][3] for x in range(20)] for y in range(32)]
    splay_bc4 = encode_bc4_tegra(splay_half, expected_size=512, bh_log2=0)

    body = (
        shop_bc4
        + lhub_bc1
        + pack_label(shop_label)
        + pack_label(lhub_label)
        + bytes(BG_NAVY)
        + bytes(TEAL)
        + bytes(BG_NAVY)
        + lion_home_bc1
        + lion_full_bc1
        + pack_label(overlay_msg_label)
        + overlay_badge_bc3
        + splay_bc4
        + pack_label("Discord" if discord else splay_label)
        + bytes(BLURPLE if discord else GOLD)
    )
    crc = zlib.crc32(body) & 0xFFFFFFFF
    flags = (
        FLAG_SHOP_ICON | FLAG_LHUB_ICON | FLAG_SHOP_LABEL | FLAG_LHUB_LABEL
        | FLAG_THEME_CHAT | FLAG_LHUB_COLORS | FLAG_LION_LOGOS | FLAG_OVERLAY_MSG | FLAG_SPLAY_BRAND
    )
    header = struct.pack("<4sIII", MAGIC, VERSION, flags, crc)
    blob = header + body
    assert len(blob) == 16 + 1024 + 2048 + 64 + 64 + 4 + 4 + 4 + 11264 + 30720 + 64 + 4096 + 512 + 64 + 4 == 49952
    return blob, shop_bc4, lhub_bc1, lion_home_bc1, lion_full_bc1, overlay_badge_bc3, splay_bc4


def save_preview(shop_bc4: bytes, lhub_bc1: bytes, lion_home_bc1: bytes, lion_full_bc1: bytes, overlay_badge_bc3: bytes, splay_bc4: bytes, out_path: Path, tint=GOLD) -> None:
    shop_half = decode_bc4_tegra(shop_bc4, 20, 40)
    shop_40 = [row + list(reversed(row)) for row in shop_half]
    splay_half = decode_bc4_tegra(splay_bc4, 20, 32)
    splay_40 = [row + list(reversed(row)) for row in splay_half]
    lhub_img = decode_bc1_tegra(lhub_bc1, 40, 40, bh_log2=0)
    lh_img = decode_bc1_tegra(lion_home_bc1, 325, 53, bh_log2=1)
    lf_img = decode_bc1_tegra(lion_full_bc1, 450, 90, bh_log2=2)
    badge_img = decode_bc3_tegra(overlay_badge_bc3, 64, 64, bh_log2=1)

    def circle_bg(bg_rgb, circle_rgb):
        sz = 72
        tile = Image.new("RGB", (sz, sz), bg_rgb)
        px = tile.load()
        cx = cy = sz / 2.0
        r = 35.0
        for y in range(sz):
            for x in range(sz):
                dist = ((x + 0.5 - cx) ** 2 + (y + 0.5 - cy) ** 2) ** 0.5
                if dist <= r:
                    cov = min(1.0, max(0.0, r - dist + 0.5))
                    px[x, y] = tuple(int(circle_rgb[i] * cov + bg_rgb[i] * (1 - cov)) for i in range(3))
        return tile

    def shop_tile(bg_rgb, circle_rgb, icon_rgb):
        tile = circle_bg(bg_rgb, circle_rgb)
        px = tile.load()
        for y in range(40):
            for x in range(40):
                a = shop_40[y][x] / 255.0
                if a > 0:
                    base = px[16 + x, 16 + y]
                    px[16 + x, 16 + y] = tuple(int(icon_rgb[i] * a + base[i] * (1 - a)) for i in range(3))
        return tile.resize((144, 144), Image.Resampling.NEAREST)

    def splay_tile(bg_rgb, circle_rgb, icon_rgb):
        tile = circle_bg(bg_rgb, circle_rgb)
        px = tile.load()
        for y in range(32):
            for x in range(40):
                a = splay_40[y][x] / 255.0
                if a > 0:
                    base = px[16 + x, 20 + y]
                    px[16 + x, 20 + y] = tuple(int(icon_rgb[i] * a + base[i] * (1 - a)) for i in range(3))
        return tile.resize((144, 144), Image.Resampling.NEAREST)

    def lhub_tile(bg_rgb, circle_rgb):
        tile = circle_bg(bg_rgb, circle_rgb)
        tile.paste(lhub_img, (16, 16), lhub_img)
        return tile.resize((144, 144), Image.Resampling.NEAREST)

    sheet = Image.new("RGB", (820, 380), (24, 24, 28))
    sheet.paste(shop_tile((45, 45, 45), (60, 60, 60), TEAL[:3]), (20, 16))
    sheet.paste(lhub_tile((45, 45, 45), (60, 60, 60)), (178, 16))
    sheet.paste(splay_tile((45, 45, 45), (60, 60, 60), tint[:3]), (336, 16))
    sheet.paste(splay_tile((235, 235, 235), (255, 255, 255), tint[:3]), (494, 16))
    badge_dark = Image.new("RGBA", (144, 144), (45, 45, 45, 255))
    badge_dark.alpha_composite(badge_img.resize((112, 112), Image.Resampling.NEAREST), (16, 16))
    sheet.paste(badge_dark.convert("RGB"), (652, 16))
    sheet.paste(lh_img, (247, 182))
    sheet.paste(lf_img, (185, 256))
    sheet.paste(lhub_tile((235, 235, 235), (255, 255, 255)), (20, 200))
    sheet.save(out_path)


def main() -> int:
    repo = Path(__file__).resolve().parent.parent
    ap = argparse.ArgumentParser()
    ap.add_argument("-o", "--out", type=Path, default=repo / "romfs/qlaunch_brand.bin")
    ap.add_argument("--preview", type=Path, default=None, help="Optional PNG preview path")
    ap.add_argument("--check", action="store_true", help="Verify existing file matches generated output")
    ap.add_argument("--discord", action="store_true", help="Brand GameShare for the Discord applet")
    args = ap.parse_args()
    if args.discord and args.out.resolve() == (repo / "romfs/qlaunch_brand.bin").resolve():
        ap.error("Use --out for the optional Discord package")

    blob, shop_bc4, lhub_bc1, lion_home_bc1, lion_full_bc1, overlay_badge_bc3, splay_bc4 = build_brand_blob(discord=args.discord)
    if args.preview:
        args.preview.parent.mkdir(parents=True, exist_ok=True)
        save_preview(shop_bc4, lhub_bc1, lion_home_bc1, lion_full_bc1, overlay_badge_bc3, splay_bc4, args.preview, BLURPLE if args.discord else GOLD)
        print(f"preview: {args.preview}")

    if args.check:
        if not args.out.exists():
            print(f"MISSING: {args.out}", file=sys.stderr)
            return 1
        actual = args.out.read_bytes()
        if actual != blob:
            print(f"STALE: {args.out} differs from render-qlaunch-brand.py output", file=sys.stderr)
            return 1
        print(f"OK: {args.out} ({len(blob)} bytes, crc32=0x{struct.unpack('<I', blob[12:16])[0]:08x})")
        return 0

    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_bytes(blob)
    print(f"wrote {args.out} ({len(blob)} bytes, crc32=0x{struct.unpack('<I', blob[12:16])[0]:08x})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
