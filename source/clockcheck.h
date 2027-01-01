// SPDX-License-Identifier: AGPL-3.0-only
// Console clock skew detection and SNTP clock synchronization for OpenPak Switch Patcher.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Maximum allowed skew between the Switch clocks and real UTC time before flagging out-of-sync.
#define OPENPAK_CLOCK_MAX_SKEW_SEC 120LL

// Sanity bounds for accepted network timestamps (2026-01-01 .. 2100-01-01 UTC).
#define OPENPAK_CLOCK_MIN_VALID_UTC 1767225600ULL
#define OPENPAK_CLOCK_MAX_VALID_UTC 4102444800ULL

typedef enum {
    OPENPAK_CLOCK_UNKNOWN = 0,     // Not checked yet
    OPENPAK_CLOCK_OK = 1,          // Both user and network clocks are within threshold
    OPENPAK_CLOCK_OUT_OF_SYNC = 2, // Skew exceeds threshold, network clock unset/inaccurate, or pre-2026
    OPENPAK_CLOCK_CHECK_FAILED = 3,// Online, but no matching time samples (or local read failed)
    OPENPAK_CLOCK_OFFLINE = 4,     // Offline and local clocks look internally plausible
} openpak_clock_state;

typedef struct {
    openpak_clock_state state;
    bool online;
    bool has_user_clock;
    bool has_net_clock;
    bool net_clock_accurate;
    bool has_remote_utc;
    uint64_t user_utc;
    uint64_t net_utc;
    uint64_t remote_utc;
    int64_t user_skew_sec; // user_utc - remote_utc (0 if unknown)
    int64_t net_skew_sec;  // net_utc - remote_utc (0 if unknown)
    int64_t max_skew_sec;  // largest magnitude signed skew (negative = behind, positive = ahead)
} openpak_clock_status;

// Pure helpers (unit-tested on host without a Switch).
bool openpak_clock_parse_sntp(const uint8_t *pkt, size_t len, uint64_t *out_utc);
void openpak_clock_classify(openpak_clock_status *st);
// Formats a concise human-readable skew detail (e.g. "3 days behind", "2 hours ahead",
// "network clock not set") for on-screen display. Returns out.
const char *openpak_clock_format_skew(const openpak_clock_status *st, char *out, size_t cap);

// Network UTC probe (caller must already have sockets initialized on Switch).
bool openpak_clock_fetch_utc_sockets_up(uint64_t *out_utc);

// Local Switch clock read + optional network check.
// openpak_clock_check_sockets_up() assumes sockets are already initialized when online == true.
void openpak_clock_check_sockets_up(openpak_clock_status *out, bool online);
// Self-contained check that initializes and tears down Switch sockets as needed.
void openpak_clock_check(openpak_clock_status *out);

// Fetches current UTC time and updates both NetworkSystemClock (time:s) and LocalSystemClock
// (time:a) on the Switch, then verifies both clocks are in sync.
// Returns true on success; on failure writes a plain-language reason to err.
bool openpak_clock_sync(openpak_clock_status *out, char *err, size_t errlen);
