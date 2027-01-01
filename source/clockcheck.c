// SPDX-License-Identifier: AGPL-3.0-only
#include "clockcheck.h"

#include <arpa/inet.h>
#include <netdb.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#ifndef OPENPAK_HOST_TEST
#include "netfetch.h"
#include <switch.h>
#endif

#define NTP_UNIX_EPOCH_OFFSET 2208988800ULL

static int64_t abs_i64(int64_t v) {
    return v < 0 ? -v : v;
}

static bool valid_remote_utc(uint64_t ts) {
    return ts >= OPENPAK_CLOCK_MIN_VALID_UTC && ts < OPENPAK_CLOCK_MAX_VALID_UTC;
}

bool openpak_clock_parse_sntp(const uint8_t *pkt, size_t len, uint64_t *out_utc) {
    if (!pkt || !out_utc || len < 48)
        return false;
    uint8_t li = (pkt[0] >> 6) & 0x3u;
    uint8_t version = (pkt[0] >> 3) & 7;
    uint8_t mode = pkt[0] & 0x7u;
    uint8_t stratum = pkt[1];
    // Reject unsynchronized alarm (LI=3), non-server packets (mode!=4), Kiss-o'-Death (stratum=0),
    // and invalid strata (>15).
    if ((version != 3 && version != 4) || li == 3 || mode != 4 || stratum == 0 || stratum > 15)
        return false;
    uint32_t sec = ((uint32_t)pkt[40] << 24) | ((uint32_t)pkt[41] << 16) |
                   ((uint32_t)pkt[42] << 8) | (uint32_t)pkt[43];
    uint32_t frac = ((uint32_t)pkt[44] << 24) | ((uint32_t)pkt[45] << 16) |
                    ((uint32_t)pkt[46] << 8) | (uint32_t)pkt[47];
    if ((uint64_t)sec < NTP_UNIX_EPOCH_OFFSET)
        return false;
    uint64_t utc = (uint64_t)sec - NTP_UNIX_EPOCH_OFFSET;
    if (frac >= 0x80000000u)
        utc += 1;
    if (!valid_remote_utc(utc))
        return false;
    *out_utc = utc;
    return true;
}

void openpak_clock_classify(openpak_clock_status *st) {
    if (!st)
        return;
    st->user_skew_sec = 0;
    st->net_skew_sec = 0;
    st->max_skew_sec = 0;

    if (!st->has_user_clock && !st->has_net_clock) {
        st->state = OPENPAK_CLOCK_CHECK_FAILED;
        return;
    }

    if (st->has_remote_utc && valid_remote_utc(st->remote_utc)) {
        bool out_of_sync = false;
        int64_t worst = 0;
        if (st->has_user_clock) {
            st->user_skew_sec = (int64_t)st->user_utc - (int64_t)st->remote_utc;
            if (abs_i64(st->user_skew_sec) > OPENPAK_CLOCK_MAX_SKEW_SEC)
                out_of_sync = true;
            worst = st->user_skew_sec;
        } else {
            out_of_sync = true;
        }
        if (st->has_net_clock) {
            st->net_skew_sec = (int64_t)st->net_utc - (int64_t)st->remote_utc;
            if (abs_i64(st->net_skew_sec) > OPENPAK_CLOCK_MAX_SKEW_SEC)
                out_of_sync = true;
            if (abs_i64(st->net_skew_sec) > abs_i64(worst))
                worst = st->net_skew_sec;
        } else {
            out_of_sync = true;
        }
        if (!st->net_clock_accurate)
            out_of_sync = true;

        st->max_skew_sec = worst;
        st->state = out_of_sync ? OPENPAK_CLOCK_OUT_OF_SYNC : OPENPAK_CLOCK_OK;
        return;
    }

    // No remote reference available (offline or probe failed).
    // Still flag clear local clock defects so players get warned even without remote time.
    bool local_bad = false;
    if (!st->has_net_clock || !st->net_clock_accurate) {
        local_bad = true;
    } else if (st->has_user_clock && st->has_net_clock) {
        int64_t diff = (int64_t)st->user_utc - (int64_t)st->net_utc;
        if (abs_i64(diff) > OPENPAK_CLOCK_MAX_SKEW_SEC) {
            local_bad = true;
            st->max_skew_sec = diff;
        }
    }
    if ((st->has_user_clock && st->user_utc < OPENPAK_CLOCK_MIN_VALID_UTC) ||
        (st->has_net_clock && st->net_utc < OPENPAK_CLOCK_MIN_VALID_UTC)) {
        local_bad = true;
    }

    if (local_bad) {
        st->state = OPENPAK_CLOCK_OUT_OF_SYNC;
    } else if (!st->online) {
        st->state = OPENPAK_CLOCK_OFFLINE;
    } else {
        st->state = OPENPAK_CLOCK_CHECK_FAILED;
    }
}

const char *openpak_clock_format_skew(const openpak_clock_status *st, char *out, size_t cap) {
    if (!out || cap == 0)
        return "";
    out[0] = '\0';
    if (!st)
        return out;

    if (!st->has_net_clock || !st->net_clock_accurate) {
        if (!st->has_remote_utc || abs_i64(st->max_skew_sec) <= OPENPAK_CLOCK_MAX_SKEW_SEC) {
            snprintf(out, cap, "network clock not set");
            return out;
        }
    }

    int64_t skew = st->max_skew_sec;
    if (skew == 0) {
        if ((st->has_user_clock && st->user_utc < OPENPAK_CLOCK_MIN_VALID_UTC) ||
            (st->has_net_clock && st->net_utc < OPENPAK_CLOCK_MIN_VALID_UTC)) {
            snprintf(out, cap, "date is in the past");
        } else {
            snprintf(out, cap, "clock mismatch");
        }
        return out;
    }

    const char *dir = skew < 0 ? "behind" : "ahead";
    uint64_t mag = (uint64_t)abs_i64(skew);
    if (mag >= 365ULL * 86400ULL) {
        unsigned long long yrs = (unsigned long long)((mag + 182ULL * 86400ULL) / (365ULL * 86400ULL));
        snprintf(out, cap, "%llu %s %s", yrs, yrs == 1 ? "year" : "years", dir);
    } else if (mag >= 86400ULL) {
        unsigned long long days = (unsigned long long)((mag + 43200ULL) / 86400ULL);
        snprintf(out, cap, "%llu %s %s", days, days == 1 ? "day" : "days", dir);
    } else if (mag >= 3600ULL) {
        unsigned long long hrs = (unsigned long long)((mag + 1800ULL) / 3600ULL);
        snprintf(out, cap, "%llu %s %s", hrs, hrs == 1 ? "hour" : "hours", dir);
    } else {
        unsigned long long mins = (unsigned long long)((mag + 30ULL) / 60ULL);
        if (mins < 1) mins = 1;
        snprintf(out, cap, "%llu min %s", mins, dir);
    }
    return out;
}

static bool query_sntp_addr(const struct sockaddr_in *dst, int timeout_ms, uint64_t *out_utc) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0)
        return false;

    uint8_t req[48] = {0};
    req[0] = 0x1B; // LI=0, VN=3, Mode=3 (client)

    // Servers echo the client transmit field in the originate timestamp.
    // Bind replies to this probe even if the console clock is unset.
#ifdef OPENPAK_HOST_TEST
    if (getentropy(req + 40, 8) != 0) {
        close(fd);
        return false;
    }
#else
    randomGet(req + 40, 8);
#endif
    bool ok = false;
    if (sendto(fd, req, sizeof(req), 0, (const struct sockaddr *)dst, sizeof(*dst)) == (ssize_t)sizeof(req)) {
        struct pollfd p = {.fd = fd, .events = POLLIN};
        if (poll(&p, 1, timeout_ms) > 0 && (p.revents & POLLIN)) {
            uint8_t resp[64];
            struct sockaddr_in src = {0};
            socklen_t slen = sizeof(src);
            ssize_t n = recvfrom(fd, resp, sizeof(resp), 0, (struct sockaddr *)&src, &slen);
            if (n >= 48 && src.sin_addr.s_addr == dst->sin_addr.s_addr && src.sin_port == dst->sin_port &&
                memcmp(resp + 24, req + 40, 8) == 0) {
                ok = openpak_clock_parse_sntp(resp, (size_t)n, out_utc);
            }
        }
    }
    close(fd);
    return ok;
}

typedef struct {
    uint32_t address;
    uint64_t utc;
} clock_sample;

static bool corroborated(const clock_sample *prior, size_t count, clock_sample latest) {
    for (size_t i = 0; i < count; ++i) {
        if (prior[i].address != latest.address &&
            abs_i64((int64_t)prior[i].utc - (int64_t)latest.utc) <= 3)
            return true;
    }
    return false;
}

bool openpak_clock_fetch_utc_sockets_up(uint64_t *out_utc) {
    if (!out_utc) return false;
    static const char *const hosts[] = {"time.cloudflare.com", "time.google.com", "pool.ntp.org"};
    clock_sample samples[sizeof(hosts) / sizeof(hosts[0])];
    size_t count = 0;
    for (size_t i = 0; i < sizeof(hosts) / sizeof(hosts[0]); ++i) {
        struct addrinfo hints = {.ai_family = AF_INET, .ai_socktype = SOCK_DGRAM}, *list = NULL;
        if (getaddrinfo(hosts[i], NULL, &hints, &list) != 0 || !list) continue;
        struct sockaddr_in dst = *(const struct sockaddr_in *)list->ai_addr;
        freeaddrinfo(list);
        dst.sin_port = htons(123);
        clock_sample sample = {.address = dst.sin_addr.s_addr};
        if (!query_sntp_addr(&dst, 1000, &sample.utc)) continue;
        if (corroborated(samples, count, sample)) {
            *out_utc = sample.utc;
            return true;
        }
        samples[count++] = sample;
    }
    return false;
}

#ifndef OPENPAK_HOST_TEST
static void read_local_clocks(openpak_clock_status *st) {
    u64 user_ts = 0, net_ts = 0;
    st->has_user_clock = R_SUCCEEDED(timeGetCurrentTime(TimeType_UserSystemClock, &user_ts));
    st->user_utc = st->has_user_clock ? (uint64_t)user_ts : 0;

    st->has_net_clock = R_SUCCEEDED(timeGetCurrentTime(TimeType_NetworkSystemClock, &net_ts));
    st->net_utc = st->has_net_clock ? (uint64_t)net_ts : 0;

    // Default to accurate if we cannot query cmd 200 (forward safety); only mark inaccurate
    // when NetworkSystemClock failed to read or cmd 200 explicitly reports false.
    st->net_clock_accurate = st->has_net_clock;
    if (st->has_net_clock) {
        Service *tsrv = timeGetServiceSession();
        if (tsrv && serviceIsActive(tsrv)) {
            u8 sufficient = 1;
            if (R_SUCCEEDED(serviceDispatchOut(tsrv, 200, sufficient)))
                st->net_clock_accurate = (sufficient != 0);
        }
    }
}

static Result set_clock_via_service(const char *svc_name, u32 get_clock_cmd, u64 posix_time) {
    Service time_srv = {0};
    Result rc = smGetService(&time_srv, svc_name);
    if (R_FAILED(rc))
        return rc;
    Service clk_srv = {0};
    rc = serviceDispatch(&time_srv, get_clock_cmd,
                         .out_num_objects = 1,
                         .out_objects = &clk_srv);
    if (R_SUCCEEDED(rc)) {
        rc = serviceDispatchIn(&clk_srv, 1, posix_time); // ISystemClock::SetCurrentTime
        serviceClose(&clk_srv);
    }
    serviceClose(&time_srv);
    return rc;
}

void openpak_clock_check_sockets_up(openpak_clock_status *out, bool online) {
    if (!out)
        return;
    memset(out, 0, sizeof(*out));
    out->online = online;
    read_local_clocks(out);
    if (online) {
        uint64_t remote = 0;
        if (openpak_clock_fetch_utc_sockets_up(&remote)) {
            out->has_remote_utc = true;
            out->remote_utc = remote;
        }
    }
    openpak_clock_classify(out);
}

void openpak_clock_check(openpak_clock_status *out) {
    if (!out)
        return;
    bool online = openpak_connected();
    if (online && R_SUCCEEDED(socketInitializeDefault())) {
        openpak_clock_check_sockets_up(out, true);
        socketExit();
    } else {
        openpak_clock_check_sockets_up(out, false);
    }
}

bool openpak_clock_sync(openpak_clock_status *out, char *err, size_t errlen) {
    if (err && errlen > 0)
        err[0] = '\0';
    if (!openpak_connected()) {
        if (err && errlen > 0)
            snprintf(err, errlen, "Connect to the internet first to sync your clock.");
        return false;
    }
    if (R_FAILED(socketInitializeDefault())) {
        if (err && errlen > 0)
            snprintf(err, errlen, "Could not initialize network sockets.");
        return false;
    }
    uint64_t remote = 0;
    bool fetched = openpak_clock_fetch_utc_sockets_up(&remote);
    socketExit();
    if (!fetched || !valid_remote_utc(remote)) {
        if (err && errlen > 0)
            snprintf(err, errlen, "Two time servers could not confirm the time. No clocks were changed. Try another network or use System Settings.");
        return false;
    }

    // Update NetworkSystemClock via time:s (cmd 1) and LocalSystemClock via time:a (cmd 4)
    // so both clocks stay synced regardless of whether automatic clock correction is on or off.
    Result rc_net = set_clock_via_service("time:s", 1, (u64)remote);
    Result rc_loc = set_clock_via_service("time:a", 4, (u64)remote);

    openpak_clock_status verify = {0};
    verify.online = true;
    read_local_clocks(&verify);
    verify.has_remote_utc = true;
    verify.remote_utc = remote;
    openpak_clock_classify(&verify);
    if (out)
        *out = verify;

    if (R_FAILED(rc_net) && R_FAILED(rc_loc)) {
        if (err && errlen > 0) {
            snprintf(err, errlen,
                     "Permission denied (open Switch Patcher from the HOME menu, or enable "
                     "Synchronize Clock via Internet in System Settings).");
        }
        return false;
    }
    if (verify.state != OPENPAK_CLOCK_OK) {
        if (err && errlen > 0) {
            snprintf(err, errlen,
                     "Clock partially updated (net=0x%x, local=0x%x). Enable Synchronize Clock via Internet in System Settings.",
                     rc_net, rc_loc);
        }
        return false;
    }
    return true;
}
#else
void openpak_clock_check_sockets_up(openpak_clock_status *out, bool online) {
    if (!out)
        return;
    memset(out, 0, sizeof(*out));
    out->online = online;
    time_t now = time(NULL);
    if (now > 0) {
        out->has_user_clock = true;
        out->has_net_clock = true;
        out->net_clock_accurate = true;
        out->user_utc = (uint64_t)now;
        out->net_utc = (uint64_t)now;
    }
    if (online) {
        uint64_t remote = 0;
        if (openpak_clock_fetch_utc_sockets_up(&remote)) {
            out->has_remote_utc = true;
            out->remote_utc = remote;
        }
    }
    openpak_clock_classify(out);
}

void openpak_clock_check(openpak_clock_status *out) {
    openpak_clock_check_sockets_up(out, false);
}

bool openpak_clock_sync(openpak_clock_status *out, char *err, size_t errlen) {
    (void)out;
    if (err && errlen > 0)
        snprintf(err, errlen, "unsupported on host");
    return false;
}
#endif
