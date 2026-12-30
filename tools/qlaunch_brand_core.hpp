#pragma once
/*
 * Clean-room in-memory patcher for Switch HOME Menu (qlaunch 0100000000001000) RomFS assets:
 *   - lyt/ResidentMenu.szs -> timg/__Combined.bntx:
 *       RdtIcoShop^s  (20x40 BC4_UNORM, 1024 B, mirrored by RdtBtnShop.bflyt)
 *       RdtIcoLR_00^s (40x40 BC4_UNORM, 2048 B, used by RdtBtnLR.bflyt)
 *   - message/<Locale>/qlaunch.msbt.szs:
 *       RdtSystemTitle_Shop -> shop_label (default "OpenPak eShop")
 *       RdtSystemTitle_Lhub -> lhub_label (default "OpenPak Chat")
 *
 * Strictly freestanding (C++17, no exceptions, no RTTI, no large stack allocations) and
 * strictly fail-soft: any unexpected layout, dimension, format, or allocation failure leaves
 * the original RomFS file untouched.
 */

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace openpak::qlaunch_brand {

    inline constexpr char     BrandMagic[4]       = {'O', 'P', 'Q', 'B'};
    inline constexpr uint32_t BrandVersionV3      = 3;
    inline constexpr uint32_t BrandVersion        = 4;
    inline constexpr uint32_t FlagShopIcon        = 1u << 0;
    inline constexpr uint32_t FlagLhubIcon        = 1u << 1;
    inline constexpr uint32_t FlagShopLabel       = 1u << 2;
    inline constexpr uint32_t FlagLhubLabel       = 1u << 3;
    inline constexpr uint32_t FlagLhubColors      = 1u << 4;
    inline constexpr uint32_t FlagLionLogos       = 1u << 5;
    inline constexpr uint32_t FlagOverlayMsg      = 1u << 6;
    inline constexpr uint32_t FlagSplayBrand      = 1u << 7;

    inline constexpr uint32_t FlagThemeChat       = 1u << 8;

    inline constexpr size_t   ShopBc4Size         = 1024;
    inline constexpr size_t   LhubBc1Size         = 2048;
    inline constexpr size_t   LabelMaxBytes       = 64;
    inline constexpr size_t   LionHomeBc1Size     = 11264;
    inline constexpr size_t   LionFullBc1Size     = 30720;
    inline constexpr size_t   OverlayBadgeBc3Size = 4096;
    inline constexpr size_t   SplayBc4Size        = 512;
    inline constexpr size_t   BrandFileSizeV3     = 16 + ShopBc4Size + LhubBc1Size + LabelMaxBytes * 2
                                                  + 4 + 4 + 4 + LionHomeBc1Size + LionFullBc1Size
                                                  + LabelMaxBytes + OverlayBadgeBc3Size;
    inline constexpr size_t   BrandFileSize       = BrandFileSizeV3 + SplayBc4Size + LabelMaxBytes + 4;
    inline constexpr size_t   MaxUncompBytes   = 2u * 1024u * 1024u;

    struct BrandPayload {
        uint32_t flags;
        uint8_t  shop_bc4[ShopBc4Size];
        uint8_t  lhub_bc1[LhubBc1Size];
        char     shop_label[LabelMaxBytes];
        char     lhub_label[LabelMaxBytes];
        uint8_t  lhub_bg_rgba[4];
        uint8_t  lhub_fx_rgba[4];
        uint8_t  lion_bg_rgba[4];
        uint8_t  lion_home_bc1[LionHomeBc1Size];
        uint8_t  lion_full_bc1[LionFullBc1Size];
        char     overlay_msg_label[LabelMaxBytes];
        uint8_t  overlay_badge_bc3[OverlayBadgeBc3Size];
        uint8_t  splay_bc4[SplayBc4Size];
        char     splay_label[LabelMaxBytes];
        uint8_t  splay_fg_rgba[4];
    };

    struct Allocator {
        void *(*alloc_temp)(size_t size);
        void  (*free_temp)(void *ptr, size_t size);
        void *(*alloc_out)(size_t size);
        void  (*free_out)(void *ptr, size_t size);
    };

    namespace detail {

        inline uint16_t ReadU16LE(const uint8_t *p) {
            return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
        }

        inline uint32_t ReadU32LE(const uint8_t *p) {
            return static_cast<uint32_t>(p[0])
                 | (static_cast<uint32_t>(p[1]) << 8)
                 | (static_cast<uint32_t>(p[2]) << 16)
                 | (static_cast<uint32_t>(p[3]) << 24);
        }

        inline uint64_t ReadU64LE(const uint8_t *p) {
            return static_cast<uint64_t>(ReadU32LE(p))
                 | (static_cast<uint64_t>(ReadU32LE(p + 4)) << 32);
        }

        inline uint32_t ReadU32BE(const uint8_t *p) {
            return (static_cast<uint32_t>(p[0]) << 24)
                 | (static_cast<uint32_t>(p[1]) << 16)
                 | (static_cast<uint32_t>(p[2]) << 8)
                 | static_cast<uint32_t>(p[3]);
        }

        inline void WriteU16LE(uint8_t *p, uint16_t v) {
            p[0] = static_cast<uint8_t>(v & 0xFFu);
            p[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
        }

        inline void WriteU32LE(uint8_t *p, uint32_t v) {
            p[0] = static_cast<uint8_t>(v & 0xFFu);
            p[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
            p[2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
            p[3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
        }

        inline void WriteF32LE(uint8_t *p, float f) {
            uint32_t bits = 0;
            std::memcpy(&bits, &f, sizeof(bits));
            WriteU32LE(p, bits);
        }

        inline void WriteU32BE(uint8_t *p, uint32_t v) {
            p[0] = static_cast<uint8_t>((v >> 24) & 0xFFu);
            p[1] = static_cast<uint8_t>((v >> 16) & 0xFFu);
            p[2] = static_cast<uint8_t>((v >> 8) & 0xFFu);
            p[3] = static_cast<uint8_t>(v & 0xFFu);
        }

        inline uint32_t Crc32(const uint8_t *data, size_t size) {
            uint32_t crc = 0xFFFFFFFFu;
            for (size_t i = 0; i < size; ++i) {
                crc ^= data[i];
                for (int b = 0; b < 8; ++b) {
                    const uint32_t mask = static_cast<uint32_t>(-static_cast<int32_t>(crc & 1u));
                    crc = (crc >> 1) ^ (0xEDB88320u & mask);
                }
            }
            return ~crc;
        }

        inline size_t AlignUp16(size_t n) {
            return (n + 15u) & ~size_t{15u};
        }

        /* Convert UTF-8 (BMP codepoints) to NUL-terminated UTF-16LE bytes. Returns byte count or 0 on error. */
        inline size_t Utf8ToUtf16LE(const char *utf8, uint8_t *out, size_t out_cap) {
            size_t out_pos = 0;
            const auto *s = reinterpret_cast<const uint8_t *>(utf8);
            while (*s != 0) {
                uint32_t cp = 0;
                if (*s < 0x80u) {
                    cp = *s++;
                } else if ((*s & 0xE0u) == 0xC0u) {
                    if ((s[1] & 0xC0u) != 0x80u) return 0;
                    cp = (static_cast<uint32_t>(s[0] & 0x1Fu) << 6) | static_cast<uint32_t>(s[1] & 0x3Fu);
                    if (cp < 0x80u) return 0;
                    s += 2;
                } else if ((*s & 0xF0u) == 0xE0u) {
                    if ((s[1] & 0xC0u) != 0x80u || (s[2] & 0xC0u) != 0x80u) return 0;
                    cp = (static_cast<uint32_t>(s[0] & 0x0Fu) << 12)
                       | (static_cast<uint32_t>(s[1] & 0x3Fu) << 6)
                       | static_cast<uint32_t>(s[2] & 0x3Fu);
                    if (cp < 0x800u || (cp >= 0xD800u && cp <= 0xDFFFu)) return 0;
                    s += 3;
                } else {
                    return 0;
                }
                if (out_pos + 4 > out_cap) return 0;
                WriteU16LE(out + out_pos, static_cast<uint16_t>(cp));
                out_pos += 2;
            }
            if (out_pos + 2 > out_cap) return 0;
            WriteU16LE(out + out_pos, 0);
            out_pos += 2;
            return out_pos;
        }

        inline uint32_t Hash3(const uint8_t *p) {
            const uint32_t v = (static_cast<uint32_t>(p[0]) << 16)
                             | (static_cast<uint32_t>(p[1]) << 8)
                             | static_cast<uint32_t>(p[2]);
            return ((v * 2654435761u) >> 20) & 0xFFFu;
        }

    } // namespace detail

    inline bool ValidateBrandBlob(const uint8_t *data, size_t size, BrandPayload *out) {
        if (data == nullptr || (size != BrandFileSize && size != BrandFileSizeV3)) {
            return false;
        }
        if (std::memcmp(data, BrandMagic, 4) != 0) {
            return false;
        }
        const uint32_t version = detail::ReadU32LE(data + 4);
        const uint32_t flags   = detail::ReadU32LE(data + 8);
        const uint32_t crc     = detail::ReadU32LE(data + 12);
        const bool is_v4 = (version == BrandVersion && size == BrandFileSize);
        const bool is_v3 = (version == BrandVersionV3 && size == BrandFileSizeV3);
        if (!is_v4 && !is_v3) {
            return false;
        }
        if (detail::Crc32(data + 16, size - 16) != crc) {
            return false;
        }
        const char *shop_lbl = reinterpret_cast<const char *>(data + 16 + ShopBc4Size + LhubBc1Size);
        const char *lhub_lbl = shop_lbl + LabelMaxBytes;
        const char *ovl_lbl  = reinterpret_cast<const char *>(
            data + 16 + ShopBc4Size + LhubBc1Size + LabelMaxBytes * 2 + 12 + LionHomeBc1Size + LionFullBc1Size);
        if (std::memchr(shop_lbl, 0, LabelMaxBytes) == nullptr ||
            std::memchr(lhub_lbl, 0, LabelMaxBytes) == nullptr ||
            std::memchr(ovl_lbl, 0, LabelMaxBytes) == nullptr) {
            return false;
        }
        if (is_v4) {
            const char *splay_lbl = reinterpret_cast<const char *>(data + BrandFileSizeV3 + SplayBc4Size);
            if (std::memchr(splay_lbl, 0, LabelMaxBytes) == nullptr) {
                return false;
            }
        }
        if (out != nullptr) {
            std::memset(out, 0, sizeof(*out));
            out->flags = is_v4 ? flags : (flags & ~FlagSplayBrand);
            size_t ofs = 16;
            std::memcpy(out->shop_bc4, data + ofs, ShopBc4Size); ofs += ShopBc4Size;
            std::memcpy(out->lhub_bc1, data + ofs, LhubBc1Size); ofs += LhubBc1Size;
            std::memcpy(out->shop_label, data + ofs, LabelMaxBytes); ofs += LabelMaxBytes;
            std::memcpy(out->lhub_label, data + ofs, LabelMaxBytes); ofs += LabelMaxBytes;
            std::memcpy(out->lhub_bg_rgba, data + ofs, 4); ofs += 4;
            std::memcpy(out->lhub_fx_rgba, data + ofs, 4); ofs += 4;
            std::memcpy(out->lion_bg_rgba, data + ofs, 4); ofs += 4;
            std::memcpy(out->lion_home_bc1, data + ofs, LionHomeBc1Size); ofs += LionHomeBc1Size;
            std::memcpy(out->lion_full_bc1, data + ofs, LionFullBc1Size); ofs += LionFullBc1Size;
            std::memcpy(out->overlay_msg_label, data + ofs, LabelMaxBytes); ofs += LabelMaxBytes;
            std::memcpy(out->overlay_badge_bc3, data + ofs, OverlayBadgeBc3Size); ofs += OverlayBadgeBc3Size;
            if (is_v4) {
                std::memcpy(out->splay_bc4, data + ofs, SplayBc4Size); ofs += SplayBc4Size;
                std::memcpy(out->splay_label, data + ofs, LabelMaxBytes); ofs += LabelMaxBytes;
                std::memcpy(out->splay_fg_rgba, data + ofs, 4);
            }
        }
        return true;
    }

    inline bool Yaz0Decompress(const uint8_t *src, size_t src_size,
                               uint8_t **out_buf, size_t *out_size,
                               const Allocator &alloc) {
        if (src == nullptr || src_size < 16 || std::memcmp(src, "Yaz0", 4) != 0) {
            return false;
        }
        const size_t uncomp_size = detail::ReadU32BE(src + 4);
        if (uncomp_size == 0 || uncomp_size > MaxUncompBytes) {
            return false;
        }
        auto *dst = static_cast<uint8_t *>(alloc.alloc_temp(uncomp_size));
        if (dst == nullptr) {
            return false;
        }

        size_t s = 16;
        size_t d = 0;
        while (d < uncomp_size) {
            if (s >= src_size) {
                alloc.free_temp(dst, uncomp_size);
                return false;
            }
            const uint8_t code = src[s++];
            for (int bit = 0; bit < 8 && d < uncomp_size; ++bit) {
                if ((code & (0x80u >> bit)) != 0) {
                    if (s >= src_size) {
                        alloc.free_temp(dst, uncomp_size);
                        return false;
                    }
                    dst[d++] = src[s++];
                } else {
                    if (s + 1 >= src_size) {
                        alloc.free_temp(dst, uncomp_size);
                        return false;
                    }
                    const uint8_t b1 = src[s++];
                    const uint8_t b2 = src[s++];
                    const size_t dist = ((static_cast<size_t>(b1 & 0x0Fu) << 8) | b2) + 1u;
                    size_t len = b1 >> 4;
                    if (len == 0) {
                        if (s >= src_size) {
                            alloc.free_temp(dst, uncomp_size);
                            return false;
                        }
                        len = static_cast<size_t>(src[s++]) + 0x12u;
                    } else {
                        len += 2u;
                    }
                    if (dist > d || d + len > uncomp_size) {
                        alloc.free_temp(dst, uncomp_size);
                        return false;
                    }
                    size_t copy_pos = d - dist;
                    for (size_t k = 0; k < len; ++k) {
                        dst[d++] = dst[copy_pos++];
                    }
                }
            }
        }

        *out_buf  = dst;
        *out_size = uncomp_size;
        return true;
    }

    inline bool Yaz0CompressFast(const uint8_t *src, size_t src_size,
                                 uint8_t **out_buf, size_t *out_size,
                                 const Allocator &alloc) {
        if (src == nullptr || src_size == 0 || src_size > MaxUncompBytes) {
            return false;
        }
        const size_t work_cap = 16u + src_size + (src_size + 7u) / 8u + 32u;
        auto *work = static_cast<uint8_t *>(alloc.alloc_temp(work_cap));
        if (work == nullptr) {
            return false;
        }

        constexpr size_t HashEntries = 4096u;
        constexpr size_t HashBytes   = HashEntries * sizeof(int32_t);
        auto *ht = static_cast<int32_t *>(alloc.alloc_temp(HashBytes));
        if (ht == nullptr) {
            alloc.free_temp(work, work_cap);
            return false;
        }
        std::memset(ht, 0xFF, HashBytes);

        std::memset(work, 0, 16);
        std::memcpy(work, "Yaz0", 4);
        detail::WriteU32BE(work + 4, static_cast<uint32_t>(src_size));

        size_t s = 0;
        size_t o = 16;
        while (s < src_size) {
            const size_t code_pos = o++;
            uint8_t code = 0;
            for (int bit = 0; bit < 8 && s < src_size; ++bit) {
                size_t best_len  = 0;
                size_t best_dist = 0;
                if (s + 3 <= src_size) {
                    const uint32_t h = detail::Hash3(src + s);
                    const int32_t cand = ht[h];
                    ht[h] = static_cast<int32_t>(s);
                    if (cand >= 0) {
                        const size_t dist = s - static_cast<size_t>(cand);
                        if (dist >= 1u && dist <= 4096u) {
                            const size_t max_len = (src_size - s < 273u) ? (src_size - s) : 273u;
                            size_t m = 0;
                            while (m < max_len && src[static_cast<size_t>(cand) + m] == src[s + m]) {
                                ++m;
                            }
                            if (m >= 3u) {
                                best_len  = m;
                                best_dist = dist;
                            }
                        }
                    }
                }

                if (best_len >= 3u) {
                    const size_t d_enc = best_dist - 1u;
                    if (best_len < 18u) {
                        work[o++] = static_cast<uint8_t>(((best_len - 2u) << 4) | ((d_enc >> 8) & 0x0Fu));
                        work[o++] = static_cast<uint8_t>(d_enc & 0xFFu);
                    } else {
                        work[o++] = static_cast<uint8_t>((d_enc >> 8) & 0x0Fu);
                        work[o++] = static_cast<uint8_t>(d_enc & 0xFFu);
                        work[o++] = static_cast<uint8_t>(best_len - 0x12u);
                    }
                    // Populate hash entries for a couple of skipped positions to improve ratio cheaply.
                    const size_t skip_end = (s + best_len < src_size - 2u) ? (s + best_len) : (src_size > 2u ? src_size - 2u : 0u);
                    for (size_t k = s + 1u; k < skip_end && k < s + 8u; ++k) {
                        ht[detail::Hash3(src + k)] = static_cast<int32_t>(k);
                    }
                    s += best_len;
                } else {
                    code |= static_cast<uint8_t>(0x80u >> bit);
                    work[o++] = src[s++];
                }
            }
            work[code_pos] = code;
        }

        alloc.free_temp(ht, HashBytes);

        auto *final_buf = static_cast<uint8_t *>(alloc.alloc_out(o));
        if (final_buf == nullptr) {
            alloc.free_temp(work, work_cap);
            return false;
        }
        std::memcpy(final_buf, work, o);
        alloc.free_temp(work, work_cap);

        *out_buf  = final_buf;
        *out_size = o;
        return true;
    }

    inline bool PatchResidentMenuSarcInPlace(uint8_t *sarc, size_t sarc_size, const BrandPayload &brand) {
        if ((brand.flags & (FlagShopIcon | FlagLhubIcon | FlagSplayBrand)) == 0) {
            return false;
        }
        if (sarc == nullptr || sarc_size < 0x20 || std::memcmp(sarc, "SARC", 4) != 0) {
            return false;
        }
        const uint16_t hdr_size = detail::ReadU16LE(sarc + 4);
        const uint16_t bom      = detail::ReadU16LE(sarc + 6);
        const uint32_t data_off = detail::ReadU32LE(sarc + 12);
        if (bom != 0xFEFFu || hdr_size < 0x14 || data_off > sarc_size) {
            return false;
        }
        if (hdr_size + 12u > sarc_size || std::memcmp(sarc + hdr_size, "SFAT", 4) != 0) {
            return false;
        }
        const uint16_t sfat_hdr_size = detail::ReadU16LE(sarc + hdr_size + 4);
        const uint16_t node_count    = detail::ReadU16LE(sarc + hdr_size + 6);
        const size_t nodes_off       = static_cast<size_t>(hdr_size) + sfat_hdr_size;
        const size_t sfnt_off        = nodes_off + static_cast<size_t>(node_count) * 16u;
        if (sfat_hdr_size < 12u || sfnt_off + 8u > sarc_size || std::memcmp(sarc + sfnt_off, "SFNT", 4) != 0) {
            return false;
        }
        const uint16_t sfnt_hdr_size = detail::ReadU16LE(sarc + sfnt_off + 4);
        const size_t names_base      = sfnt_off + sfnt_hdr_size;
        if (sfnt_hdr_size < 8u || names_base > data_off) {
            return false;
        }

        uint8_t *bntx        = nullptr;
        size_t   bntx_len    = 0;
        uint8_t *lr_bflyt    = nullptr;
        size_t   lr_len      = 0;
        uint8_t *shop_bflyt  = nullptr;
        size_t   shop_len    = 0;
        uint8_t *splay_bflyt = nullptr;
        size_t   splay_len   = 0;
        for (uint16_t i = 0; i < node_count; ++i) {
            const uint8_t *node   = sarc + nodes_off + static_cast<size_t>(i) * 16u;
            const uint32_t attrs  = detail::ReadU32LE(node + 4);
            const uint32_t nstart = detail::ReadU32LE(node + 8);
            const uint32_t nend   = detail::ReadU32LE(node + 12);
            if ((attrs & 0x01000000u) == 0) {
                continue;
            }
            const size_t name_off = names_base + static_cast<size_t>(attrs & 0x00FFFFFFu) * 4u;
            if (name_off >= data_off) {
                continue;
            }
            const void *nul = std::memchr(sarc + name_off, 0, data_off - name_off);
            if (nul == nullptr) {
                continue;
            }
            const char *fname = reinterpret_cast<const char *>(sarc + name_off);
            if (nend < nstart || static_cast<size_t>(data_off) + nend > sarc_size) {
                continue;
            }
            if (std::strcmp(fname, "timg/__Combined.bntx") == 0) {
                bntx     = sarc + data_off + nstart;
                bntx_len = static_cast<size_t>(nend - nstart);
            } else if (std::strcmp(fname, "blyt/RdtBtnLR.bflyt") == 0) {
                lr_bflyt = sarc + data_off + nstart;
                lr_len   = static_cast<size_t>(nend - nstart);
            } else if (std::strcmp(fname, "blyt/RdtBtnShop.bflyt") == 0) {
                shop_bflyt = sarc + data_off + nstart;
                shop_len   = static_cast<size_t>(nend - nstart);
            } else if (std::strcmp(fname, "blyt/RdtBtnSplay.bflyt") == 0) {
                splay_bflyt = sarc + data_off + nstart;
                splay_len   = static_cast<size_t>(nend - nstart);
            }
        }
        if (bntx == nullptr || bntx_len < 0x40 || std::memcmp(bntx, "BNTX\0\0\0\0", 8) != 0) {
            return false;
        }
        if (std::memcmp(bntx + 0x20, "NX  ", 4) != 0) {
            return false;
        }
        const uint32_t tex_count    = detail::ReadU32LE(bntx + 0x24);
        const uint64_t info_ptrs_off = detail::ReadU64LE(bntx + 0x28);
        if (tex_count == 0 || tex_count > 4096u || info_ptrs_off > bntx_len ||
            static_cast<uint64_t>(tex_count) * 8u > bntx_len - info_ptrs_off) {
            return false;
        }

        int patched = 0;
        for (uint32_t i = 0; i < tex_count; ++i) {
            const uint64_t brti_off = detail::ReadU64LE(bntx + info_ptrs_off + static_cast<size_t>(i) * 8u);
            if (brti_off > bntx_len || bntx_len - brti_off < 0x78u) {
                continue;
            }
            const uint8_t *brti = bntx + brti_off;
            if (std::memcmp(brti, "BRTI", 4) != 0) {
                continue;
            }
            const uint64_t name_ptr = detail::ReadU64LE(brti + 0x60);
            if (name_ptr > bntx_len || bntx_len - name_ptr < 2u) {
                continue;
            }
            const uint16_t nlen = detail::ReadU16LE(bntx + name_ptr);
            if (nlen == 0 || static_cast<uint64_t>(nlen) > bntx_len - name_ptr - 2u) {
                continue;
            }
            const char *tname = reinterpret_cast<const char *>(bntx + name_ptr + 2u);

            const bool is_shop  = ((brand.flags & FlagShopIcon) != 0) &&
                                  nlen == 12u && std::memcmp(tname, "RdtIcoShop^s", 12) == 0;
            const bool is_lhub  = ((brand.flags & FlagLhubIcon) != 0) &&
                                  nlen == 13u && std::memcmp(tname, "RdtIcoLR_00^s", 13) == 0;
            const bool is_splay = ((brand.flags & FlagSplayBrand) != 0) &&
                                  nlen == 22u && std::memcmp(tname, "RdtIcoHomeSplayFrame^s", 22) == 0;
            if (!is_shop && !is_lhub && !is_splay) {
                continue;
            }

            const uint16_t tile_mode = detail::ReadU16LE(brti + 0x12);
            const uint32_t mip_cnt   = detail::ReadU32LE(brti + 0x18);
            const uint32_t fmt       = detail::ReadU32LE(brti + 0x1C);
            const uint32_t w         = detail::ReadU32LE(brti + 0x24);
            const uint32_t h         = detail::ReadU32LE(brti + 0x28);
            const uint32_t bh_log2   = detail::ReadU32LE(brti + 0x34);
            const uint32_t img_size  = detail::ReadU32LE(brti + 0x50);
            const uint64_t mip_tbl   = detail::ReadU64LE(brti + 0x70);
            if (mip_tbl > bntx_len || bntx_len - mip_tbl < 8u) {
                continue;
            }
            const uint64_t mip0_off = detail::ReadU64LE(bntx + mip_tbl);

            if (is_shop) {
                if (w == 20u && h == 40u && fmt == 0x1d01u && mip_cnt == 1u &&
                    tile_mode == 0u && bh_log2 == 0u && img_size == ShopBc4Size &&
                    mip0_off <= bntx_len && bntx_len - mip0_off >= ShopBc4Size) {
                    std::memcpy(bntx + mip0_off, brand.shop_bc4, ShopBc4Size);
                    ++patched;
                }
            } else if (is_lhub) {
                if (w == 40u && h == 40u && (fmt == 0x1d01u || fmt == 0x1a01u) && mip_cnt == 1u &&
                    tile_mode == 0u && bh_log2 == 0u && img_size == LhubBc1Size &&
                    mip0_off <= bntx_len && bntx_len - mip0_off >= LhubBc1Size) {
                    uint8_t *brti_mut = bntx + brti_off;
                    detail::WriteU32LE(brti_mut + 0x1C, 0x1a01u);      // BC1_UNORM (full-color)
                    detail::WriteU32LE(brti_mut + 0x58, 0x05040302u);  // comp_sel = R,G,B,A
                    std::memcpy(bntx + mip0_off, brand.lhub_bc1, LhubBc1Size);
                    ++patched;
                }
            } else if (is_splay) {
                if (w == 20u && h == 32u && fmt == 0x1d01u && mip_cnt == 1u &&
                    tile_mode == 0u && bh_log2 == 0u && img_size == SplayBc4Size &&
                    mip0_off <= bntx_len && bntx_len - mip0_off >= SplayBc4Size) {
                    std::memcpy(bntx + mip0_off, brand.splay_bc4, SplayBc4Size);
                    ++patched;
                }
            }
        }

        // Transparent Chat uses the same HOME theme entry as eShop and Rewards.
        // Older opaque icons need the matching solid fill.
        const bool theme_chat = (brand.flags & FlagThemeChat) != 0;
        if ((brand.flags & FlagLhubColors) != 0 && lr_bflyt != nullptr && lr_len >= 0x20 &&
            std::memcmp(lr_bflyt, "FLYT", 4) == 0) {
            const uint16_t b_hdr = detail::ReadU16LE(lr_bflyt + 6);
            const uint16_t b_cnt = detail::ReadU16LE(lr_bflyt + 16);
            size_t pos = b_hdr;
            bool after_pict_base = false;
            for (uint16_t s = 0; s < b_cnt && pos + 8u <= lr_len; ++s) {
                const uint32_t ssz = detail::ReadU32LE(lr_bflyt + pos + 4);
                if (ssz < 8u || pos + ssz > lr_len) break;
                uint8_t *sec = lr_bflyt + pos;
                if (std::memcmp(sec, "mat1", 4) == 0 && ssz >= 12u) {
                    const uint16_t mcnt = detail::ReadU16LE(sec + 8);
                    for (uint16_t m = 0; m < mcnt && 12u + static_cast<size_t>(m) * 4u + 4u <= ssz; ++m) {
                        const uint32_t moff = detail::ReadU32LE(sec + 12u + static_cast<size_t>(m) * 4u);
                        if (moff + 44u > ssz) continue;
                        uint8_t *mat = sec + moff;
                        if (std::strncmp(reinterpret_cast<const char *>(mat), "P_PictBase", 28) == 0) {
                            if (!theme_chat) std::memcpy(mat + 40, brand.lhub_bg_rgba, 4);
                        } else if (std::strncmp(reinterpret_cast<const char *>(mat), "P_Effect", 28) == 0) {
                            std::memcpy(mat + 40, brand.lhub_fx_rgba, 4);
                        }
                    }
                } else if (std::memcmp(sec, "pic1", 4) == 0 && ssz >= 8u + 0x2Cu) {
                    const char *pname = reinterpret_cast<const char *>(sec + 12);
                    after_pict_base = (std::strncmp(pname, "P_PictBase", 24) == 0);
                    // Keep P_LR_00/P_LR_01 at stock ty=+4.0 so it cancels parent N_Pict_00 ty=-4.0.
                } else if (std::memcmp(sec, "usd1", 4) == 0 && after_pict_base && ssz >= 12u) {
                    const uint16_t ucnt = detail::ReadU16LE(sec + 8);
                    for (uint16_t u = 0; u < ucnt && 12u + static_cast<size_t>(u) * 12u + 12u <= ssz; ++u) {
                        const size_t eoff = 12u + static_cast<size_t>(u) * 12u;
                        const int32_t nrel = static_cast<int32_t>(detail::ReadU32LE(sec + eoff));
                        if (nrel <= 0) continue;
                        const size_t noff = eoff + static_cast<size_t>(nrel);
                        if (noff >= ssz) continue;
                        const void *nul = std::memchr(sec + noff, 0, ssz - noff);
                        if (nul == nullptr) continue;
                        const char *uname = reinterpret_cast<const char *>(sec + noff);
                        if (theme_chat) {
                            if (std::strcmp(uname, "C_W") != 0) continue;
                            const size_t rel = detail::ReadU32LE(sec + eoff + 4);
                            if (detail::ReadU32LE(sec + eoff + 8) != 0x00010004u ||
                                eoff + rel < 12u + 12u * ucnt || eoff + rel + 16u > ssz) continue;
                            uint8_t *color = sec + eoff + rel;
                            if (detail::ReadU32LE(color) == 32) detail::WriteU32LE(color, 31);
                            continue;
                        }
                        if (std::strcmp(uname, "C_W") == 0 || std::strcmp(uname, "C_Id") == 0 || std::strcmp(uname, "C_TI") == 0) {
                            sec[noff] = static_cast<uint8_t>('X');
                        }
                    }
                    after_pict_base = false;
                } else if (std::memcmp(sec, "pan1", 4) == 0) {
                    after_pict_base = false;
                }
                pos += ssz;
            }
        }

        // Recolor RdtBtnShop (P_Pict bag icon & P_Effect ripple) to OpenPak cyan (lhub_fx_rgba),
        // detaching their ColorTable C_W/C_Id/C_TI entries while leaving P_PictBase theme-aware.
        if ((brand.flags & FlagShopIcon) != 0 && (brand.flags & FlagLhubColors) != 0 &&
            shop_bflyt != nullptr && shop_len >= 0x20 && std::memcmp(shop_bflyt, "FLYT", 4) == 0) {
            const uint16_t b_hdr = detail::ReadU16LE(shop_bflyt + 6);
            const uint16_t b_cnt = detail::ReadU16LE(shop_bflyt + 16);
            size_t pos = b_hdr;
            bool detach_usd1 = false;
            for (uint16_t s = 0; s < b_cnt && pos + 8u <= shop_len; ++s) {
                const uint32_t ssz = detail::ReadU32LE(shop_bflyt + pos + 4);
                if (ssz < 8u || pos + ssz > shop_len) break;
                uint8_t *sec = shop_bflyt + pos;
                if (std::memcmp(sec, "mat1", 4) == 0 && ssz >= 12u) {
                    const uint16_t mcnt = detail::ReadU16LE(sec + 8);
                    for (uint16_t m = 0; m < mcnt && 12u + static_cast<size_t>(m) * 4u + 4u <= ssz; ++m) {
                        const uint32_t moff = detail::ReadU32LE(sec + 12u + static_cast<size_t>(m) * 4u);
                        if (moff + 44u > ssz) continue;
                        uint8_t *mat = sec + moff;
                        if (std::strncmp(reinterpret_cast<const char *>(mat), "P_Pict", 28) == 0 ||
                            std::strncmp(reinterpret_cast<const char *>(mat), "P_Effect", 28) == 0) {
                            std::memcpy(mat + 40, brand.lhub_fx_rgba, 4);
                        }
                    }
                } else if (std::memcmp(sec, "pic1", 4) == 0 && ssz >= 8u + 0x2Cu) {
                    const char *pname = reinterpret_cast<const char *>(sec + 12);
                    detach_usd1 = (std::strncmp(pname, "P_Pict", 24) == 0 ||
                                   std::strncmp(pname, "P_Effect", 24) == 0);
                } else if (std::memcmp(sec, "usd1", 4) == 0 && detach_usd1 && ssz >= 12u) {
                    const uint16_t ucnt = detail::ReadU16LE(sec + 8);
                    for (uint16_t u = 0; u < ucnt && 12u + static_cast<size_t>(u) * 12u + 12u <= ssz; ++u) {
                        const size_t eoff = 12u + static_cast<size_t>(u) * 12u;
                        const int32_t nrel = static_cast<int32_t>(detail::ReadU32LE(sec + eoff));
                        if (nrel <= 0) continue;
                        const size_t noff = eoff + static_cast<size_t>(nrel);
                        if (noff >= ssz) continue;
                        const void *nul = std::memchr(sec + noff, 0, ssz - noff);
                        if (nul == nullptr) continue;
                        const char *uname = reinterpret_cast<const char *>(sec + noff);
                        if (std::strcmp(uname, "C_W") == 0 || std::strcmp(uname, "C_Id") == 0 || std::strcmp(uname, "C_TI") == 0) {
                            sec[noff] = static_cast<uint8_t>('X');
                        }
                    }
                    detach_usd1 = false;
                } else if (std::memcmp(sec, "pan1", 4) == 0) {
                    detach_usd1 = false;
                }
                pos += ssz;
            }
        }

        // Recolor RdtBtnSplay (P_Pict_00 star icon & P_Effect ripple) to OpenPak Rewards Gold
        // (splay_fg_rgba), detach their ColorTable C_W/C_Id/C_TI entries, and hide the 3 GameShare
        // wave sprites (P_Pict_01, P_Pict_02, P_Pict_03) while leaving P_PictBase theme-aware.
        if ((brand.flags & FlagSplayBrand) != 0 &&
            splay_bflyt != nullptr && splay_len >= 0x20 && std::memcmp(splay_bflyt, "FLYT", 4) == 0) {
            const uint16_t b_hdr = detail::ReadU16LE(splay_bflyt + 6);
            const uint16_t b_cnt = detail::ReadU16LE(splay_bflyt + 16);
            size_t pos = b_hdr;
            bool detach_usd1 = false;
            for (uint16_t s = 0; s < b_cnt && pos + 8u <= splay_len; ++s) {
                const uint32_t ssz = detail::ReadU32LE(splay_bflyt + pos + 4);
                if (ssz < 8u || pos + ssz > splay_len) break;
                uint8_t *sec = splay_bflyt + pos;
                if (std::memcmp(sec, "mat1", 4) == 0 && ssz >= 12u) {
                    const uint16_t mcnt = detail::ReadU16LE(sec + 8);
                    for (uint16_t m = 0; m < mcnt && 12u + static_cast<size_t>(m) * 4u + 4u <= ssz; ++m) {
                        const uint32_t moff = detail::ReadU32LE(sec + 12u + static_cast<size_t>(m) * 4u);
                        if (moff + 44u > ssz) continue;
                        uint8_t *mat = sec + moff;
                        if (std::strncmp(reinterpret_cast<const char *>(mat), "P_Pict_00", 28) == 0 ||
                            std::strncmp(reinterpret_cast<const char *>(mat), "P_Effect", 28) == 0) {
                            std::memcpy(mat + 40, brand.splay_fg_rgba, 4);
                        }
                    }
                } else if (std::memcmp(sec, "pic1", 4) == 0 && ssz >= 84u) {
                    const char *pname = reinterpret_cast<const char *>(sec + 12);
                    detach_usd1 = (std::strncmp(pname, "P_Pict_00", 24) == 0 ||
                                   std::strncmp(pname, "P_Effect", 24) == 0);
                    if (std::strncmp(pname, "P_Pict_01", 24) == 0 ||
                        std::strncmp(pname, "P_Pict_02", 24) == 0 ||
                        std::strncmp(pname, "P_Pict_03", 24) == 0) {
                        sec[8] &= static_cast<uint8_t>(~0x01u);
                        detail::WriteF32LE(sec + 76, 0.0f);
                        detail::WriteF32LE(sec + 80, 0.0f);
                    }
                } else if (std::memcmp(sec, "usd1", 4) == 0 && detach_usd1 && ssz >= 12u) {
                    const uint16_t ucnt = detail::ReadU16LE(sec + 8);
                    for (uint16_t u = 0; u < ucnt && 12u + static_cast<size_t>(u) * 12u + 12u <= ssz; ++u) {
                        const size_t eoff = 12u + static_cast<size_t>(u) * 12u;
                        const int32_t nrel = static_cast<int32_t>(detail::ReadU32LE(sec + eoff));
                        if (nrel <= 0) continue;
                        const size_t noff = eoff + static_cast<size_t>(nrel);
                        if (noff >= ssz) continue;
                        const void *nul = std::memchr(sec + noff, 0, ssz - noff);
                        if (nul == nullptr) continue;
                        const char *uname = reinterpret_cast<const char *>(sec + noff);
                        if (std::strcmp(uname, "C_W") == 0 || std::strcmp(uname, "C_Id") == 0 || std::strcmp(uname, "C_TI") == 0) {
                            sec[noff] = static_cast<uint8_t>('X');
                        }
                    }
                    detach_usd1 = false;
                } else if (std::memcmp(sec, "pan1", 4) == 0) {
                    detach_usd1 = false;
                }
                pos += ssz;
            }
        }
        return patched > 0;
    }

    // Patch uncompressed 0100000000000803/romfs/lyt/Lion.arc SARC in place (eShop loading screen).
    inline bool PatchLionArcInPlace(uint8_t *sarc, size_t sarc_size, const BrandPayload &brand) {
        if ((brand.flags & FlagLionLogos) == 0) {
            return false;
        }
        if (sarc == nullptr || sarc_size < 0x20 || std::memcmp(sarc, "SARC", 4) != 0) {
            return false;
        }
        const uint16_t hdr_size = detail::ReadU16LE(sarc + 4);
        const uint16_t bom      = detail::ReadU16LE(sarc + 6);
        const uint32_t data_off = detail::ReadU32LE(sarc + 12);
        if (bom != 0xFEFFu || hdr_size < 0x14 || data_off > sarc_size) {
            return false;
        }
        if (hdr_size + 12u > sarc_size || std::memcmp(sarc + hdr_size, "SFAT", 4) != 0) {
            return false;
        }
        const uint16_t sfat_hdr_size = detail::ReadU16LE(sarc + hdr_size + 4);
        const uint16_t node_count    = detail::ReadU16LE(sarc + hdr_size + 6);
        const size_t nodes_off       = static_cast<size_t>(hdr_size) + sfat_hdr_size;
        const size_t sfnt_off        = nodes_off + static_cast<size_t>(node_count) * 16u;
        if (sfat_hdr_size < 12u || sfnt_off + 8u > sarc_size || std::memcmp(sarc + sfnt_off, "SFNT", 4) != 0) {
            return false;
        }
        const uint16_t sfnt_hdr_size = detail::ReadU16LE(sarc + sfnt_off + 4);
        const size_t names_base      = sfnt_off + sfnt_hdr_size;
        if (sfnt_hdr_size < 8u || names_base > data_off) {
            return false;
        }

        uint8_t *bntx = nullptr; size_t bntx_len = 0;
        uint8_t *home_bflyt = nullptr; size_t home_len = 0;
        for (uint16_t i = 0; i < node_count; ++i) {
            const uint8_t *node   = sarc + nodes_off + static_cast<size_t>(i) * 16u;
            const uint32_t attrs  = detail::ReadU32LE(node + 4);
            const uint32_t nstart = detail::ReadU32LE(node + 8);
            const uint32_t nend   = detail::ReadU32LE(node + 12);
            if ((attrs & 0x01000000u) == 0) continue;
            const size_t name_off = names_base + static_cast<size_t>(attrs & 0x00FFFFFFu) * 4u;
            if (name_off >= data_off) continue;
            if (std::memchr(sarc + name_off, 0, data_off - name_off) == nullptr) continue;
            if (nend < nstart || static_cast<size_t>(data_off) + nend > sarc_size) continue;
            const char *fname = reinterpret_cast<const char *>(sarc + name_off);
            if (std::strcmp(fname, "timg/__Combined.bntx") == 0) {
                bntx = sarc + data_off + nstart; bntx_len = static_cast<size_t>(nend - nstart);
            } else if (std::strcmp(fname, "blyt/LionStartHome.bflyt") == 0) {
                home_bflyt = sarc + data_off + nstart; home_len = static_cast<size_t>(nend - nstart);
            }
        }
        if (bntx == nullptr || bntx_len < 0x40 || std::memcmp(bntx, "BNTX\0\0\0\0", 8) != 0 ||
            std::memcmp(bntx + 0x20, "NX  ", 4) != 0) {
            return false;
        }
        const uint32_t tex_count = detail::ReadU32LE(bntx + 0x24);
        const uint64_t info_ptrs_off = detail::ReadU64LE(bntx + 0x28);
        if (tex_count == 0 || tex_count > 1024u || info_ptrs_off > bntx_len ||
            static_cast<uint64_t>(tex_count) * 8u > bntx_len - info_ptrs_off) {
            return false;
        }

        int patched = 0;
        for (uint32_t i = 0; i < tex_count; ++i) {
            const uint64_t brti_off = detail::ReadU64LE(bntx + info_ptrs_off + static_cast<size_t>(i) * 8u);
            if (brti_off > bntx_len || bntx_len - brti_off < 0x78u) continue;
            const uint8_t *brti = bntx + brti_off;
            if (std::memcmp(brti, "BRTI", 4) != 0) continue;
            const uint64_t name_ptr = detail::ReadU64LE(brti + 0x60);
            if (name_ptr > bntx_len || bntx_len - name_ptr < 2u) continue;
            const uint16_t nlen = detail::ReadU16LE(bntx + name_ptr);
            if (nlen == 0 || static_cast<uint64_t>(nlen) > bntx_len - name_ptr - 2u) continue;
            const char *tname = reinterpret_cast<const char *>(bntx + name_ptr + 2u);

            const uint16_t tile_mode = detail::ReadU16LE(brti + 0x12);
            const uint32_t mip_cnt   = detail::ReadU32LE(brti + 0x18);
            const uint32_t fmt       = detail::ReadU32LE(brti + 0x1C);
            const uint32_t w         = detail::ReadU32LE(brti + 0x24);
            const uint32_t h         = detail::ReadU32LE(brti + 0x28);
            const uint32_t bh_log2   = detail::ReadU32LE(brti + 0x34);
            const uint32_t img_size  = detail::ReadU32LE(brti + 0x50);
            const uint64_t mip_tbl   = detail::ReadU64LE(brti + 0x70);
            if (mip_tbl > bntx_len || bntx_len - mip_tbl < 8u) continue;
            const uint64_t mip0_off = detail::ReadU64LE(bntx + mip_tbl);

            if (nlen == 20u && std::memcmp(tname, "LionStartHome_Logo^o", 20) == 0 &&
                w == 325u && h == 53u && fmt == 0x1a01u && mip_cnt == 1u &&
                tile_mode == 0u && bh_log2 == 1u && img_size == LionHomeBc1Size &&
                mip0_off <= bntx_len && bntx_len - mip0_off >= LionHomeBc1Size) {
                std::memcpy(bntx + mip0_off, brand.lion_home_bc1, LionHomeBc1Size);
                ++patched;
            } else if (nlen == 16u && std::memcmp(tname, "LionStart_Logo^o", 16) == 0 &&
                       w == 450u && h == 90u && fmt == 0x1a01u && mip_cnt == 1u &&
                       tile_mode == 0u && bh_log2 == 2u && img_size == LionFullBc1Size &&
                       mip0_off <= bntx_len && bntx_len - mip0_off >= LionFullBc1Size) {
                std::memcpy(bntx + mip0_off, brand.lion_full_bc1, LionFullBc1Size);
                ++patched;
            }
        }

        if (home_bflyt != nullptr && home_len >= 0x20 && std::memcmp(home_bflyt, "FLYT", 4) == 0) {
            const uint16_t b_hdr = detail::ReadU16LE(home_bflyt + 6);
            const uint16_t b_cnt = detail::ReadU16LE(home_bflyt + 16);
            size_t pos = b_hdr;
            for (uint16_t s = 0; s < b_cnt && pos + 8u <= home_len; ++s) {
                const uint32_t ssz = detail::ReadU32LE(home_bflyt + pos + 4);
                if (ssz < 8u || pos + ssz > home_len) break;
                uint8_t *sec = home_bflyt + pos;
                if (std::memcmp(sec, "mat1", 4) == 0 && ssz >= 12u) {
                    const uint16_t mcnt = detail::ReadU16LE(sec + 8);
                    for (uint16_t m = 0; m < mcnt && 12u + static_cast<size_t>(m) * 4u + 4u <= ssz; ++m) {
                        const uint32_t moff = detail::ReadU32LE(sec + 12u + static_cast<size_t>(m) * 4u);
                        if (moff + 44u > ssz) continue;
                        if (std::strncmp(reinterpret_cast<const char *>(sec + moff), "P_SideMenuLogo", 28) == 0) {
                            std::memcpy(sec + moff + 40, brand.lion_bg_rgba, 4);
                        }
                    }
                }
                pos += ssz;
            }
        }
        return patched > 0;
    }

    inline bool PatchResidentMenuSzs(const uint8_t *szs, size_t szs_size,
                                     const BrandPayload &brand,
                                     uint8_t **out_buf, size_t *out_size,
                                     const Allocator &alloc) {
        uint8_t *sarc = nullptr;
        size_t sarc_size = 0;
        if (!Yaz0Decompress(szs, szs_size, &sarc, &sarc_size, alloc)) {
            return false;
        }
        const bool ok = PatchResidentMenuSarcInPlace(sarc, sarc_size, brand);
        if (!ok) {
            alloc.free_temp(sarc, sarc_size);
            return false;
        }
        const bool comp_ok = Yaz0CompressFast(sarc, sarc_size, out_buf, out_size, alloc);
        alloc.free_temp(sarc, sarc_size);
        return comp_ok;
    }

    // Patch decompressed 010000000000100C/romfs/lyt/OverlayNotification.szs SARC in place
    // (replaces OvlIcoVoicechatSmpB_64^t 64x64 BC5_UNORM with full-color BC3_UNORM OpenPak chat badge).
    inline bool PatchOverlayNotificationSarcInPlace(uint8_t *sarc, size_t sarc_size, const BrandPayload &brand) {
        if ((brand.flags & FlagOverlayMsg) == 0) {
            return false;
        }
        if (sarc == nullptr || sarc_size < 0x30 || std::memcmp(sarc, "SARC", 4) != 0) {
            return false;
        }
        const uint16_t hdr_len  = detail::ReadU16LE(sarc + 4);
        const uint16_t bom      = detail::ReadU16LE(sarc + 6);
        const uint32_t data_off = detail::ReadU32LE(sarc + 12);
        if (bom != 0xFEFFu || hdr_len < 20u || data_off >= sarc_size) {
            return false;
        }
        const size_t sfat_off = hdr_len;
        if (sfat_off + 12u > data_off || std::memcmp(sarc + sfat_off, "SFAT", 4) != 0) {
            return false;
        }
        const uint16_t node_count = detail::ReadU16LE(sarc + sfat_off + 6);
        const size_t   nodes_off  = sfat_off + 12u;
        const size_t   sfnt_off   = nodes_off + static_cast<size_t>(node_count) * 16u;
        if (sfnt_off + 8u > data_off || std::memcmp(sarc + sfnt_off, "SFNT", 4) != 0) {
            return false;
        }
        const size_t names_base = sfnt_off + 8u;

        uint8_t *bntx      = nullptr;
        size_t   bntx_len  = 0;
        uint8_t *vc_bflyt  = nullptr;
        size_t   vc_len    = 0;
        for (uint16_t i = 0; i < node_count; ++i) {
            const uint8_t *node   = sarc + nodes_off + static_cast<size_t>(i) * 16u;
            const uint32_t attrs  = detail::ReadU32LE(node + 4);
            const uint32_t nstart = detail::ReadU32LE(node + 8);
            const uint32_t nend   = detail::ReadU32LE(node + 12);
            if ((attrs & 0x01000000u) == 0) continue;
            const size_t name_off = names_base + static_cast<size_t>(attrs & 0x00FFFFFFu) * 4u;
            if (name_off >= data_off || std::memchr(sarc + name_off, 0, data_off - name_off) == nullptr) continue;
            if (nend < nstart || static_cast<size_t>(data_off) + nend > sarc_size) continue;
            const char *ename = reinterpret_cast<const char *>(sarc + name_off);
            if (std::strcmp(ename, "timg/__Combined.bntx") == 0) {
                bntx     = sarc + data_off + nstart;
                bntx_len = static_cast<size_t>(nend - nstart);
            } else if (std::strcmp(ename, "blyt/OvnVoicechat.bflyt") == 0) {
                vc_bflyt = sarc + data_off + nstart;
                vc_len   = static_cast<size_t>(nend - nstart);
            }
        }
        if (bntx == nullptr || bntx_len < 0x40 || std::memcmp(bntx, "BNTX\0\0\0\0", 8) != 0 ||
            std::memcmp(bntx + 0x20, "NX  ", 4) != 0) {
            return false;
        }
        const uint32_t tex_count     = detail::ReadU32LE(bntx + 0x24);
        const uint64_t info_ptrs_off = detail::ReadU64LE(bntx + 0x28);
        if (tex_count == 0 || tex_count > 4096u || info_ptrs_off > bntx_len ||
            static_cast<uint64_t>(tex_count) * 8u > bntx_len - info_ptrs_off) {
            return false;
        }
        constexpr const char kTarget[] = "OvlIcoVoicechatSmpB_64^t";
        constexpr size_t kTargetLen = sizeof(kTarget) - 1;
        bool tex_patched = false;
        for (uint32_t i = 0; i < tex_count; ++i) {
            const uint64_t brti_off = detail::ReadU64LE(bntx + info_ptrs_off + static_cast<size_t>(i) * 8u);
            if (brti_off > bntx_len || bntx_len - brti_off < 0x78u) continue;
            uint8_t *brti = bntx + brti_off;
            if (std::memcmp(brti, "BRTI", 4) != 0) continue;
            const uint64_t name_ptr = detail::ReadU64LE(brti + 0x60);
            if (name_ptr > bntx_len || bntx_len - name_ptr < 2u) continue;
            const uint16_t nlen = detail::ReadU16LE(bntx + name_ptr);
            if (nlen != kTargetLen || static_cast<uint64_t>(nlen) > bntx_len - name_ptr - 2u) continue;
            if (std::memcmp(bntx + name_ptr + 2u, kTarget, kTargetLen) != 0) continue;

            const uint16_t tile_mode = detail::ReadU16LE(brti + 0x12);
            const uint32_t mip_cnt   = detail::ReadU32LE(brti + 0x18);
            const uint32_t fmt       = detail::ReadU32LE(brti + 0x1C);
            const uint32_t w         = detail::ReadU32LE(brti + 0x24);
            const uint32_t h         = detail::ReadU32LE(brti + 0x28);
            const uint32_t bh_log2   = detail::ReadU32LE(brti + 0x34);
            const uint32_t img_size  = detail::ReadU32LE(brti + 0x50);
            const uint64_t mip_tbl   = detail::ReadU64LE(brti + 0x70);
            if (mip_tbl > bntx_len || bntx_len - mip_tbl < 8u) return false;
            const uint64_t mip0_off = detail::ReadU64LE(bntx + mip_tbl);
            if (w == 64u && h == 64u && (fmt == 0x1e01u || fmt == 0x1c01u) && mip_cnt == 1u &&
                tile_mode == 0u && bh_log2 == 1u && img_size == OverlayBadgeBc3Size &&
                mip0_off <= bntx_len && bntx_len - mip0_off >= OverlayBadgeBc3Size) {
                detail::WriteU32LE(brti + 0x1C, 0x1c01u);      // BC3_UNORM (full-color RGBA)
                detail::WriteU32LE(brti + 0x58, 0x05040302u);  // comp_sel = R,G,B,A
                std::memcpy(bntx + mip0_off, brand.overlay_badge_bc3, OverlayBadgeBc3Size);
                tex_patched = true;
                break;
            }
            return false;
        }
        if (!tex_patched) {
            return false;
        }

        // Rearrange OvnVoicechat.bflyt to match Option 2 (Big 60x60 stock avatar + OpenPak teal HOME cap):
        //   - Swap txl1 OvlIcoUserBase_34^t and OvlIcoUserMask_28^s -> OvlIcoUserBase_60^s (exact 19-byte
        //     in-place swap) so the 60x60 avatar ring and circular mask match stock OvnFriend.bflyt sharply
        //   - Big user avatar on the left (N_Avatar at (-162,0), P_PictBaseMin 60x60, P_DummyAvatar 54x54)
        //   - Official-invite-sized 58x87 right-side OpenPak teal HOME cap (P_Phone at (+181,0), 58x87)
        //   - Hide N_Voice animated audio-wave dots and static T_02
        //   - Expand T_01 to a 2-line box (-118,0, 256x64, 19x28.5 font, line_sp=-1.0) for "<Username>\n<preview>"
        if (vc_bflyt != nullptr && vc_len >= 0x20 && std::memcmp(vc_bflyt, "FLYT", 4) == 0) {
            const uint16_t b_hdr = detail::ReadU16LE(vc_bflyt + 6);
            const uint16_t b_cnt = detail::ReadU16LE(vc_bflyt + 16);
            size_t pos = b_hdr;
            for (uint16_t s = 0; s < b_cnt && pos + 8u <= vc_len; ++s) {
                const uint32_t ssz = detail::ReadU32LE(vc_bflyt + pos + 4);
                if (ssz < 8u || pos + ssz > vc_len) break;
                uint8_t *sec = vc_bflyt + pos;
                if (std::memcmp(sec, "txl1", 4) == 0 && ssz >= 16u) {
                    constexpr const char kSmallBase[] = "OvlIcoUserBase_34^t";
                    constexpr const char kSmallMask[] = "OvlIcoUserMask_28^s";
                    constexpr const char kBigBase[]   = "OvlIcoUserBase_60^s";
                    constexpr size_t kTexLen = 19u;
                    for (size_t k = 12u; k + kTexLen + 1u <= ssz; ++k) {
                        if (sec[k + kTexLen] == '\0' &&
                            (std::memcmp(sec + k, kSmallBase, kTexLen) == 0 ||
                             std::memcmp(sec + k, kSmallMask, kTexLen) == 0)) {
                            std::memcpy(sec + k, kBigBase, kTexLen);
                        }
                    }
                    pos += ssz;
                    continue;
                }
                const bool is_pan = (std::memcmp(sec, "pan1", 4) == 0);
                const bool is_pic = (std::memcmp(sec, "pic1", 4) == 0);
                const bool is_txt = (std::memcmp(sec, "txt1", 4) == 0);
                if ((is_pan || is_pic || is_txt) && ssz >= 84u) {
                    const char *pname = reinterpret_cast<const char *>(sec + 12);
                    if (is_pan && std::strncmp(pname, "N_Avatar", 24) == 0) {
                        detail::WriteF32LE(sec + 44, -162.0f);
                        detail::WriteF32LE(sec + 48, 0.0f);
                    } else if (is_pic && std::strncmp(pname, "P_PictBaseMin", 24) == 0) {
                        detail::WriteF32LE(sec + 76, 60.0f);
                        detail::WriteF32LE(sec + 80, 60.0f);
                    } else if (is_pic && std::strncmp(pname, "P_DummyAvatar", 24) == 0) {
                        detail::WriteF32LE(sec + 76, 54.0f);
                        detail::WriteF32LE(sec + 80, 54.0f);
                    } else if (is_pic && std::strncmp(pname, "P_Phone", 24) == 0) {
                        detail::WriteF32LE(sec + 44, 181.0f);
                        detail::WriteF32LE(sec + 48, 0.0f);
                        detail::WriteF32LE(sec + 76, 58.0f);
                        detail::WriteF32LE(sec + 80, 87.0f);
                    } else if (is_pan && std::strncmp(pname, "N_Voice", 24) == 0) {
                        sec[8] &= static_cast<uint8_t>(~0x01u);
                        detail::WriteF32LE(sec + 68, 0.0f);
                        detail::WriteF32LE(sec + 72, 0.0f);
                    } else if (is_txt && std::strncmp(pname, "T_01", 24) == 0 && ssz >= 128u) {
                        detail::WriteF32LE(sec + 44, -118.0f);
                        detail::WriteF32LE(sec + 48, 0.0f);
                        detail::WriteF32LE(sec + 76, 256.0f);
                        detail::WriteF32LE(sec + 80, 64.0f);
                        detail::WriteF32LE(sec + 112, 19.0f);
                        detail::WriteF32LE(sec + 116, 28.5f);
                        detail::WriteF32LE(sec + 124, -1.0f);
                    } else if (is_txt && std::strncmp(pname, "T_02", 24) == 0) {
                        sec[8] &= static_cast<uint8_t>(~0x01u);
                        detail::WriteF32LE(sec + 76, 0.0f);
                        detail::WriteF32LE(sec + 80, 0.0f);
                    }
                }
                pos += ssz;
            }
        }
        return true;
    }

    inline bool PatchOverlayNotificationSzs(const uint8_t *szs, size_t szs_size,
                                            const BrandPayload &brand,
                                            uint8_t **out_buf, size_t *out_size,
                                            const Allocator &alloc) {
        uint8_t *sarc = nullptr;
        size_t sarc_size = 0;
        if (!Yaz0Decompress(szs, szs_size, &sarc, &sarc_size, alloc)) {
            return false;
        }
        const bool ok = PatchOverlayNotificationSarcInPlace(sarc, sarc_size, brand);
        if (!ok) {
            alloc.free_temp(sarc, sarc_size);
            return false;
        }
        const bool comp_ok = Yaz0CompressFast(sarc, sarc_size, out_buf, out_size, alloc);
        alloc.free_temp(sarc, sarc_size);
        return comp_ok;
    }

    struct MsbtReplacement {
        const char *key;
        size_t      key_len;
        const char *val;
    };

    inline bool PatchMsbtMultiBuffer(const uint8_t *msbt, size_t msbt_size,
                                     const MsbtReplacement *reps, size_t rep_count,
                                     uint8_t **out_msbt, size_t *out_size,
                                     const Allocator &alloc) {
        constexpr size_t MaxReps = 4u;
        if (msbt == nullptr || msbt_size < 0x20 || std::memcmp(msbt, "MsgStdBn", 8) != 0 ||
            reps == nullptr || rep_count == 0 || rep_count > MaxReps) {
            return false;
        }
        const uint16_t bom      = detail::ReadU16LE(msbt + 8);
        const uint8_t  encoding = msbt[12];
        const uint16_t sec_cnt  = detail::ReadU16LE(msbt + 14);
        if (bom != 0xFEFFu || encoding != 1u || sec_cnt == 0 || sec_cnt > 16u) {
            return false;
        }

        uint8_t u16_bufs[MaxReps][LabelMaxBytes * 2];
        size_t  u16_lens[MaxReps] = {};
        int32_t str_idxs[MaxReps] = { -1, -1, -1, -1 };
        bool    any_active = false;
        for (size_t r = 0; r < rep_count; ++r) {
            if (reps[r].key != nullptr && reps[r].key_len > 0 &&
                reps[r].val != nullptr && reps[r].val[0] != '\0') {
                u16_lens[r] = detail::Utf8ToUtf16LE(reps[r].val, u16_bufs[r], sizeof(u16_bufs[r]));
                if (u16_lens[r] > 0) any_active = true;
            }
        }
        if (!any_active) {
            return false;
        }

        size_t  txt2_sec_off = 0;
        bool    has_txt2 = false;

        // Pass 1: validate all sections, find label indices in LBL1 and locate TXT2.
        size_t pos = 0x20;
        for (uint16_t s = 0; s < sec_cnt; ++s) {
            if (pos + 16u > msbt_size) {
                return false;
            }
            const uint32_t sec_sz = detail::ReadU32LE(msbt + pos + 4);
            const size_t   aligned = detail::AlignUp16(sec_sz);
            if (pos + 16u + aligned > msbt_size) {
                return false;
            }
            const uint8_t *body = msbt + pos + 16u;
            if (std::memcmp(msbt + pos, "LBL1", 4) == 0 && sec_sz >= 4u) {
                const uint32_t groups = detail::ReadU32LE(body);
                if (static_cast<size_t>(groups) * 8u + 4u > sec_sz) {
                    return false;
                }
                for (uint32_t g = 0; g < groups; ++g) {
                    const uint32_t cnt = detail::ReadU32LE(body + 4u + static_cast<size_t>(g) * 8u);
                    size_t p = detail::ReadU32LE(body + 8u + static_cast<size_t>(g) * 8u);
                    for (uint32_t k = 0; k < cnt; ++k) {
                        if (p >= sec_sz) return false;
                        const uint8_t slen = body[p++];
                        if (p + slen + 4u > sec_sz) return false;
                        const char *lbl = reinterpret_cast<const char *>(body + p);
                        p += slen;
                        const uint32_t idx = detail::ReadU32LE(body + p);
                        p += 4u;
                        for (size_t r = 0; r < rep_count; ++r) {
                            if (u16_lens[r] > 0 && slen == reps[r].key_len &&
                                std::memcmp(lbl, reps[r].key, reps[r].key_len) == 0) {
                                str_idxs[r] = static_cast<int32_t>(idx);
                            }
                        }
                    }
                }
            } else if (std::memcmp(msbt + pos, "TXT2", 4) == 0) {
                txt2_sec_off = pos;
                has_txt2 = true;
            }
            pos += 16u + aligned;
        }
        bool any_found = false;
        for (size_t r = 0; r < rep_count; ++r) {
            if (str_idxs[r] >= 0) any_found = true;
        }
        if (!has_txt2 || !any_found) {
            return false;
        }

        // Validate TXT2 offsets are strictly ordered within TXT2.
        const uint32_t old_txt2_sz = detail::ReadU32LE(msbt + txt2_sec_off + 4);
        const uint8_t *old_txt2    = msbt + txt2_sec_off + 16u;
        if (old_txt2_sz < 4u) {
            return false;
        }
        const uint32_t str_cnt = detail::ReadU32LE(old_txt2);
        const size_t   hdr_tbl_bytes = 4u + static_cast<size_t>(str_cnt) * 4u;
        if (str_cnt == 0 || hdr_tbl_bytes > old_txt2_sz) {
            return false;
        }
        for (size_t r = 0; r < rep_count; ++r) {
            if (str_idxs[r] >= 0 && static_cast<uint32_t>(str_idxs[r]) >= str_cnt) {
                return false;
            }
        }

        auto match_rep = [&](uint32_t idx) -> int {
            for (size_t r = 0; r < rep_count; ++r) {
                if (str_idxs[r] == static_cast<int32_t>(idx)) return static_cast<int>(r);
            }
            return -1;
        };

        size_t new_txt2_sz = hdr_tbl_bytes;
        uint32_t prev_off = 0;
        for (uint32_t i = 0; i < str_cnt; ++i) {
            const uint32_t cur_off  = detail::ReadU32LE(old_txt2 + 4u + static_cast<size_t>(i) * 4u);
            const uint32_t next_off = (i + 1u < str_cnt)
                                    ? detail::ReadU32LE(old_txt2 + 4u + static_cast<size_t>(i + 1u) * 4u)
                                    : old_txt2_sz;
            if (cur_off < hdr_tbl_bytes || cur_off > next_off || next_off > old_txt2_sz) {
                return false;
            }
            if (i > 0 && cur_off < prev_off) {
                return false;
            }
            prev_off = cur_off;

            const int mr = match_rep(i);
            if (mr >= 0) {
                new_txt2_sz += u16_lens[mr];
            } else {
                new_txt2_sz += static_cast<size_t>(next_off - cur_off);
            }
        }

        const size_t old_txt2_aligned = detail::AlignUp16(old_txt2_sz);
        const size_t new_txt2_aligned = detail::AlignUp16(new_txt2_sz);
        const size_t total_out = pos - old_txt2_aligned + new_txt2_aligned;
        if (total_out > MaxUncompBytes) {
            return false;
        }

        auto *dst = static_cast<uint8_t *>(alloc.alloc_temp(total_out));
        if (dst == nullptr) {
            return false;
        }

        // Copy MSBT header and update file_size at offset 0x12.
        std::memcpy(dst, msbt, 0x20);
        detail::WriteU32LE(dst + 18, static_cast<uint32_t>(total_out));

        size_t rpos = 0x20;
        size_t wpos = 0x20;
        for (uint16_t s = 0; s < sec_cnt; ++s) {
            const uint32_t sec_sz  = detail::ReadU32LE(msbt + rpos + 4);
            const size_t   aligned = detail::AlignUp16(sec_sz);
            if (rpos == txt2_sec_off) {
                std::memcpy(dst + wpos, "TXT2", 4);
                detail::WriteU32LE(dst + wpos + 4, static_cast<uint32_t>(new_txt2_sz));
                std::memset(dst + wpos + 8, 0, 8);
                uint8_t *nt = dst + wpos + 16u;
                detail::WriteU32LE(nt, str_cnt);
                size_t cur_w = hdr_tbl_bytes;
                for (uint32_t i = 0; i < str_cnt; ++i) {
                    const uint32_t cur_off  = detail::ReadU32LE(old_txt2 + 4u + static_cast<size_t>(i) * 4u);
                    const uint32_t next_off = (i + 1u < str_cnt)
                                            ? detail::ReadU32LE(old_txt2 + 4u + static_cast<size_t>(i + 1u) * 4u)
                                            : old_txt2_sz;
                    detail::WriteU32LE(nt + 4u + static_cast<size_t>(i) * 4u, static_cast<uint32_t>(cur_w));
                    const int mr = match_rep(i);
                    if (mr >= 0) {
                        std::memcpy(nt + cur_w, u16_bufs[mr], u16_lens[mr]);
                        cur_w += u16_lens[mr];
                    } else {
                        const size_t slen = static_cast<size_t>(next_off - cur_off);
                        std::memcpy(nt + cur_w, old_txt2 + cur_off, slen);
                        cur_w += slen;
                    }
                }
                if (new_txt2_aligned > new_txt2_sz) {
                    std::memset(nt + new_txt2_sz, 0xAB, new_txt2_aligned - new_txt2_sz);
                }
                wpos += 16u + new_txt2_aligned;
            } else {
                std::memcpy(dst + wpos, msbt + rpos, 16u + aligned);
                wpos += 16u + aligned;
            }
            rpos += 16u + aligned;
        }

        *out_msbt = dst;
        *out_size = total_out;
        return true;
    }

    inline bool PatchQlaunchMsbtBuffer(const uint8_t *msbt, size_t msbt_size,
                                       const BrandPayload &brand,
                                       uint8_t **out_msbt, size_t *out_size,
                                       const Allocator &alloc) {
        if ((brand.flags & (FlagShopLabel | FlagLhubLabel | FlagSplayBrand)) == 0) {
            return false;
        }
        const MsbtReplacement reps[3] = {
            { "RdtSystemTitle_Shop",  19u, ((brand.flags & FlagShopLabel)  != 0) ? brand.shop_label  : nullptr },
            { "RdtSystemTitle_Lhub",  19u, ((brand.flags & FlagLhubLabel)  != 0) ? brand.lhub_label  : nullptr },
            { "RdtSystemTitle_Splay", 20u, ((brand.flags & FlagSplayBrand) != 0) ? brand.splay_label : nullptr },
        };
        return PatchMsbtMultiBuffer(msbt, msbt_size, reps, 3u, out_msbt, out_size, alloc);
    }

    inline bool PatchOverlayMsbtBuffer(const uint8_t *msbt, size_t msbt_size,
                                       const BrandPayload &brand,
                                       uint8_t **out_msbt, size_t *out_size,
                                       const Allocator &alloc) {
        if ((brand.flags & FlagOverlayMsg) == 0 || brand.overlay_msg_label[0] == '\0') {
            return false;
        }
        const MsbtReplacement reps[1] = {
            { "OvlCoral_StartVoiceChat", 23u, brand.overlay_msg_label },
        };
        return PatchMsbtMultiBuffer(msbt, msbt_size, reps, 1u, out_msbt, out_size, alloc);
    }

    inline bool PatchQlaunchMsbtSzs(const uint8_t *szs, size_t szs_size,
                                    const BrandPayload &brand,
                                    uint8_t **out_buf, size_t *out_size,
                                    const Allocator &alloc) {
        uint8_t *msbt = nullptr;
        size_t msbt_size = 0;
        if (!Yaz0Decompress(szs, szs_size, &msbt, &msbt_size, alloc)) {
            return false;
        }
        uint8_t *patched = nullptr;
        size_t patched_size = 0;
        const bool ok = PatchQlaunchMsbtBuffer(msbt, msbt_size, brand, &patched, &patched_size, alloc);
        alloc.free_temp(msbt, msbt_size);
        if (!ok) {
            return false;
        }
        const bool comp_ok = Yaz0CompressFast(patched, patched_size, out_buf, out_size, alloc);
        alloc.free_temp(patched, patched_size);
        return comp_ok;
    }

    inline bool PatchOverlayMsbtSzs(const uint8_t *szs, size_t szs_size,
                                    const BrandPayload &brand,
                                    uint8_t **out_buf, size_t *out_size,
                                    const Allocator &alloc) {
        uint8_t *msbt = nullptr;
        size_t msbt_size = 0;
        if (!Yaz0Decompress(szs, szs_size, &msbt, &msbt_size, alloc)) {
            return false;
        }
        uint8_t *patched = nullptr;
        size_t patched_size = 0;
        const bool ok = PatchOverlayMsbtBuffer(msbt, msbt_size, brand, &patched, &patched_size, alloc);
        alloc.free_temp(msbt, msbt_size);
        if (!ok) {
            return false;
        }
        const bool comp_ok = Yaz0CompressFast(patched, patched_size, out_buf, out_size, alloc);
        alloc.free_temp(patched, patched_size);
        return comp_ok;
    }

} // namespace openpak::qlaunch_brand
