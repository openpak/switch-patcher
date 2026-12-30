// Host unit + real-firmware test for tools/qlaunch_brand_core.hpp.
// Build & run with:
//   c++ -std=c++17 -O2 -Wall -Wextra -Werror -fsanitize=address,undefined tools/test-qlaunch-brand.cpp -o ...
#include "qlaunch_brand_core.hpp"

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace openpak::qlaunch_brand;

namespace {

size_t g_temp_live = 0;
size_t g_temp_peak = 0;
size_t g_out_live  = 0;

void *AllocTemp(size_t n) {
    g_temp_live += n;
    if (g_temp_live > g_temp_peak) g_temp_peak = g_temp_live;
    return std::malloc(n);
}
void FreeTemp(void *p, size_t n) {
    assert(g_temp_live >= n);
    g_temp_live -= n;
    std::free(p);
}
void *AllocOut(size_t n) {
    g_out_live += n;
    return std::malloc(n);
}
void FreeOut(void *p, size_t n) {
    assert(g_out_live >= n);
    g_out_live -= n;
    std::free(p);
}

constexpr Allocator kAlloc{AllocTemp, FreeTemp, AllocOut, FreeOut};

std::vector<uint8_t> ReadAll(const fs::path &p) {
    std::ifstream f(p, std::ios::binary);
    assert(f.good());
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

std::map<std::string, std::vector<uint8_t>> ParseMsbtStrings(const uint8_t *msbt, size_t sz) {
    assert(sz >= 0x20 && std::memcmp(msbt, "MsgStdBn", 8) == 0);
    const uint16_t sec_cnt = detail::ReadU16LE(msbt + 14);
    const uint32_t fsz     = detail::ReadU32LE(msbt + 18);
    assert(fsz == sz);
    std::map<uint32_t, std::string> labels;
    std::vector<std::vector<uint8_t>> texts;
    size_t pos = 0x20;
    for (uint16_t s = 0; s < sec_cnt; ++s) {
        const uint32_t sec_sz = detail::ReadU32LE(msbt + pos + 4);
        const uint8_t *body = msbt + pos + 16;
        if (std::memcmp(msbt + pos, "LBL1", 4) == 0) {
            const uint32_t groups = detail::ReadU32LE(body);
            for (uint32_t g = 0; g < groups; ++g) {
                const uint32_t cnt = detail::ReadU32LE(body + 4 + g * 8);
                size_t p = detail::ReadU32LE(body + 8 + g * 8);
                for (uint32_t k = 0; k < cnt; ++k) {
                    const uint8_t slen = body[p++];
                    std::string lbl(reinterpret_cast<const char *>(body + p), slen);
                    p += slen;
                    const uint32_t idx = detail::ReadU32LE(body + p);
                    p += 4;
                    labels[idx] = lbl;
                }
            }
        } else if (std::memcmp(msbt + pos, "TXT2", 4) == 0) {
            const uint32_t cnt = detail::ReadU32LE(body);
            for (uint32_t i = 0; i < cnt; ++i) {
                const uint32_t a = detail::ReadU32LE(body + 4 + i * 4);
                const uint32_t b = (i + 1 < cnt) ? detail::ReadU32LE(body + 4 + (i + 1) * 4) : sec_sz;
                texts.emplace_back(body + a, body + b);
            }
        }
        pos += 16 + detail::AlignUp16(sec_sz);
    }
    assert(pos == sz);
    std::map<std::string, std::vector<uint8_t>> out;
    for (const auto &[idx, lbl] : labels) {
        out[lbl] = texts.at(idx);
    }
    return out;
}

std::string Utf16ToAscii(const std::vector<uint8_t> &raw) {
    assert(raw.size() >= 2 && raw.size() % 2 == 0);
    assert(raw[raw.size() - 2] == 0 && raw[raw.size() - 1] == 0);
    std::string s;
    for (size_t i = 0; i + 2 < raw.size(); i += 2) {
        const uint16_t ch = detail::ReadU16LE(raw.data() + i);
        assert(ch < 0x80);
        s.push_back(static_cast<char>(ch));
    }
    return s;
}

void TestSynthetic(const BrandPayload &brand) {
    // 1. Validate corruption rejection
    std::vector<uint8_t> bad(BrandFileSize, 0);
    assert(!ValidateBrandBlob(bad.data(), bad.size(), nullptr));
    assert(!ValidateBrandBlob(bad.data(), bad.size() - 1, nullptr));

    // 2. Yaz0 roundtrip on repetitive + pseudorandom data
    std::vector<uint8_t> sample(4096);
    for (size_t i = 0; i < sample.size(); ++i) {
        sample[i] = (i < 2048) ? static_cast<uint8_t>(i & 0x1F) : static_cast<uint8_t>((i * 73 + 17) & 0xFF);
    }
    uint8_t *comp = nullptr; size_t comp_sz = 0;
    assert(Yaz0CompressFast(sample.data(), sample.size(), &comp, &comp_sz, kAlloc));
    uint8_t *decomp = nullptr; size_t decomp_sz = 0;
    assert(Yaz0Decompress(comp, comp_sz, &decomp, &decomp_sz, kAlloc));
    assert(decomp_sz == sample.size() && std::memcmp(decomp, sample.data(), sample.size()) == 0);
    FreeTemp(decomp, decomp_sz);

    // Truncated Yaz0 fails soft without leaks
    uint8_t *fail_buf = nullptr; size_t fail_sz = 0;
    assert(!Yaz0Decompress(comp, 12, &fail_buf, &fail_sz, kAlloc));
    assert(!Yaz0Decompress(comp, comp_sz / 2, &fail_buf, &fail_sz, kAlloc));
    FreeOut(comp, comp_sz);

    // 3. Minimal synthetic MSBT test
    std::vector<uint8_t> msbt;
    msbt.resize(0x20, 0);
    std::memcpy(msbt.data(), "MsgStdBn", 8);
    detail::WriteU16LE(msbt.data() + 8, 0xFEFF);
    msbt[12] = 1; msbt[13] = 3;
    detail::WriteU16LE(msbt.data() + 14, 2); // LBL1 + TXT2

    // LBL1: 1 group, 3 labels
    std::vector<uint8_t> lbl1(12, 0);
    detail::WriteU32LE(lbl1.data(), 1);
    detail::WriteU32LE(lbl1.data() + 4, 3);
    detail::WriteU32LE(lbl1.data() + 8, 12);
    auto add_lbl = [&](const char *s, uint32_t idx) {
        lbl1.push_back(static_cast<uint8_t>(std::strlen(s)));
        lbl1.insert(lbl1.end(), s, s + std::strlen(s));
        size_t o = lbl1.size(); lbl1.resize(o + 4);
        detail::WriteU32LE(lbl1.data() + o, idx);
    };
    add_lbl("KeepMe", 0);
    add_lbl("RdtSystemTitle_Shop", 1);
    add_lbl("RdtSystemTitle_Lhub", 2);

    // TXT2: 3 UTF-16LE strings
    auto mk_u16 = [](const char *s) {
        std::vector<uint8_t> r;
        for (const char *p = s; *p; ++p) { r.push_back(*p); r.push_back(0); }
        r.push_back(0); r.push_back(0);
        return r;
    };
    auto s0 = mk_u16("Untouched");
    auto s1 = mk_u16("Nintendo eShop");
    auto s2 = mk_u16("Nintendo Switch Online");
    std::vector<uint8_t> txt2(16, 0);
    detail::WriteU32LE(txt2.data(), 3);
    detail::WriteU32LE(txt2.data() + 4, 16);
    detail::WriteU32LE(txt2.data() + 8, 16 + static_cast<uint32_t>(s0.size()));
    detail::WriteU32LE(txt2.data() + 12, 16 + static_cast<uint32_t>(s0.size() + s1.size()));
    txt2.insert(txt2.end(), s0.begin(), s0.end());
    txt2.insert(txt2.end(), s1.begin(), s1.end());
    txt2.insert(txt2.end(), s2.begin(), s2.end());

    auto append_sec = [&](const char *magic, const std::vector<uint8_t> &body) {
        size_t start = msbt.size();
        msbt.resize(start + 16, 0);
        std::memcpy(msbt.data() + start, magic, 4);
        detail::WriteU32LE(msbt.data() + start + 4, static_cast<uint32_t>(body.size()));
        msbt.insert(msbt.end(), body.begin(), body.end());
        while (msbt.size() % 16 != 0) msbt.push_back(0xAB);
    };
    append_sec("LBL1", lbl1);
    append_sec("TXT2", txt2);
    detail::WriteU32LE(msbt.data() + 18, static_cast<uint32_t>(msbt.size()));

    uint8_t *msbt_szs = nullptr; size_t msbt_szs_len = 0;
    assert(Yaz0CompressFast(msbt.data(), msbt.size(), &msbt_szs, &msbt_szs_len, kAlloc));

    uint8_t *patched_szs = nullptr; size_t patched_szs_len = 0;
    assert(PatchQlaunchMsbtSzs(msbt_szs, msbt_szs_len, brand, &patched_szs, &patched_szs_len, kAlloc));
    FreeOut(msbt_szs, msbt_szs_len);

    uint8_t *patched_msbt = nullptr; size_t patched_msbt_len = 0;
    assert(Yaz0Decompress(patched_szs, patched_szs_len, &patched_msbt, &patched_msbt_len, kAlloc));
    auto parsed = ParseMsbtStrings(patched_msbt, patched_msbt_len);
    assert(Utf16ToAscii(parsed.at("KeepMe")) == "Untouched");
    assert(Utf16ToAscii(parsed.at("RdtSystemTitle_Shop")) == "OpenPak eShop");
    assert(Utf16ToAscii(parsed.at("RdtSystemTitle_Lhub")) == "OpenPak Chat");
    FreeTemp(patched_msbt, patched_msbt_len);
    FreeOut(patched_szs, patched_szs_len);

    // 4. Fail-soft on garbage inputs
    uint8_t garbage[64] = {0xDE, 0xAD, 0xBE, 0xEF};
    assert(!PatchResidentMenuSzs(garbage, sizeof(garbage), brand, &fail_buf, &fail_sz, kAlloc));
    assert(!PatchQlaunchMsbtSzs(garbage, sizeof(garbage), brand, &fail_buf, &fail_sz, kAlloc));
    assert(g_temp_live == 0 && g_out_live == 0);
    std::printf("PASS: synthetic brand validation, Yaz0, MSBT, and fail-soft checks\n");
}

void TestRealRomfs(const fs::path &romfs_dir, const BrandPayload &brand) {
    size_t total_resident_ram = 0;

    // 1. Real ResidentMenu.szs
    auto rm_orig_szs = ReadAll(romfs_dir / "lyt/ResidentMenu.szs");
    uint8_t *rm_orig_sarc = nullptr; size_t rm_orig_sarc_len = 0;
    assert(Yaz0Decompress(rm_orig_szs.data(), rm_orig_szs.size(), &rm_orig_sarc, &rm_orig_sarc_len, kAlloc));

    uint8_t *rm_patched_szs = nullptr; size_t rm_patched_szs_len = 0;
    assert(PatchResidentMenuSzs(rm_orig_szs.data(), rm_orig_szs.size(), brand,
                                &rm_patched_szs, &rm_patched_szs_len, kAlloc));
    total_resident_ram += rm_patched_szs_len;

    uint8_t *rm_patched_sarc = nullptr; size_t rm_patched_sarc_len = 0;
    assert(Yaz0Decompress(rm_patched_szs, rm_patched_szs_len, &rm_patched_sarc, &rm_patched_sarc_len, kAlloc));
    assert(rm_patched_sarc_len == rm_orig_sarc_len);

    // Verify ONLY the target mip0 ranges + BRTI fmt/comp_sel + RdtBtn{LR,Shop,Splay}.bflyt tweaks changed!
    size_t diff_bytes = 0;
    for (size_t i = 0; i < rm_orig_sarc_len; ++i) {
        if (rm_orig_sarc[i] != rm_patched_sarc[i]) ++diff_bytes;
    }
    assert(diff_bytes > 0 && diff_bytes <= ShopBc4Size + LhubBc1Size + SplayBc4Size + 128);
    if (brand.flags & FlagThemeChat) {
        // With identical textures, the theme binding replaces the old solid
        // fill and detached keys. Verify a single 32 -> 31 palette switch.
        auto legacy = brand;
        legacy.flags &= ~FlagThemeChat;
        std::vector<uint8_t> copy(rm_orig_sarc, rm_orig_sarc + rm_orig_sarc_len);
        assert(PatchResidentMenuSarcInPlace(copy.data(), copy.size(), legacy));
        size_t changed_slots = 0;
        for (size_t i = 0; i < copy.size(); ++i) {
            if (rm_orig_sarc[i] == 32 && copy[i] == 32 && rm_patched_sarc[i] == 31) ++changed_slots;
        }
        assert(changed_slots == 1);
    }

    // Verify all three HOME textures and accent colors are present verbatim in the patched SARC
    auto find_sub = [](const uint8_t *hay, size_t hlen, const uint8_t *ndl, size_t nlen) -> bool {
        for (size_t i = 0; i + nlen <= hlen; ++i) {
            if (std::memcmp(hay + i, ndl, nlen) == 0) return true;
        }
        return false;
    };
    assert(find_sub(rm_patched_sarc, rm_patched_sarc_len, brand.shop_bc4, ShopBc4Size));
    assert(find_sub(rm_patched_sarc, rm_patched_sarc_len, brand.lhub_bc1, LhubBc1Size));
    assert(find_sub(rm_patched_sarc, rm_patched_sarc_len, brand.splay_bc4, SplayBc4Size));
    if (!(brand.flags & FlagThemeChat)) assert(find_sub(rm_patched_sarc, rm_patched_sarc_len, brand.lhub_bg_rgba, 4));
    assert(find_sub(rm_patched_sarc, rm_patched_sarc_len, brand.lhub_fx_rgba, 4));
    assert(find_sub(rm_patched_sarc, rm_patched_sarc_len, brand.splay_fg_rgba, 4));

    std::printf("PASS: real ResidentMenu.szs: orig=%zu B -> patched=%zu B (uncomp=%zu B, changed=%zu B)\n",
                rm_orig_szs.size(), rm_patched_szs_len, rm_patched_sarc_len, diff_bytes);

    FreeTemp(rm_orig_sarc, rm_orig_sarc_len);
    FreeTemp(rm_patched_sarc, rm_patched_sarc_len);
    FreeOut(rm_patched_szs, rm_patched_szs_len);

    // 2. All 16 real message/<Locale>/qlaunch.msbt.szs files
    int locale_count = 0;
    size_t msbt_ram = 0;
    for (const auto &ent : fs::directory_iterator(romfs_dir / "message")) {
        if (!ent.is_directory()) continue;
        const fs::path p = ent.path() / "qlaunch.msbt.szs";
        if (!fs::exists(p)) continue;

        auto orig_szs = ReadAll(p);
        uint8_t *orig_msbt = nullptr; size_t orig_msbt_len = 0;
        assert(Yaz0Decompress(orig_szs.data(), orig_szs.size(), &orig_msbt, &orig_msbt_len, kAlloc));
        auto orig_map = ParseMsbtStrings(orig_msbt, orig_msbt_len);

        uint8_t *patched_szs = nullptr; size_t patched_szs_len = 0;
        assert(PatchQlaunchMsbtSzs(orig_szs.data(), orig_szs.size(), brand,
                                   &patched_szs, &patched_szs_len, kAlloc));
        msbt_ram += patched_szs_len;

        uint8_t *patched_msbt = nullptr; size_t patched_msbt_len = 0;
        assert(Yaz0Decompress(patched_szs, patched_szs_len, &patched_msbt, &patched_msbt_len, kAlloc));
        auto patched_map = ParseMsbtStrings(patched_msbt, patched_msbt_len);

        assert(orig_map.size() == patched_map.size());
        assert(Utf16ToAscii(patched_map.at("RdtSystemTitle_Shop")) == "OpenPak eShop");
        assert(Utf16ToAscii(patched_map.at("RdtSystemTitle_Lhub")) == "OpenPak Chat");
        assert(Utf16ToAscii(patched_map.at("RdtSystemTitle_Splay")) == brand.splay_label);
        for (const auto &[k, v] : orig_map) {
            if (k == "RdtSystemTitle_Shop" || k == "RdtSystemTitle_Lhub" || k == "RdtSystemTitle_Splay") continue;
            assert(patched_map.at(k) == v);
        }

        FreeTemp(orig_msbt, orig_msbt_len);
        FreeTemp(patched_msbt, patched_msbt_len);
        FreeOut(patched_szs, patched_szs_len);
        ++locale_count;
    }
    assert(locale_count == 16);
    total_resident_ram += msbt_ram;
    assert(g_temp_live == 0 && g_out_live == 0);
    std::printf("PASS: all %d real qlaunch.msbt.szs patched cleanly (msbt_ram=%zu B, total_ram=%zu B, peak_temp=%zu B)\n",
                locale_count, msbt_ram, total_resident_ram, g_temp_peak);
}

void TestRealLion(const fs::path &lion_path, const BrandPayload &brand) {
    auto orig = ReadAll(lion_path);
    auto patched = orig;
    assert(PatchLionArcInPlace(patched.data(), patched.size(), brand));
    size_t diff_bytes = 0;
    for (size_t i = 0; i < orig.size(); ++i) {
        if (orig[i] != patched[i]) ++diff_bytes;
    }
    assert(diff_bytes > 0 && diff_bytes <= LionHomeBc1Size + LionFullBc1Size + 16);
    auto find_sub = [](const uint8_t *hay, size_t hlen, const uint8_t *ndl, size_t nlen) -> bool {
        for (size_t i = 0; i + nlen <= hlen; ++i) {
            if (std::memcmp(hay + i, ndl, nlen) == 0) return true;
        }
        return false;
    };
    assert(find_sub(patched.data(), patched.size(), brand.lion_home_bc1, LionHomeBc1Size));
    assert(find_sub(patched.data(), patched.size(), brand.lion_full_bc1, LionFullBc1Size));
    assert(find_sub(patched.data(), patched.size(), brand.lion_bg_rgba, 4));
    std::printf("PASS: real Lion.arc (%zu B): changed=%zu B (both logos + P_SideMenuLogo bg)\n",
                patched.size(), diff_bytes);
}

void TestRealOverlay(const fs::path &ovl_dir, const BrandPayload &brand) {
    // 1. OverlayNotification.szs
    auto orig_szs = ReadAll(ovl_dir / "lyt/OverlayNotification.szs");
    uint8_t *orig_sarc = nullptr; size_t orig_sarc_len = 0;
    assert(Yaz0Decompress(orig_szs.data(), orig_szs.size(), &orig_sarc, &orig_sarc_len, kAlloc));

    uint8_t *patched_szs = nullptr; size_t patched_szs_len = 0;
    assert(PatchOverlayNotificationSzs(orig_szs.data(), orig_szs.size(), brand,
                                       &patched_szs, &patched_szs_len, kAlloc));
    uint8_t *patched_sarc = nullptr; size_t patched_sarc_len = 0;
    assert(Yaz0Decompress(patched_szs, patched_szs_len, &patched_sarc, &patched_sarc_len, kAlloc));
    assert(orig_sarc_len == patched_sarc_len);
    size_t diff_bytes = 0;
    for (size_t i = 0; i < orig_sarc_len; ++i) {
        if (orig_sarc[i] != patched_sarc[i]) ++diff_bytes;
    }
    assert(diff_bytes > 0 && diff_bytes <= OverlayBadgeBc3Size + 8);
    bool found_badge = false;
    for (size_t i = 0; i + OverlayBadgeBc3Size <= patched_sarc_len; ++i) {
        if (std::memcmp(patched_sarc + i, brand.overlay_badge_bc3, OverlayBadgeBc3Size) == 0) {
            found_badge = true;
            break;
        }
    }
    assert(found_badge);
    std::printf("PASS: real OverlayNotification.szs: orig=%zu B -> patched=%zu B (changed=%zu B)\n",
                orig_szs.size(), patched_szs_len, diff_bytes);
    FreeTemp(orig_sarc, orig_sarc_len);
    FreeTemp(patched_sarc, patched_sarc_len);
    FreeOut(patched_szs, patched_szs_len);

    // 2. All 16 message/<Locale>/overlayDisp.msbt.szs files
    int locale_count = 0;
    size_t msbt_ram = 0;
    for (const auto &ent : fs::directory_iterator(ovl_dir / "message")) {
        if (!ent.is_directory()) continue;
        const fs::path p = ent.path() / "overlayDisp.msbt.szs";
        if (!fs::exists(p)) continue;

        auto m_orig_szs = ReadAll(p);
        uint8_t *m_orig = nullptr; size_t m_orig_len = 0;
        assert(Yaz0Decompress(m_orig_szs.data(), m_orig_szs.size(), &m_orig, &m_orig_len, kAlloc));
        auto orig_map = ParseMsbtStrings(m_orig, m_orig_len);

        uint8_t *m_p_szs = nullptr; size_t m_p_szs_len = 0;
        assert(PatchOverlayMsbtSzs(m_orig_szs.data(), m_orig_szs.size(), brand,
                                   &m_p_szs, &m_p_szs_len, kAlloc));
        msbt_ram += m_p_szs_len;

        uint8_t *m_p = nullptr; size_t m_p_len = 0;
        assert(Yaz0Decompress(m_p_szs, m_p_szs_len, &m_p, &m_p_len, kAlloc));
        auto patched_map = ParseMsbtStrings(m_p, m_p_len);

        assert(orig_map.size() == patched_map.size());
        assert(Utf16ToAscii(patched_map.at("OvlCoral_StartVoiceChat")) == "Sent a new message");
        for (const auto &[k, v] : orig_map) {
            if (k == "OvlCoral_StartVoiceChat") continue;
            assert(patched_map.at(k) == v);
        }

        FreeTemp(m_orig, m_orig_len);
        FreeTemp(m_p, m_p_len);
        FreeOut(m_p_szs, m_p_szs_len);
        ++locale_count;
    }
    assert(locale_count == 16);
    assert(g_temp_live == 0 && g_out_live == 0);
    std::printf("PASS: all %d real overlayDisp.msbt.szs patched cleanly (msbt_ram=%zu B)\n",
                locale_count, msbt_ram);
}

} // namespace

int main(int argc, char **argv) {
    bool discord = false;
    fs::path brand_path = "romfs/qlaunch_brand.bin";
    fs::path romfs_dir;
    fs::path lion_path;
    fs::path ovl_dir;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--discord") == 0) discord = true;
        else if (std::strcmp(argv[i], "--brand") == 0 && i + 1 < argc) {
            brand_path = argv[++i];
        } else if (std::strcmp(argv[i], "--romfs") == 0 && i + 1 < argc) {
            romfs_dir = argv[++i];
        } else if (std::strcmp(argv[i], "--lion") == 0 && i + 1 < argc) {
            lion_path = argv[++i];
        } else if (std::strcmp(argv[i], "--overlay") == 0 && i + 1 < argc) {
            ovl_dir = argv[++i];
        }
    }

    auto blob = ReadAll(brand_path);
    BrandPayload brand{};
    assert(ValidateBrandBlob(blob.data(), blob.size(), &brand));
    assert(std::string(brand.shop_label) == "OpenPak eShop");
    assert(std::string(brand.lhub_label) == "OpenPak Chat");
    assert(std::string(brand.overlay_msg_label) == "Sent a new message");
    for (auto byte : brand.overlay_badge_bc3) assert(byte == 0); // No HOME action on Chat banners.
    assert(std::string(brand.splay_label) == (discord ? "Discord" : "OpenPak Rewards"));

    // Verify single-bit corruption is caught by CRC32
    blob[100] ^= 0x01;
    assert(!ValidateBrandBlob(blob.data(), blob.size(), nullptr));

    TestSynthetic(brand);
    if (!romfs_dir.empty()) {
        TestRealRomfs(romfs_dir, brand);
    }
    if (!lion_path.empty()) {
        TestRealLion(lion_path, brand);
    }
    if (!ovl_dir.empty()) {
        TestRealOverlay(ovl_dir, brand);
    }
    return 0;
}
