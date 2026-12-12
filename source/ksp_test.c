// Host-side checks for Save Data Cloud's hekate files (ksp.c). Build and run on a PC:
//   cc -Wall -Wextra -o ksp_test source/ksp.c source/ksp_test.c -lcrypto && ./ksp_test
#include "ksp.h"
#include <assert.h>
#include <openssl/evp.h>
#include <openssl/sha.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t test_retail[256];

static int patches(const char *in, bool enable, char **out) {
    uint8_t *o = NULL; size_t on = 0;
    int r = openpak_ksp_patches_build((const uint8_t *)in, in ? strlen(in) : 0, enable,
                                      enable ? test_retail : NULL, &o, &on);
    if (r == 1) { *out = malloc(on + 1); memcpy(*out, o, on); (*out)[on] = 0; free(o); }
    else if (out) *out = in ? strdup(in) : strdup("");
    return r;
}
static int patches_for(const char *in, bool enable, const struct ksp_target *targets, int count, char **out) {
    uint8_t *o = NULL; size_t on = 0;
    int r = openpak_ksp_patches_build_for((const uint8_t *)in, in ? strlen(in) : 0, enable,
                                          enable ? test_retail : NULL, targets, count, &o, &on);
    if (r == 1) { *out = malloc(on + 1); memcpy(*out, o, on); (*out)[on] = 0; free(o); }
    else if (out) *out = in ? strdup(in) : strdup("");
    return r;
}
static int boot(const char *in, bool enable, bool emummc, bool emu_enabled, char **out) {
    uint8_t *o = NULL; size_t on = 0;
    int r = openpak_ksp_boot_build((const uint8_t *)in, strlen(in), enable, emummc, emu_enabled, &o, &on);
    if (r == 1) { *out = malloc(on + 1); memcpy(*out, o, on); (*out)[on] = 0; free(o); }
    else *out = strdup(in);
    return r;
}
static uint32_t hx(const char *p) { return (uint32_t)strtol(p, NULL, 16); }
static void htoa(uint8_t *dst, const char *p, unsigned len) {
    while (*p == ' ' || *p == '\t') ++p;
    for (unsigned i = 0; i < len * 2; ++i, ++p) {
        uint8_t v = *p >= '0' && *p <= '9' ? *p - '0' : *p >= 'A' && *p <= 'F' ? *p - 'A' + 10 : *p >= 'a' && *p <= 'f' ? *p - 'a' + 10 : 0;
        if (!(i & 1)) dst[i / 2] = (uint8_t)(v << 4); else dst[i / 2] |= v;
    }
}
static int hekate_apply(const char *ini, const char *kip_hash, const char *want, uint8_t *sections[3]) {
    int applied = 0;
    bool in = false;
    for (const char *p = ini; *p;) {
        char lb[512]; size_t k = 0;
        while (*p && k < 511) { char c = *p++; if (c == '\r') continue; lb[k++] = c; if (c == '\n') break; }
        lb[k] = 0;
        size_t len = k;
        if (len && lb[len - 1] == '\n') lb[len - 1] = 0;
        if (len > 2 && lb[0] == '[') {
            char name[64] = ""; char *colon = strchr(lb, ':'), *close = strchr(lb, ']');
            if (close) *close = 0;
            if (colon) snprintf(name, sizeof(name), "%.*s", (int)(colon - lb - 1), lb + 1);
            uint8_t h[8]; htoa(h, colon ? colon + 1 : "", 8);
            uint8_t w[8]; htoa(w, kip_hash, 8);
            in = !strcmp(name, "FS") && !memcmp(h, w, 8);
        } else if (in && lb[0] == '.') {
            char *eq = strchr(lb, '=');
            if (!eq) continue;
            *eq = 0;
            if (strcmp(lb + 1, want)) continue;
            unsigned sect = (unsigned)(eq[1] - '0');
            char *f = eq + 3, *c1 = strchr(f, ':'); assert(c1);
            uint32_t off = hx(f); *c1 = 0;
            char *f2 = c1 + 1, *c2 = strchr(f2, ':'); assert(c2);
            uint32_t n = hx(f2);
            char *src = c2 + 1, *comma = strchr(src, ','); assert(comma);
            uint8_t a[0x100], b[0x100]; assert(n <= sizeof(a) && sect < 3);
            htoa(a, src, n); htoa(b, comma + 1, n);
            uint8_t *at = sections[sect] + off;
            if (memcmp(at, a, n) && memcmp(at, b, n)) return -1;
            memcpy(at, b, n);
            ++applied;
        }
    }
    return applied;
}
static void sha_hex(const uint8_t *d, size_t n, char out[65]) {
    uint8_t h[32]; SHA256(d, n, h);
    for (int i = 0; i < 32; ++i) snprintf(out + i * 2, 3, "%02x", h[i]);
}

static void put32le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static uint32_t get32le(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static void ctr_crypt(const uint8_t key[16], const uint8_t iv[16], uint8_t *dst, const uint8_t *src, size_t n) {
    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    assert(ctx);
    int outl = 0;
    assert(EVP_EncryptInit_ex(ctx, EVP_aes_128_ctr(), NULL, key, iv) == 1);
    assert(EVP_EncryptUpdate(ctx, dst, &outl, src, (int)n) == 1);
    assert((size_t)outl == n);
    EVP_CIPHER_CTX_free(ctx);
}
static uint8_t *make_kip(const char *name, const uint8_t *ro, uint32_t ro_csz, uint32_t ro_dsz, uint8_t flags, size_t *out_len) {
    size_t n = 0x100 + 16 + ro_csz + 16;
    uint8_t *k = calloc(1, n);
    assert(k);
    memcpy(k, "KIP1", 4);
    snprintf((char *)k + 4, 12, "%s", name);
    k[0x1F] = flags;
    put32le(k + 0x28, 16);
    put32le(k + 0x34, ro_dsz);
    put32le(k + 0x38, ro_csz);
    put32le(k + 0x48, 16);
    if (ro && ro_csz) memcpy(k + 0x100 + 16, ro, ro_csz);
    *out_len = n;
    return k;
}
static uint8_t *make_ini1(const uint8_t *k1, size_t n1, const uint8_t *k2, size_t n2, size_t *out_len) {
    size_t n = 16 + n1 + (k2 ? n2 : 0);
    uint8_t *b = calloc(1, n);
    assert(b);
    memcpy(b, "INI1", 4);
    put32le(b + 4, (uint32_t)n);
    put32le(b + 8, k2 ? 2u : 1u);
    memcpy(b + 16, k1, n1);
    if (k2) memcpy(b + 16 + n1, k2, n2);
    *out_len = n;
    return b;
}
static uint8_t *make_pkg2(const uint8_t key[16], const uint8_t *s0, size_t n0,
                          const uint8_t *s1, size_t n1, size_t prefix, size_t *out_len) {
    size_t total = prefix + 0x200 + n0 + n1;
    uint8_t *p = calloc(1, total);
    assert(p);
    uint8_t *pk = p + prefix;
    uint8_t hdr[0x100];
    memset(hdr, 0, sizeof(hdr));
    for (int i = 0; i < 16; ++i) hdr[i] = (uint8_t)(0x10 + i);
    for (int i = 0; i < 16; ++i) hdr[0x10 + i] = (uint8_t)(0x30 + i);
    for (int i = 0; i < 16; ++i) hdr[0x20 + i] = (uint8_t)(0x50 + i);
    memcpy(hdr + 0x50, "PK21", 4);
    put32le(hdr + 0x60, (uint32_t)n0);
    put32le(hdr + 0x64, (uint32_t)n1);
    ctr_crypt(key, hdr + 0x10, pk + 0x200, s0, n0);
    SHA256(pk + 0x200, n0, hdr + 0x80);
    if (n1) {
        ctr_crypt(key, hdr + 0x20, pk + 0x200 + n0, s1, n1);
        SHA256(pk + 0x200 + n0, n1, hdr + 0xA0);
    }
    memcpy(pk + 0x100, hdr, 16);
    ctr_crypt(key, pk + 0x100, pk + 0x100, hdr, sizeof(hdr));
    memcpy(pk + 0x100, hdr, 16); // header_ctr stays plaintext at +0x100
    *out_len = total;
    return p;
}

int main(void) {
    char *o, *o2, hexd[65];
    for (size_t i = 0; i < 256; ++i) test_retail[i] = (uint8_t)(0x80u ^ (i * 17u));
    test_retail[0] |= 0x80u;
    test_retail[255] |= 1u;

    sha_hex(openpak_ksp_openpak, 256, hexd);
    assert(!strcmp(hexd, "fc53edd13cffb435f3b5e66c915b04260637b411f103429c1a0cd4d4eaf601be"));
    assert(memcmp(test_retail, openpak_ksp_openpak, 256));
    assert(openpak_ksp_openpak[0] & 0x80 && openpak_ksp_openpak[255] & 1);

    assert(openpak_ksp_firmware("23.0.0") && openpak_ksp_firmware("23.0.1") && openpak_ksp_firmware("23.5.0"));
    assert(!openpak_ksp_firmware("22.5.0") && !openpak_ksp_firmware("23.0.2") && !openpak_ksp_firmware("23.5.1"));
    assert(!openpak_ksp_firmware("") && !openpak_ksp_firmware(NULL));

    // Missing runtime modulus refused on enable, allowed on disable.
    {
        uint8_t *x = NULL; size_t xn = 0;
        assert(openpak_ksp_patches_build(NULL, 0, true, NULL, &x, &xn) == -3);
        assert(openpak_ksp_patches_build((const uint8_t *)"[FS:34383ee799926340]\n.openpak_ksp=1:0x5550:0x40:00,01\n", 53, false, NULL, &x, &xn) == 1);
        free(x);
    }

    assert(patches(NULL, true, &o) == 1);
    assert(strstr(o, "[FS:34383ee799926340]\n.openpak_ksp=1:0x5550:0x40:80"));
    assert(strstr(o, "[FS:fdaf163288e10805]\n.openpak_ksp=1:0x5550:0x40:80"));
    assert(strstr(o, "[FS:01ed6b874c1fef41]\n.openpak_ksp=1:0x5550:0x40:80"));
    assert(strstr(o, "[FS:7b902837f2002749]\n.openpak_ksp=1:0x5550:0x40:80"));

    char *block_copy = strdup(o);
    static const char *const hashes[4] = {"34383ee799926340", "fdaf163288e10805", "01ed6b874c1fef41", "7b902837f2002749"};
    for (int h = 0; h < 4; ++h) {
        uint8_t *sec[3];
        for (int i = 0; i < 3; ++i) { sec[i] = malloc(0x10000); memset(sec[i], 0x5a + i, 0x10000); }
        memcpy(sec[1] + 0x5550, test_retail, 256);
        assert(hekate_apply(block_copy, hashes[h], "openpak_ksp", sec) == 4);
        assert(!memcmp(sec[1] + 0x5550, openpak_ksp_openpak, 256));
        assert(hekate_apply(block_copy, hashes[h], "openpak_ksp", sec) == 4);
        memset(sec[1] + 0x5590, 0, 4);
        assert(hekate_apply(block_copy, hashes[h], "openpak_ksp", sec) == -1);
        for (int i = 0; i < 3; ++i) free(sec[i]);
    }
    free(block_copy);
    assert(patches(o, true, &o2) == 0); free(o2);
    assert(patches(o, false, &o2) == 1 && !strcmp(o2, "")); free(o2);
    free(o);

    static const struct ksp_target multi[4] = {
        {"34383ee799926340", 0x5550},
        {"fdaf163288e10805", 0x5550},
        {"01ed6b874c1fef41", 0x6120},
        {"7b902837f2002749", 0x12340},
    };
    assert(patches_for(NULL, true, multi, 4, &o) == 1);
    for (int t = 0; t < 4; ++t) {
        size_t ro_size = multi[t].base + 0x1000;
        uint8_t *sec[3];
        for (int i = 0; i < 3; ++i) { sec[i] = malloc(ro_size); memset(sec[i], 0x5a + i, ro_size); }
        memcpy(sec[1] + multi[t].base, test_retail, 256);
        assert(hekate_apply(o, multi[t].hash, "openpak_ksp", sec) == 4);
        assert(!memcmp(sec[1] + multi[t].base, openpak_ksp_openpak, 256));
        for (int i = 0; i < 3; ++i) free(sec[i]);
    }
    free(o);

    const char *ipl = "[CFW (emuMMC)]\npkg3=atmosphere/package3-openpak\nemummcforce=1\n[Stock]\npkg3=atmosphere/package3\nstock=1\nemummc_force_disable=1\n";
    assert(boot(ipl, true, true, true, &o) == 1);
    assert(boot(o, false, true, true, &o2) == 1 && !strcmp(o2, ipl));
    free(o); free(o2);

    // Runtime Package2 + BLZ FS modulus extraction tests.
    {
        const uint8_t pk_key[16] = {0x11,0x22,0x33,0x44,0x55,0x66,0x77,0x88,0x99,0xaa,0xbb,0xcc,0xdd,0xee,0xff,0x01};
        const char *good_keys =
            "# Lockpick_RCM\r\n"
            "package2_key_source = FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF\r\n"
            "package2_key_00 = 00000000000000000000000000000000\n"
            "package2_key_1f = 112233445566778899AABBCCDDEEFF01\r\n";
        const char *no_keys = "master_key_00 = 00000000000000000000000000000000\n";
        const char *bad_keys = "package2_key_1f = 00000000000000000000000000000000\n";

        // 1. Embedded INI1 in section 0 (uncompressed .rodata), preceded by dummy kernel + false "INI1" bytes.
        uint8_t raw_ro[0x6000];
        memset(raw_ro, 0x3c, sizeof(raw_ro));
        memcpy(raw_ro + 0x5550, test_retail, 256);
        size_t dk_n = 0, fk_n = 0, ini_n = 0;
        uint8_t *dk = make_kip("dummy", NULL, 0, 0, 0, &dk_n);
        uint8_t *fk = make_kip("FS", raw_ro, sizeof(raw_ro), sizeof(raw_ro), 0, &fk_n);
        uint8_t *ini = make_ini1(dk, dk_n, fk, fk_n, &ini_n);
        char fk_hex[65];
        sha_hex(fk, fk_n, fk_hex);
        fk_hex[16] = 0;
        struct ksp_target syn_tgt = {fk_hex, 0x5550};

        size_t sec0_n = 64 + ini_n;
        uint8_t *sec0 = calloc(1, sec0_n);
        memcpy(sec0 + 16, "INI1\x10\x00\x00\x00", 8); // false INI1 marker inside kernel code
        memcpy(sec0 + 64, ini, ini_n);

        size_t pkg_n = 0;
        uint8_t *pkg = make_pkg2(pk_key, sec0, sec0_n, NULL, 0, 0, &pkg_n);
        uint8_t got[256];
        assert(openpak_ksp_extract_modulus_for(pkg, pkg_n, (const uint8_t *)good_keys, strlen(good_keys), &syn_tgt, 1, got) == 0);
        assert(!memcmp(got, test_retail, 256));

        // 2. 0x4000-prefixed BCPKG2 partition buffer.
        size_t bcp_n = 0;
        uint8_t *bcp = make_pkg2(pk_key, sec0, sec0_n, NULL, 0, 0x4000, &bcp_n);
        memset(got, 0, sizeof(got));
        assert(openpak_ksp_extract_modulus_for(bcp, bcp_n, (const uint8_t *)good_keys, strlen(good_keys), &syn_tgt, 1, got) == 0);
        assert(!memcmp(got, test_retail, 256));
        free(bcp);

        // 3. Legacy section-1 INI1 layout.
        size_t leg_n = 0;
        uint8_t dummy_sec0[32] = {1,2,3,4};
        uint8_t *leg = make_pkg2(pk_key, dummy_sec0, sizeof(dummy_sec0), ini, ini_n, 0, &leg_n);
        memset(got, 0, sizeof(got));
        assert(openpak_ksp_extract_modulus_for(leg, leg_n, (const uint8_t *)good_keys, strlen(good_keys), &syn_tgt, 1, got) == 0);
        assert(!memcmp(got, test_retail, 256));
        free(leg);

        // 4. Negative cases: missing key (-1), wrong key (-1), bad sec0 hash (-3), unknown FS hash (-4), truncated (-3).
        assert(openpak_ksp_extract_modulus_for(pkg, pkg_n, (const uint8_t *)no_keys, strlen(no_keys), &syn_tgt, 1, got) == -1);
        assert(openpak_ksp_extract_modulus_for(pkg, pkg_n, (const uint8_t *)bad_keys, strlen(bad_keys), &syn_tgt, 1, got) == -1);
        pkg[0x200] ^= 0xff;
        assert(openpak_ksp_extract_modulus_for(pkg, pkg_n, (const uint8_t *)good_keys, strlen(good_keys), &syn_tgt, 1, got) == -3);
        pkg[0x200] ^= 0xff;
        struct ksp_target other_tgt = {"0123456789abcdef", 0x5550};
        assert(openpak_ksp_extract_modulus_for(pkg, pkg_n, (const uint8_t *)good_keys, strlen(good_keys), &other_tgt, 1, got) == -4);
        assert(openpak_ksp_extract_modulus_for(pkg, 0x100, (const uint8_t *)good_keys, strlen(good_keys), &syn_tgt, 1, got) == -3);
        free(pkg); free(sec0); free(ini); free(fk); free(dk);

        // 5. Real-world BLZ decompression using romfs/system/loader-1.12.2.kip compressed .rodata.
        FILE *lf = fopen("romfs/system/loader-1.12.2.kip", "rb");
        assert(lf);
        fseek(lf, 0, SEEK_END); long lsz = ftell(lf); fseek(lf, 0, SEEK_SET);
        uint8_t *lkip = malloc((size_t)lsz);
        assert(lkip && fread(lkip, 1, (size_t)lsz, lf) == (size_t)lsz);
        fclose(lf);
        uint32_t lt_csz = get32le(lkip + 0x28);
        uint32_t lr_dsz = get32le(lkip + 0x34), lr_csz = get32le(lkip + 0x38);
        assert(lkip[0x1F] & 0x02u);
        size_t bfk_n = 0, bini_n = 0, bpkg_n = 0;
        uint8_t *bfk = make_kip("FS", lkip + 0x100 + lt_csz, lr_csz, lr_dsz, 0x7f, &bfk_n);
        sha_hex(bfk, bfk_n, fk_hex);
        fk_hex[16] = 0;
        struct ksp_target blz_tgt = {fk_hex, 0x11};
        uint8_t *bini = make_ini1(bfk, bfk_n, NULL, 0, &bini_n);
        uint8_t *bpkg = make_pkg2(pk_key, bini, bini_n, NULL, 0, 0, &bpkg_n);
        assert(openpak_ksp_extract_modulus_for(bpkg, bpkg_n, (const uint8_t *)good_keys, strlen(good_keys), &blz_tgt, 1, got) == 0);
        sha_hex(got, 256, hexd);
        assert(!strcmp(hexd, "35d6c457c78d6aa9ecf273a672322b291019b4511311128e7f652b824e94fbb1"));
        free(bpkg); free(bini); free(bfk); free(lkip);
    }

    printf("ksp: all checks passed\n");
    return 0;
}
