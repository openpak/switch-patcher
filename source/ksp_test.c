// Host-side checks for Save Data Cloud's hekate files (ksp.c). Build and run on a PC:
//   cc -Wall -Wextra -o ksp_test source/ksp.c source/ksp_test.c -lcrypto && ./ksp_test
#include "ksp.h"
#include <assert.h>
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

    printf("ksp: all checks passed\n");
    return 0;
}
