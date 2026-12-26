// Host-side check for the toggle logic — build and run on a PC, no console needed:
//   cc -DOPENPAK_TEST -o /tmp/hosts_test source/hosts.c source/hosts_test.c && /tmp/hosts_test
#include "ca.h"
#include "hosts.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static char *read_all(const char *p) {
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    static char buf[8192];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = '\0';
    return buf;
}

int main(void) {
    char root[192];
    assert(snprintf(root, sizeof(root), "%s/openpak_test_XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : ".") < (int)sizeof(root));
    assert(mkdtemp(root));
    char dir[256], file[256], bak[280], emu[256], emubak[280], err[128];
    snprintf(dir, sizeof(dir), "%s/atmosphere", root);   mkdir(dir, 0755);
    snprintf(dir, sizeof(dir), "%s/atmosphere/hosts", root); mkdir(dir, 0755);
    snprintf(file, sizeof(file), "%s/atmosphere/hosts/default.txt", root);
    snprintf(bak, sizeof(bak), "%s.bak", file);
    snprintf(emu, sizeof(emu), "%s/atmosphere/hosts/emummc.txt", root);
    snprintf(emubak, sizeof(emubak), "%s.bak", emu);
    openpak_root = root;

    // A hosts file the user already had is backed up to .bak and replaced with a clean
    // OpenPak file while active, then restored verbatim on disable.
    FILE *f = fopen(file, "wb");
    fputs("192.168.1.50 example.invalid\n", f);
    fclose(f);
    // Standard HATS / NH Switch Guide emummc.txt with broad *nintendo.* wildcard.
    const char *hats =
        "# Block Nintendo Servers\n"
        "127.0.0.1 *nintendo.*\n"
        "127.0.0.1 *nintendowifi.net\n"
        "127.0.0.1 *nintendo-europe.com\n"
        "127.0.0.1 *nintendoswitch.*\n";
    f = fopen(emu, "wb");
    fputs(hats, f);
    fclose(f);

    assert(!openpak_enabled());
    assert(openpak_enable("10.0.0.7", err, sizeof(err)));
    assert(openpak_enabled());
    assert(openpak_hosts_match("10.0.0.7"));
    assert(!openpak_hosts_match("10.0.0.8"));
    f = fopen(emu, "ab");
    fputs(hats, f);
    fclose(f);
    assert(!openpak_hosts_match("10.0.0.7"));
    assert(openpak_enable("10.0.0.7", err, sizeof(err)));
    assert(openpak_hosts_match("10.0.0.7"));

    char *after = read_all(file);
    // "*.nintendo.net" routes the whole family (including nncs1) to the primary server, and the
    // nncs2-lp1 override must appear AFTER it so dns_mitm (last-match-wins) routes nncs2 to the
    // second NAT-check responder.
    const char *wild = strstr(after, "10.0.0.7 *.nintendo.net\n");
    const char *nncs2 = strstr(after, "145.241.228.207 nncs2-lp1.n.n.srv.nintendo.net\n");
    assert(wild && nncs2 && nncs2 > wild);
    assert(openpak_glob("*.nintendo.net", "nncs1-%.n.n.srv.nintendo.net"));   // the matcher itself
    assert(!openpak_glob("*.s.n.srv.nintendo.net", "nncs1-%.n.n.srv.nintendo.net"));
    assert(openpak_glob("*.ea.com", "accounts.ea.com"));
    assert(openpak_glob("*.ea.com", "spring18.gosredirector.ea.com"));
    assert(openpak_glob("*.ea.com", "a.ea.com.ea.com"));
    assert(!openpak_glob("*.ea.com", "ea.com"));
    assert(!openpak_glob("*.ea.com", "accounts.ea.com.evil.org"));
    // Regressions for the clibs/wildcardcmp subsequence-matching bug:
    assert(!openpak_glob("*.ea.com", "themezer.369b61bc4ba6857084011528601a3a1d.r2.cloudflarestorage.com"));
    assert(!openpak_glob("*.ea.com", "www.steamgriddb.com"));
    assert(!openpak_glob("*.ea.com", "cdn2.steamgriddb.com"));
    assert(!openpak_glob("*.ea.com", "storage.googleapis.com"));
    assert(!openpak_glob("*.ea.com", "s3.us-east-1.amazonaws.com"));
    assert(!openpak_glob("*.ea.com", "store.steampowered.com"));
    assert(openpak_glob("*ooba*", "foobar"));
    assert(!strstr(after, "192.168.1.50 example.invalid"));    // parked in default.txt.bak
    assert(strstr(after, "10.0.0.7 *.nintendo.com"));          // our entries written
    assert(strstr(after, "10.0.0.7 nintendo.net"));            // the apex too
    assert(strstr(after, OPENPAK_BEGIN) && strstr(after, OPENPAK_END));
    assert(strcmp(read_all(bak), "192.168.1.50 example.invalid\n") == 0);

    // emummc.txt must have ONLY the clean OpenPak block (no leftover 127.0.0.1 *nintendo.*),
    // with the original HATS file safely preserved in emummc.txt.bak.
    after = read_all(emu);
    assert(!strstr(after, "*nintendo.*") && !strstr(after, "127.0.0.1"));
    assert(strstr(after, "10.0.0.7 *.nintendo.net\n"));
    assert(strstr(after, "145.241.228.207 nncs2-lp1.n.n.srv.nintendo.net\n"));
    assert(strcmp(read_all(emubak), hats) == 0);

    // Enabling twice must replace the block and keep the original .bak untouched.
    assert(openpak_enable("10.0.0.8", err, sizeof(err)));
    after = read_all(file);
    const char *first = strstr(after, OPENPAK_BEGIN);
    assert(first && !strstr(first + 1, OPENPAK_BEGIN));
    assert(strstr(after, "10.0.0.8 *.nintendo.com") && !strstr(after, "10.0.0.7 "));
    assert(strcmp(read_all(bak), "192.168.1.50 example.invalid\n") == 0);
    assert(strcmp(read_all(emubak), hats) == 0);

    assert(openpak_disable(err, sizeof(err)));
    assert(!openpak_enabled());
    assert(read_all(bak) == NULL && read_all(emubak) == NULL);
    after = read_all(file);
    assert(strcmp(after, "192.168.1.50 example.invalid\n") == 0);   // console back to how it was
    assert(strcmp(read_all(emu), hats) == 0);                       // HATS emummc.txt restored verbatim

    // Upgrading from an earlier patcher install (v0.3.40 or older) that edited emummc.txt in place:
    // re-applying strips the legacy block and #openpak-off# markers before saving .bak, and writes
    // a clean OpenPak file.
    {
        const char *legacy =
            "# Block Nintendo Servers\n"
            "127.0.0.1 *nintendo.*\n"
            OPENPAK_DISABLED "95.216.149.205 *ctest.cdn.nintendo.net\n"
            OPENPAK_BEGIN "\n10.0.0.1 *.nintendo.com\n" OPENPAK_END "\n";
        f = fopen(emu, "wb"); fputs(legacy, f); fclose(f);
        remove(file);
        assert(openpak_enable("10.0.0.7", err, sizeof(err)));
        after = read_all(emu);
        assert(!strstr(after, "*nintendo.*") && !strstr(after, OPENPAK_DISABLED));
        assert(strstr(after, "10.0.0.7 *.nintendo.com"));
        const char *saved = read_all(emubak);
        assert(saved && !strstr(saved, OPENPAK_BEGIN) && !strstr(saved, OPENPAK_DISABLED));
        assert(strstr(saved, "127.0.0.1 *nintendo.*\n95.216.149.205 *ctest.cdn.nintendo.net\n"));
        assert(read_all(bak) == NULL);                         // default.txt did not exist before
        assert(openpak_disable(err, sizeof(err)));
        assert(read_all(file) == NULL);
        assert(strcmp(read_all(emu),
                      "# Block Nintendo Servers\n127.0.0.1 *nintendo.*\n"
                      "95.216.149.205 *ctest.cdn.nintendo.net\n") == 0);
    }

    // Direct disable on a legacy in-place file (no .bak) still strips our block and restores lines.
    {
        const char *legacy =
            "192.168.1.50 example.invalid\n"
            OPENPAK_DISABLED "10.9.9.9 accounts.nintendo.com\n"
            OPENPAK_BEGIN "\n10.0.0.7 *.nintendo.com\n" OPENPAK_END "\n";
        f = fopen(file, "wb"); fputs(legacy, f); fclose(f);
        remove(emu);
        assert(openpak_disable(err, sizeof(err)));
        after = read_all(file);
        assert(!strstr(after, OPENPAK_DISABLED) && !strstr(after, OPENPAK_BEGIN));
        assert(strstr(after, "10.9.9.9 accounts.nintendo.com"));
        assert(strstr(after, "192.168.1.50 example.invalid"));
    }

    // Atmosphere checks emummc_<id>.txt before emummc.txt and sysmmc.txt before default.txt:
    // any pre-existing ones are parked in .bak while OpenPak is active and restored on disable.
    {
        char sysf[256], sysbak[280], idf[256], idbak[280];
        snprintf(sysf, sizeof(sysf), "%s/atmosphere/hosts/sysmmc.txt", root);
        snprintf(sysbak, sizeof(sysbak), "%s.bak", sysf);
        snprintf(idf, sizeof(idf), "%s/atmosphere/hosts/emummc_0000.txt", root);
        snprintf(idbak, sizeof(idbak), "%s.bak", idf);
        f = fopen(sysf, "wb"); fputs("127.0.0.1 *nintendo.*\n", f); fclose(f);
        f = fopen(idf, "wb"); fputs("127.0.0.1 *nintendo.*\n127.0.0.1 *nintendowifi.net\n", f); fclose(f);
        remove(file); remove(emu);

        assert(openpak_enable("10.0.0.7", err, sizeof(err)));
        assert(read_all(sysf) == NULL && read_all(idf) == NULL);
        assert(strcmp(read_all(sysbak), "127.0.0.1 *nintendo.*\n") == 0);
        assert(strcmp(read_all(idbak), "127.0.0.1 *nintendo.*\n127.0.0.1 *nintendowifi.net\n") == 0);

        assert(openpak_hosts_match("10.0.0.7"));
        f = fopen(idf, "wb"); fputs("127.0.0.1 *nintendo.*\n", f); fclose(f);
        assert(!openpak_hosts_match("10.0.0.7"));
        // Re-apply keeps the parked backups intact.
        assert(openpak_enable("10.0.0.8", err, sizeof(err)));
        assert(read_all(sysf) == NULL && read_all(idf) == NULL);
        assert(strcmp(read_all(idbak), "127.0.0.1 *nintendo.*\n127.0.0.1 *nintendowifi.net\n") == 0);

        assert(openpak_disable(err, sizeof(err)));
        assert(read_all(sysbak) == NULL && read_all(idbak) == NULL);
        assert(strcmp(read_all(sysf), "127.0.0.1 *nintendo.*\n") == 0);
        assert(strcmp(read_all(idf), "127.0.0.1 *nintendo.*\n127.0.0.1 *nintendowifi.net\n") == 0);
        remove(sysf); remove(idf);
    }

    // A bundle on the SD card replaces the compiled list outright. This is the whole
    // point: adding a forwarder becomes a server deploy, not a new NRO on every SD card.
    {
        assert(openpak_active_policy()->source == OPENPAK_SOURCE_BUILTIN);

        snprintf(dir, sizeof(dir), "%s/switch", root);         mkdir(dir, 0755);
        snprintf(dir, sizeof(dir), "%s/switch/openpak", root); mkdir(dir, 0755);
        char bundle[320];
        snprintf(bundle, sizeof(bundle), "%s/switch/openpak/policy.json", root);

        f = fopen(bundle, "wb");
        fputs("{\"schema_version\":2,\"platform\":\"switch\",\"sequence\":7,"
              "\"required_capabilities\":[\"dns.suffix.v1\",\"dns.exact.v1\",\"dns.override.v1\"],"
              "\"rules\":["
              "{\"action\":\"redirect\",\"match\":{\"suffix\":\".newgame.net\"}},"
              "{\"action\":\"redirect\",\"match\":{\"exact\":\"one.newgame.net\"}},"
              "{\"action\":\"redirect\",\"match\":{\"suffix\":\".apex.net\",\"include_apex\":true}},"
              "{\"action\":\"redirect\",\"match\":{\"exact\":\"nat2.newgame.net\"},"
              "\"destination\":{\"ipv4\":\"203.0.113.9\"}},"
              "{\"action\":\"passthrough\",\"match\":{\"exact\":\"conntest.elsewhere.net\"}}]}", f);
        fclose(f);
        openpak_policy_reload();

        const openpak_policy *pol = openpak_active_policy();
        assert(pol->source == OPENPAK_SOURCE_CACHE);
        assert(pol->sequence == 7);
        assert(pol->count == 5);            // the apex rule emits two lines, passthrough none

        remove(file);
        assert(openpak_enable("10.0.0.7", err, sizeof(err)));
        after = read_all(file);
        assert(strstr(after, "10.0.0.7 *.newgame.net"));        // a family becomes a wildcard
        assert(strstr(after, "10.0.0.7 one.newgame.net"));
        assert(strstr(after, "10.0.0.7 *.apex.net"));
        assert(strstr(after, "10.0.0.7 apex.net"));             // include_apex names the apex too
        assert(strstr(after, "203.0.113.9 nat2.newgame.net"));  // an override keeps its address
        // ...and comes after the wildcard that also matches it: dns_mitm takes the last match.
        assert(strstr(after, "203.0.113.9 nat2.newgame.net") > strstr(after, "10.0.0.7 *.newgame.net"));
        assert(!strstr(after, "conntest"));                     // passthrough is never written
        assert(!strstr(after, "nintendo"));                     // the compiled list is not in use
        assert(openpak_disable(err, sizeof(err)));

        // A bundle needing something this build cannot do is refused whole and reported,
        // rather than applied in part.
        f = fopen(bundle, "wb");
        fputs("{\"schema_version\":2,\"platform\":\"switch\","
              "\"required_capabilities\":[\"service.url.v1\"],"
              "\"rules\":[{\"action\":\"redirect\",\"match\":{\"exact\":\"x.nintendo.net\"}}]}", f);
        fclose(f);
        openpak_policy_reload();
        assert(openpak_active_policy()->source == OPENPAK_SOURCE_BUILTIN);
        assert(strstr(openpak_policy_problem(), "service.url.v1"));

        // So is another console's projection, and a passthrough a redirect would swallow.
        f = fopen(bundle, "wb");
        fputs("{\"schema_version\":2,\"platform\":\"wiiu\",\"rules\":"
              "[{\"action\":\"redirect\",\"match\":{\"exact\":\"x.nintendo.net\"}}]}", f);
        fclose(f);
        openpak_policy_reload();
        assert(openpak_active_policy()->source == OPENPAK_SOURCE_BUILTIN);

        f = fopen(bundle, "wb");
        fputs("{\"schema_version\":2,\"platform\":\"switch\",\"rules\":["
              "{\"action\":\"redirect\",\"match\":{\"suffix\":\".nintendo.net\"}},"
              "{\"action\":\"passthrough\",\"match\":{\"exact\":\"conntest.nintendo.net\"}}]}", f);
        fclose(f);
        openpak_policy_reload();
        assert(openpak_active_policy()->source == OPENPAK_SOURCE_BUILTIN);
        assert(strstr(openpak_policy_problem(), "conntest.nintendo.net"));

        // A bundle large enough to push the hosts file past what Atmosphere loads is
        // refused before any write: ams_mitm would otherwise abort at boot.
        {
            FILE *h = fopen(file, "wb"); fputs("192.168.1.50 example.invalid\n", h); fclose(h);
            f = fopen(bundle, "wb");
            fputs("{\"schema_version\":2,\"platform\":\"switch\",\"rules\":[", f);
            for (int i = 0; i < 450; i++)
                fprintf(f, "%s{\"action\":\"redirect\",\"match\":{\"exact\":"
                        "\"host-%03d.a-very-long-label-to-fill-the-file.another-long-label.nintendo.net\"}}",
                        i ? "," : "", i);
            fputs("]}", f);
            fclose(f);
            openpak_policy_reload();
            assert(openpak_active_policy()->source == OPENPAK_SOURCE_CACHE);
            assert(!openpak_enable("10.0.0.7", err, sizeof(err)));
            assert(strstr(err, "Atmosphere refuses"));
            after = read_all(file);
            assert(!strstr(after, OPENPAK_BEGIN));                          // nothing written
            assert(strstr(after, "192.168.1.50 example.invalid"));
            assert(read_all(bak) == NULL);                                  // no backup created on refusal
        }

        // A bundle that is simply absent is the ordinary state, not a problem to report.
        remove(bundle);
        openpak_policy_reload();
        assert(openpak_active_policy()->source == OPENPAK_SOURCE_BUILTIN);
        assert(openpak_policy_problem()[0] == '\0');
    }

    // A console that had no hosts directory or hosts files before gets /atmosphere/hosts created
    // on enable and neither file left behind on disable.
    remove(file);
    remove(emu);
    snprintf(dir, sizeof(dir), "%s/atmosphere/hosts", root);
    assert(remove(dir) == 0);
    assert(openpak_enable("10.0.0.7", err, sizeof(err)));
    assert(read_all(file) != NULL && read_all(emu) != NULL);
    assert(read_all(bak) == NULL && read_all(emubak) == NULL);
    assert(openpak_disable(err, sizeof(err)));
    assert(read_all(file) == NULL && read_all(emu) == NULL);

    // The browser keeps its own CA bundle; installing and removing it must be as reversible
    // as the host rules, and must clear the stale romfs layout cache both ways.
    {
        char meta[320];
        snprintf(meta, sizeof(meta), "%s/atmosphere/contents/0100000000000803/romfs_metadata.bin", root);
        char dir[320];
        snprintf(dir, sizeof(dir), "%s/atmosphere/contents", root);            mkdir(dir, 0755);
        snprintf(dir, sizeof(dir), "%s/atmosphere/contents/0100000000000803", root); mkdir(dir, 0755);
        FILE *m = fopen(meta, "wb"); fputs("stale", m); fclose(m);

        assert(!openpak_ca_installed());
        assert(openpak_ca_install(err, sizeof(err)) == 6);      // every bundle path the browser may read
        assert(openpak_ca_installed());
        assert(read_all(meta) == NULL);                         // stale cache cleared

        m = fopen(meta, "wb"); fputs("stale", m); fclose(m);
        assert(openpak_ca_remove(err, sizeof(err)) == 6);
        assert(!openpak_ca_installed());
        assert(read_all(meta) == NULL);
    }

    // Target-specific MMC selection: emuMMC-only writes only emummc.txt and leaves sysMMC
    // untouched; switching from Both -> emuMMC-only restores default.txt cleanly.
    {
        openpak_set_mmc_target(OPENPAK_MMC_EMUMMC);
        assert(openpak_enable("10.0.0.7", err, sizeof(err)));
        assert(read_all(emu) != NULL && read_all(file) == NULL);
        assert(openpak_detected_mmc_target() == OPENPAK_MMC_EMUMMC);
        assert(openpak_hosts_match("10.0.0.7"));

        openpak_set_mmc_target(OPENPAK_MMC_SYSMMC);
        assert(openpak_enable("10.0.0.7", err, sizeof(err)));
        assert(read_all(file) != NULL && read_all(emu) == NULL);
        assert(openpak_detected_mmc_target() == OPENPAK_MMC_SYSMMC);
        assert(openpak_hosts_match("10.0.0.7"));

        openpak_set_mmc_target(OPENPAK_MMC_BOTH);
        assert(openpak_disable(err, sizeof(err)));
        assert(read_all(file) == NULL && read_all(emu) == NULL);
    }

    printf("hosts toggle: all checks passed\n");
    return 0;
}
