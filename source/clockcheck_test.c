// SPDX-License-Identifier: AGPL-3.0-only
#ifndef OPENPAK_HOST_TEST
#define OPENPAK_HOST_TEST
#endif
#include "clockcheck.c"

#include <assert.h>
#include <sys/wait.h>

static void build_sntp_reply(uint8_t pkt[48], uint8_t li, uint8_t mode, uint8_t stratum,
                             uint64_t unix_sec, uint32_t frac) {
    memset(pkt, 0, 48);
    pkt[0] = (uint8_t)((li << 6) | (4u << 3) | (mode & 0x7u));
    pkt[1] = stratum;
    uint32_t ntp_sec = (uint32_t)(unix_sec + NTP_UNIX_EPOCH_OFFSET);
    pkt[40] = (uint8_t)(ntp_sec >> 24);
    pkt[41] = (uint8_t)(ntp_sec >> 16);
    pkt[42] = (uint8_t)(ntp_sec >> 8);
    pkt[43] = (uint8_t)(ntp_sec);
    pkt[44] = (uint8_t)(frac >> 24);
    pkt[45] = (uint8_t)(frac >> 16);
    pkt[46] = (uint8_t)(frac >> 8);
    pkt[47] = (uint8_t)(frac);
}

int main(void) {
    // 1. SNTP parsing tests
    uint8_t pkt[48];
    uint64_t utc = 0;
    const uint64_t sample_utc = 1798626238ULL; // 2026-12-30 10:23:58 UTC

    build_sntp_reply(pkt, 0, 4, 2, sample_utc, 0);
    assert(openpak_clock_parse_sntp(pkt, sizeof(pkt), &utc) && utc == sample_utc);

    // Rounding up when fractional part >= 0.5s
    build_sntp_reply(pkt, 0, 4, 2, sample_utc, 0x80000000u);
    assert(openpak_clock_parse_sntp(pkt, sizeof(pkt), &utc) && utc == sample_utc + 1);

    // Reject Kiss-o'-Death (stratum 0), stratum 16, LI=3 (alarm), wrong mode, short packet, old year
    build_sntp_reply(pkt, 0, 4, 0, sample_utc, 0);
    assert(!openpak_clock_parse_sntp(pkt, sizeof(pkt), &utc));
    build_sntp_reply(pkt, 0, 4, 16, sample_utc, 0);
    assert(!openpak_clock_parse_sntp(pkt, sizeof(pkt), &utc));
    build_sntp_reply(pkt, 3, 4, 2, sample_utc, 0);
    assert(!openpak_clock_parse_sntp(pkt, sizeof(pkt), &utc));
    build_sntp_reply(pkt, 0, 3, 2, sample_utc, 0);
    assert(!openpak_clock_parse_sntp(pkt, sizeof(pkt), &utc));
    build_sntp_reply(pkt, 0, 4, 2, sample_utc, 0);
    assert(!openpak_clock_parse_sntp(pkt, 47, &utc));
    build_sntp_reply(pkt, 0, 4, 2, 1600000000ULL, 0); // 2020 -> below minimum valid UTC
    assert(!openpak_clock_parse_sntp(pkt, sizeof(pkt), &utc));

    // One source, two names for the same address, or conflicting times must fail.
    const clock_sample prior[] = {{1, sample_utc + 900}, {2, sample_utc}};
    const clock_sample latest = {3, sample_utc + 3};
    assert(!corroborated(prior, 0, latest));
    assert(!corroborated(prior, 1, latest));
    assert(!corroborated(prior, 2, (clock_sample){2, sample_utc}));
    assert(!corroborated(prior, 2, (clock_sample){3, sample_utc + 4}));
    assert(corroborated(prior, 2, latest));

    // 3. Classification tests
    openpak_clock_status st = {0};
    st.online = true;
    st.has_user_clock = true;
    st.has_net_clock = true;
    st.net_clock_accurate = true;
    st.has_remote_utc = true;
    st.remote_utc = sample_utc;
    st.user_utc = sample_utc - 45;
    st.net_utc = sample_utc + 30;
    openpak_clock_classify(&st);
    assert(st.state == OPENPAK_CLOCK_OK);
    assert(st.user_skew_sec == -45 && st.net_skew_sec == 30 && st.max_skew_sec == -45);

    // User clock off by 3 days behind -> out of sync
    st.user_utc = sample_utc - 3 * 86400ULL;
    st.net_utc = sample_utc;
    openpak_clock_classify(&st);
    assert(st.state == OPENPAK_CLOCK_OUT_OF_SYNC);
    assert(st.max_skew_sec == -3 * 86400LL);
    char skew_buf[64];
    assert(strcmp(openpak_clock_format_skew(&st, skew_buf, sizeof(skew_buf)), "3 days behind") == 0);

    // Network clock off by 2 hours ahead while user clock is right -> out of sync
    st.user_utc = sample_utc;
    st.net_utc = sample_utc + 7200;
    openpak_clock_classify(&st);
    assert(st.state == OPENPAK_CLOCK_OUT_OF_SYNC);
    assert(st.max_skew_sec == 7200);
    assert(strcmp(openpak_clock_format_skew(&st, skew_buf, sizeof(skew_buf)), "2 hours ahead") == 0);

    // Network clock unset / inaccurate -> out of sync even when user clock matches
    st.net_utc = sample_utc;
    st.net_clock_accurate = false;
    openpak_clock_classify(&st);
    assert(st.state == OPENPAK_CLOCK_OUT_OF_SYNC);
    assert(strcmp(openpak_clock_format_skew(&st, skew_buf, sizeof(skew_buf)), "network clock not set") == 0);

    // Offline with plausible clocks -> OFFLINE
    memset(&st, 0, sizeof(st));
    st.online = false;
    st.has_user_clock = true;
    st.has_net_clock = true;
    st.net_clock_accurate = true;
    st.user_utc = sample_utc;
    st.net_utc = sample_utc;
    openpak_clock_classify(&st);
    assert(st.state == OPENPAK_CLOCK_OFFLINE);

    // Offline with user/network mismatch -> OUT_OF_SYNC
    st.user_utc = sample_utc - 600;
    openpak_clock_classify(&st);
    assert(st.state == OPENPAK_CLOCK_OUT_OF_SYNC);
    assert(strcmp(openpak_clock_format_skew(&st, skew_buf, sizeof(skew_buf)), "10 min behind") == 0);

    // Offline with pre-2026 clock -> OUT_OF_SYNC
    st.user_utc = 1577836800ULL; // 2020-01-01
    st.net_utc = 1577836800ULL;
    openpak_clock_classify(&st);
    assert(st.state == OPENPAK_CLOCK_OUT_OF_SYNC);
    assert(strcmp(openpak_clock_format_skew(&st, skew_buf, sizeof(skew_buf)), "date is in the past") == 0);

    // Online but remote probe failed and local clocks look plausible -> CHECK_FAILED
    memset(&st, 0, sizeof(st));
    st.online = true;
    st.has_user_clock = true;
    st.has_net_clock = true;
    st.net_clock_accurate = true;
    st.user_utc = sample_utc;
    st.net_utc = sample_utc;
    openpak_clock_classify(&st);
    assert(st.state == OPENPAK_CLOCK_CHECK_FAILED);

    // 4. Loopback UDP SNTP socket round-trip test
    int sfd = socket(AF_INET, SOCK_DGRAM, 0);
    assert(sfd >= 0);
    struct sockaddr_in saddr = {.sin_family = AF_INET, .sin_port = 0};
    saddr.sin_addr.s_addr = inet_addr("127.0.0.1");
    assert(bind(sfd, (struct sockaddr *)&saddr, sizeof(saddr)) == 0);
    socklen_t slen = sizeof(saddr);
    assert(getsockname(sfd, (struct sockaddr *)&saddr, &slen) == 0);

    for (int mismatch = 0; mismatch <= 1; ++mismatch) {
        pid_t pid = fork();
        assert(pid >= 0);
        if (pid == 0) {
            alarm(5);
            uint8_t req[64];
            struct sockaddr_in cli = {0};
            socklen_t clen = sizeof(cli);
            ssize_t n = recvfrom(sfd, req, sizeof(req), 0, (struct sockaddr *)&cli, &clen);
            assert(n == 48 && (req[0] & 0x7u) == 3);
            uint8_t reply[48];
            build_sntp_reply(reply, 0, 4, 1, sample_utc, 0);
            memcpy(reply + 24, req + 40, 8);
            if (mismatch) reply[24] ^= 1;
            assert(sendto(sfd, reply, sizeof(reply), 0, (struct sockaddr *)&cli, clen) == 48);
            _exit(0);
        }
        uint64_t got_utc = 0;
        assert(query_sntp_addr(&saddr, 1500, &got_utc) == !mismatch);
        assert(got_utc == (mismatch ? 0 : sample_utc));
        int wstatus = 0;
        assert(waitpid(pid, &wstatus, 0) == pid && wstatus == 0);
    }
    close(sfd);

    puts("clockcheck tests passed");
    return 0;
}
