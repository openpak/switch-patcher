// SPDX-License-Identifier: AGPL-3.0-only
// Console language detection and UI localization for OpenPak Switch Patcher.
// Reads the Nintendo Switch system language via set:sys / set (setGetSystemLanguage +
// setMakeLanguage) and maps all 18 SetLanguage values to 12 language catalogs with an
// English fallback.
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    OPENPAK_LANG_EN = 0,
    OPENPAK_LANG_JA,
    OPENPAK_LANG_FR,
    OPENPAK_LANG_DE,
    OPENPAK_LANG_IT,
    OPENPAK_LANG_ES,
    OPENPAK_LANG_ZH_HANS,
    OPENPAK_LANG_ZH_HANT,
    OPENPAK_LANG_KO,
    OPENPAK_LANG_NL,
    OPENPAK_LANG_PT,
    OPENPAK_LANG_RU,
    OPENPAK_LANG_COUNT,
} openpak_lang;

typedef enum {
    // Header & network list
    STR_NETWORK_SELECTOR = 0,
    STR_ACTIVE,
    STR_EXPERIMENTAL,

    // Footer button hints
    STR_HINT_SELECT,
    STR_HINT_EXIT,
    STR_HINT_DIAGNOSTICS,
    STR_HINT_REBOOT_NOW,
    STR_HINT_LATER,
    STR_HINT_SEND,
    STR_HINT_DONT_SEND,
    STR_HINT_ALWAYS,
    STR_HINT_NEVER,
    STR_HINT_BACK,
    STR_HINT_RETEST,
    STR_HINT_SAVE_REPORT,
    STR_HINT_REPAIR_NET,
    STR_HINT_CONFIRM_REPAIR,
    STR_HINT_CANCEL,
    STR_HINT_USE_BUNDLED,
    STR_HINT_IMPORT_TUNING,
    STR_HINT_HOC_ACCEPT,
    STR_HINT_SYNC_CLOCK,

    // Main screen info & status messages
    STR_CHANGES_AT_BOOT,
    STR_CEILING_SIGNED,
    STR_CEILING_BUILTIN,
    STR_RULES_WITH_REV,
    STR_RULES_NO_REV,
    STR_SOURCE_CACHE,
    STR_SOURCE_ROMFS,
    STR_SOURCE_PROFILE,
    STR_SOURCE_PROFILE_SAVED,
    STR_SOURCE_BUILTIN,
    STR_CHECKING_UPDATES,
    STR_NET_OFFLINE,
    STR_NET_UNREACHABLE,
    STR_REDIRECTS_CHANGED,
    STR_HOC_RECOVERY_FAILED,
    STR_ASSETS_MISSING,
    STR_ASSETS_MISSING_ENABLE,
    STR_UNSUPPORTED_FW_LAUNCH,
    STR_UNSUPPORTED_FW_ENABLE,
    STR_BOOT_PKG_OUTDATED,
    STR_APPLYING_SETUP,
    STR_SETUP_UPDATED,
    STR_SETUP_SELECTED,
    STR_FAILED_PREFIX,
    STR_ERR_CERT_SYS_SETUP,
    STR_LOADER_OVERRIDE,
    STR_ALBUM_NOTE,
    STR_TESTING_NET,
    STR_CLOCK_ALERT,
    STR_CLOCK_SYNCING,
    STR_CLOCK_SYNCED,
    STR_CLOCK_SYNC_FAILED,

    // Problem reports
    STR_REPORT_SAVED,
    STR_REPORT_PROMPT_SEND,
    STR_REPORT_SENDING,
    STR_REPORT_DISCARDED,
    STR_REPORT_DISABLED,
    STR_REPORT_SENT,
    STR_REPORT_NO_NET,
    STR_REPORT_NOT_SENT,

    // Diagnostics screen
    STR_DIAG_TITLE,
    STR_DIAG_VERSION,
    STR_DIAG_CONFIRM_REPAIR,
    STR_DIAG_CONFIRM_BAK,
    STR_DIAG_DISCLAIMER,
    STR_DIAG_REPAIRED,
    STR_DIAG_REPAIR_INCOMPLETE,
    STR_DIAG_SAVED_OK,
    STR_DIAG_SAVE_FAILED,

    // Diagnostics row labels
    STR_DIAG_ROW_HOSTS,
    STR_DIAG_ROW_CERT,
    STR_DIAG_ROW_CLOCK,
    STR_DIAG_ROW_DNS,
    STR_DIAG_ROW_PROFILE,
    STR_DIAG_ROW_AUTH,
    STR_DIAG_ROW_UDP1,
    STR_DIAG_ROW_UDP2,
    STR_DIAG_ROW_MAPPING,
    STR_DIAG_ROW_REBOOT,

    // Diagnostics values
    STR_DIAG_VAL_INACTIVE,
    STR_DIAG_VAL_MATCH,
    STR_DIAG_VAL_CHECK_RULES,
    STR_DIAG_VAL_REQUIRED,
    STR_DIAG_VAL_NO_CHANGES,
    STR_DIAG_VAL_SKIPPED,
    STR_DIAG_VAL_ACTIVE,
    STR_DIAG_VAL_NOT_ACTIVE,
    STR_DIAG_VAL_PROBE_ERROR,
    STR_DIAG_VAL_CLOCK_OK,
    STR_DIAG_VAL_CLOCK_SKEW,
    STR_DIAG_VAL_CLOCK_ERR,
    STR_DIAG_VAL_NET_UNAVAIL,
    STR_DIAG_VAL_DNS_FAILED,
    STR_DIAG_VAL_DNS_SAME,
    STR_DIAG_VAL_DNS_DISTINCT,
    STR_DIAG_VAL_DNS_BLOCKED,
    STR_DIAG_VAL_REACHED,
    STR_DIAG_VAL_UNAVAILABLE,
    STR_DIAG_VAL_NO_REPLY,
    STR_DIAG_VAL_10025_ONLY,
    STR_DIAG_VAL_10125_ONLY,
    STR_DIAG_VAL_BOTH_PORTS,
    STR_DIAG_VAL_VARIES,
    STR_DIAG_VAL_STABLE,
    STR_DIAG_VAL_INCONCLUSIVE,

    // Diagnostics advice
    STR_DIAG_ADV_INACTIVE,
    STR_DIAG_ADV_REBOOT,
    STR_DIAG_ADV_HOSTS,
    STR_DIAG_ADV_CERT_INACTIVE,
    STR_DIAG_ADV_CERT_ERR,
    STR_DIAG_ADV_CLOCK,
    STR_DIAG_ADV_OFFLINE,
    STR_DIAG_ADV_DNS,
    STR_DIAG_ADV_SERVICES,
    STR_DIAG_ADV_UDP_ERR,
    STR_DIAG_ADV_UDP_MISS,
    STR_DIAG_ADV_NAT,
    STR_DIAG_ADV_PASS,

    // HOC first-use warning
    STR_HOC_WARN_TITLE,
    STR_HOC_WARN_L1,
    STR_HOC_WARN_L2,
    STR_HOC_WARN_L3,
    STR_HOC_WARN_L4,
    STR_HOC_WARN_L5,
    STR_HOC_WARN_L6,

    // HOC tuning import preview
    STR_HOC_IMP_TITLE,
    STR_HOC_IMP_DIFF,
    STR_HOC_IMP_ROW1,
    STR_HOC_IMP_ROW2,
    STR_HOC_IMP_DEFAULTS,
    STR_HOC_IMP_RISK,
    STR_HOC_IMP_UNAVAIL,
    STR_HOC_IMP_LIMITS,
    STR_HOC_IMP_UNKNOWN,
    STR_HOC_IMP_PRESERVED,

    // Software keyboard
    STR_SWKBD_HEADER,
    STR_SWKBD_SUBTEXT,

    STR_COUNT,
} openpak_str_id;

// Detects the Switch system language and records its LanguageCode for shared-font lookup.
// Falls back to English if the settings service is unavailable or returns an unknown code.
void openpak_i18n_init(void);

// Current active language and raw Switch LanguageCode (0 if unset/unavailable).
openpak_lang openpak_i18n_lang(void);
uint64_t openpak_i18n_language_code(void);
const char *openpak_i18n_lang_tag(openpak_lang lang);

// Override active language (used by host tests). Out-of-range values fall back to English.
void openpak_i18n_set(openpak_lang lang);

// Pure mapping helpers (also unit-tested on the host).
// set_lang corresponds to libnx's SetLanguage enum (0..17).
openpak_lang openpak_lang_from_set_language(int set_lang);
// lang_code is the NUL-padded ASCII BCP-47 string stored in a little-endian u64 by HOS.
openpak_lang openpak_lang_from_code(uint64_t lang_code);

// Lookup string in the current language (or a specific language), falling back to English.
const char *openpak_tr(openpak_str_id id);
const char *openpak_tr_for(openpak_lang lang, openpak_str_id id);
bool openpak_tr_has(openpak_lang lang, openpak_str_id id);
