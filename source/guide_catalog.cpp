#include "guide_catalog.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>

#include <curl/curl.h>

#ifdef __SWITCH__
#include <switch.h>
#endif

namespace openpak::patcher {

std::mutex& networkMutex() {
    static std::mutex mu;
    return mu;
}

namespace {

constexpr const char* kGuidesBaseUrl = "https://openpak.org/media/guides";
constexpr const char* kSdGuidesDir   = "/switch/openpak/guides";

bool fileExistsNonEmpty(const std::string& path) {
    struct stat st{};
    return stat(path.c_str(), &st) == 0 && st.st_size > 1024;
}

bool srtExists(const std::string& path) {
    struct stat st{};
    return stat(path.c_str(), &st) == 0 && st.st_size > 16;
}

void ensureDir(const std::string& dir) {
    mkdir("/switch", 0777);
    mkdir("/switch/openpak", 0777);
    mkdir(kSdGuidesDir, 0777);
    mkdir(dir.c_str(), 0777);
}

std::string toLowerCopy(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

struct CurlWriteCtx {
    FILE* fp = nullptr;
    size_t written = 0;
    size_t cap = 0;
    std::function<void(size_t, size_t)> progress_cb;
    size_t total_expected = 0;
};

size_t writeCb(void* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* ctx = static_cast<CurlWriteCtx*>(userdata);
    size_t bytes = size * nmemb;
    if (!ctx->fp || ctx->written + bytes > ctx->cap) return 0;
    size_t got = std::fwrite(ptr, 1, bytes, ctx->fp);
    ctx->written += got;
    if (ctx->progress_cb) ctx->progress_cb(ctx->written, ctx->total_expected);
    return got;
}

int xferInfoCb(void* clientp, curl_off_t dltotal, curl_off_t dlnow, curl_off_t, curl_off_t) {
    auto* ctx = static_cast<CurlWriteCtx*>(clientp);
    if (dltotal > 0) ctx->total_expected = static_cast<size_t>(dltotal);
    if (ctx->progress_cb && dlnow > 0) {
        ctx->progress_cb(static_cast<size_t>(dlnow), ctx->total_expected);
    }
    return 0;
}

long downloadToFile(
    const std::string& url,
    const std::string& dest_path,
    size_t max_bytes,
    std::string& out_error,
    std::function<void(size_t, size_t)> progress_cb) {
    std::lock_guard<std::mutex> net_lk(networkMutex());
#ifdef __SWITCH__
    bool sock_up = R_SUCCEEDED(socketInitializeDefault());
    if (!sock_up) {
        out_error = "Could not initialize network sockets";
        return 0;
    }
#endif
    curl_global_init(CURL_GLOBAL_DEFAULT);

    std::string tmp_path = dest_path + ".tmp";
    FILE* fp = std::fopen(tmp_path.c_str(), "wb");
    if (!fp) {
        curl_global_cleanup();
#ifdef __SWITCH__
        socketExit();
#endif
        out_error = "Could not open SD card file for writing";
        return 0;
    }

    CURL* curl = curl_easy_init();
    if (!curl) {
        std::fclose(fp);
        std::remove(tmp_path.c_str());
        curl_global_cleanup();
#ifdef __SWITCH__
        socketExit();
#endif
        out_error = "Network client initialization failed";
        return 0;
    }

    CurlWriteCtx ctx{};
    ctx.fp = fp;
    ctx.cap = max_bytes;
    ctx.progress_cb = std::move(progress_cb);

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 3L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "OpenPak-Switch-Patcher");
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeCb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &ctx);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, xferInfoCb);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &ctx);
    // Trust Switch/bundled CA (openpak.org is served over standard public HTTPS)
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);

    CURLcode res = curl_easy_perform(curl);
    long http_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
    curl_easy_cleanup(curl);
    std::fclose(fp);
    curl_global_cleanup();
#ifdef __SWITCH__
    socketExit();
#endif

    if (res != CURLE_OK || http_code != 200 || ctx.written == 0) {
        std::remove(tmp_path.c_str());
        if (res != CURLE_OK) {
            out_error = std::string("Download failed: ") + curl_easy_strerror(res);
        } else {
            out_error = "Server returned HTTP " + std::to_string(http_code);
        }
        return http_code;
    }

    std::remove(dest_path.c_str());
    if (std::rename(tmp_path.c_str(), dest_path.c_str()) != 0) {
        std::remove(tmp_path.c_str());
        out_error = "Could not finalize downloaded video on SD card";
        return 0;
    }
    return 200;
}

} // namespace

const std::vector<GuideEntry>& allGuides() {
    static const std::vector<GuideEntry> kGuides = {
        {
            "04-fix-2123-0011",
            "Fix Connection / Certificate Errors (2123-0011)",
            "Network & Certs",
            "Fixes SSL certificate trust errors, inactive certificate overlay, or mismatched hosts rules.",
            "1. Re-run Setup Wizard and select OpenPak to re-install the certificate & hosts rules.\n"
            "2. Reboot through Hekate's OpenPak entry (not fusee.bin directly if another config overrides it).\n"
            "3. Verify Diagnostics shows Certificate = Active and Hosts = Match."
        },
        {
            "03-fix-unknown-package3",
            "Fix \"Unknown package3\" or Outdated Boot Package",
            "Boot & Atmosphere",
            "Fixes custom or outdated Atmosphere installs and mismatched OpenPak boot packages.",
            "1. Connect your SD card to a PC and run OpenPak SD Tool (recommended — backs up your SD card first) or install official Atmosphere 1.12.3 (5a18bc2f0) and Hekate 6.5.6.\n"
            "2. Re-open Switch Patcher and apply OpenPak again so package3-openpak is rebuilt.\n"
            "3. Reboot your Switch."
        },
        {
            "02-update-firmware-atmosphere",
            "Update Switch Firmware & Atmosphere Safely",
            "Firmware",
            "How to update to a supported Switch firmware (23.0.0, 23.0.1, 23.5.0, or 23.6.0) without breaking OpenPak.",
            "1. Select Nintendo in Setup Wizard first if updating to a brand-new firmware.\n"
            "2. Install official Atmosphere 1.12.3 (5a18bc2f0) and Hekate 6.5.6.\n"
            "3. Update firmware with Daybreak, then re-apply OpenPak in Setup Wizard."
        },
        {
            "05-link-account-2810-1224",
            "Link Your OpenPak Account (Fix 2810-1224)",
            "Account",
            "How to link your Switch user profile to OpenPak and resolve account sign-in errors.",
            "1. Confirm Diagnostics shows Hosts = Match and Certificate = Active.\n"
            "2. Open Switch System Settings -> Users -> Link a Nintendo Account.\n"
            "3. Sign in with your OpenPak account (or pair at link.openpak.org)."
        },
        {
            "06-fix-boot-config-changed",
            "Fix Hekate Boot & Loader Conflicts",
            "Boot & Hekate",
            "Resolves Hekate startup issues or third-party Loader overrides.",
            "1. In Switch Patcher, choose Launch menu or More configs only (your existing Hekate buttons stay untouched).\n"
            "2. Remove any conflicting third-party Loader file in /atmosphere/kips/.\n"
            "3. You can always start OpenPak from Hekate -> More configs -> OpenPak."
        },
        {
            "07-fix-2321-4992",
            "Fix DNS Blocked / 2321-4992 Connection Errors",
            "Network & DNS",
            "Fixes router/ISP DNS blocking or conflicting 90DNS / Exosphere hosts overrides.",
            "1. Set your Switch Wi-Fi DNS back to Automatic (remove manual 90DNS IPs).\n"
            "2. Run Setup Wizard -> OpenPak so conflicting hosts files are safely parked.\n"
            "3. Reboot and re-run Diagnostics to confirm DNS = Reached."
        },
        {
            "08-fix-nat-type-f",
            "Fix NAT Type F / Multiplayer UDP Issues",
            "Multiplayer & NAT",
            "Improves peer-to-peer matchmaking when UDP ports 10025/10125 or NAT mapping fail.",
            "1. Enable UPnP on your home router or put your Switch in the router's DMZ.\n"
            "2. Avoid mobile hotspots / carrier-grade NAT (CGNAT) when hosting matches.\n"
            "3. Re-run Diagnostics and check that both UDP ports reply with Stable mapping."
        },
        {
            "09-fix-cloud-saves-prodkeys",
            "Set Up Save Data Cloud (prod.keys)",
            "Cloud Saves",
            "Enables automatic OpenPak Save Data Cloud backups by dumping console prod.keys.",
            "1. Boot Lockpick_RCM from Hekate Payloads and dump keys from your active MMC.\n"
            "2. Confirm sdmc:/switch/prod.keys exists on your SD card.\n"
            "3. Re-apply OpenPak in Setup Wizard and reboot."
        },
        {
            "10-openpak-hoc",
            "OpenPak + Horizon-OC (HOC) Setup & Safety",
            "Performance",
            "Explains what Horizon-OC does, how tuning import works, and how to switch back cleanly.",
            "1. Choose OpenPak + Horizon-OC in Setup Wizard Step 2.\n"
            "2. If you already have HOC tuning on SD, review and choose Import Tuning or Bundled Defaults.\n"
            "3. To disable HOC anytime, run Setup Wizard and pick Standard OpenPak."
        },
        {
            "14-report-bug-get-help",
            "Save Diagnostics & Get Help in OpenPak Community",
            "Support",
            "How to save a diagnostic report and get fast help from the OpenPak Community.",
            "1. Open the Diagnostics tab and press Save Report (writes /switch/openpak/diagnostics.txt).\n"
            "2. Open OpenPak Community from your Switch HOME menu or companion app.\n"
            "3. Post your issue in your language's support channel with the diagnostics summary."
        },
    };
    return kGuides;
}

const GuideEntry* findGuideBySlug(const std::string& slug) {
    for (const auto& g : allGuides()) {
        if (slug == g.slug) return &g;
    }
    return nullptr;
}

std::string activeGuideLang() {
    switch (openpak_i18n_lang()) {
        case OPENPAK_LANG_JA:      return "ja";
        case OPENPAK_LANG_FR:      return "fr";
        case OPENPAK_LANG_DE:      return "de";
        case OPENPAK_LANG_IT:      return "it";
        case OPENPAK_LANG_ES:      return "es";
        case OPENPAK_LANG_ZH_HANS: return "zh-Hans";
        case OPENPAK_LANG_ZH_HANT: return "zh-Hant";
        case OPENPAK_LANG_KO:      return "ko";
        case OPENPAK_LANG_NL:      return "nl";
        case OPENPAK_LANG_PT:      return "pt";
        case OPENPAK_LANG_RU:      return "ru";
        case OPENPAK_LANG_EN:
        default:                   return "en";
    }
}

std::string communityHelpChannel() {
    switch (openpak_i18n_lang()) {
        case OPENPAK_LANG_ES:      return "#ayuda";
        case OPENPAK_LANG_PT:      return "#ajuda";
        case OPENPAK_LANG_DE:      return "#hilfe";
        case OPENPAK_LANG_FR:      return "#aide";
        case OPENPAK_LANG_IT:      return "#aiuto";
        case OPENPAK_LANG_JA:      return "#ヘルプ";
        case OPENPAK_LANG_KO:      return "#도움말";
        case OPENPAK_LANG_NL:      return "#help";
        case OPENPAK_LANG_RU:      return "#help";
        case OPENPAK_LANG_ZH_HANS: return "#help";
        case OPENPAK_LANG_ZH_HANT: return "#help";
        case OPENPAK_LANG_EN:
        default:                   return "#help";
    }
}

const GuideEntry* recommendGuideForDiagnostics(
    const diagnostics* d,
    bool fw_supported,
    int pkg_outdated,
    const std::string& ksp_note,
    const std::string& loader_note) {
    if (!fw_supported) return findGuideBySlug("02-update-firmware-atmosphere");
    if (pkg_outdated > 0) return findGuideBySlug("03-fix-unknown-package3");
    if (!loader_note.empty()) return findGuideBySlug("06-fix-boot-config-changed");
    if (toLowerCopy(ksp_note).find("prod.keys") != std::string::npos) {
        return findGuideBySlug("09-fix-cloud-saves-prodkeys");
    }
    if (!d) return nullptr;
    if (!d->enabled) return nullptr;
    if (!d->hosts_ok || d->cert == CERT_INACTIVE || d->cert == CERT_PROBE_ERROR) {
        return findGuideBySlug("04-fix-2123-0011");
    }
    if (d->dns == DNS_FAILED || d->dns == DNS_BLOCKED) {
        return findGuideBySlug("07-fix-2321-4992");
    }
    if (d->online && !d->auth) {
        return findGuideBySlug("05-link-account-2810-1224");
    }
    if (d->udp_error || d->replies < 2 || d->changed) {
        return findGuideBySlug("08-fix-nat-type-f");
    }
    return nullptr;
}

const GuideEntry* recommendGuideForError(const std::string& err_text) {
    std::string low = toLowerCopy(err_text);
    if (low.empty()) return nullptr;
    if (low.find("package3") != std::string::npos || low.find("1.12.2") != std::string::npos) {
        return findGuideBySlug("03-fix-unknown-package3");
    }
    if (low.find("firmware") != std::string::npos || low.find("23.0.0") != std::string::npos) {
        return findGuideBySlug("02-update-firmware-atmosphere");
    }
    if (low.find("hekate") != std::string::npos || low.find("boot") != std::string::npos ||
        low.find("loader") != std::string::npos || low.find("kip") != std::string::npos) {
        return findGuideBySlug("06-fix-boot-config-changed");
    }
    if (low.find("prod.keys") != std::string::npos) {
        return findGuideBySlug("09-fix-cloud-saves-prodkeys");
    }
    if (low.find("hoc") != std::string::npos) {
        return findGuideBySlug("10-openpak-hoc");
    }
    if (low.find("cert") != std::string::npos || low.find("2123") != std::string::npos ||
        low.find("hosts") != std::string::npos) {
        return findGuideBySlug("04-fix-2123-0011");
    }
    if (low.find("dns") != std::string::npos || low.find("2321") != std::string::npos) {
        return findGuideBySlug("07-fix-2321-4992");
    }
    if (low.find("nat type") != std::string::npos || low.find("udp") != std::string::npos) {
        return findGuideBySlug("08-fix-nat-type-f");
    }
    return nullptr;
}

std::string findLocalGuideVideo(const std::string& slug, const std::string& lang) {
    std::string sd = std::string(kSdGuidesDir) + "/" + lang + "/" + slug + ".mp4";
    if (fileExistsNonEmpty(sd)) return sd;
    std::string rom = std::string("romfs:/guides/") + lang + "/" + slug + ".mp4";
    if (fileExistsNonEmpty(rom)) return rom;
    if (lang != "en") {
        std::string sd_en = std::string(kSdGuidesDir) + "/en/" + slug + ".mp4";
        if (fileExistsNonEmpty(sd_en)) return sd_en;
        std::string rom_en = std::string("romfs:/guides/en/") + slug + ".mp4";
        if (fileExistsNonEmpty(rom_en)) return rom_en;
    }
    return "";
}

std::string findLocalGuideSrt(const std::string& slug, const std::string& lang) {
    std::string sd = std::string(kSdGuidesDir) + "/" + lang + "/" + slug + ".srt";
    if (srtExists(sd)) return sd;
    std::string rom = std::string("romfs:/guides/") + lang + "/" + slug + ".srt";
    if (srtExists(rom)) return rom;
    if (lang != "en") {
        std::string sd_en = std::string(kSdGuidesDir) + "/en/" + slug + ".srt";
        if (srtExists(sd_en)) return sd_en;
    }
    return "";
}

std::string guideVideoUrl(const std::string& slug, const std::string& lang) {
    return std::string(kGuidesBaseUrl) + "/videos/" + lang + "/" + slug + ".mp4";
}

bool ensureGuideAssetsCached(
    const std::string& slug,
    const std::string& lang,
    std::string& out_thumb_path,
    std::string& out_srt_path,
    std::string& out_error) {
    out_thumb_path.clear();
    out_srt_path.clear();
    out_error.clear();

    std::vector<std::string> try_langs = { lang };
    if (lang != "en") try_langs.push_back("en");

    for (const auto& try_lang : try_langs) {
        std::string dir = std::string(kSdGuidesDir) + "/" + try_lang;
        std::string png_dest = dir + "/" + slug + ".png";
        std::string srt_dest = dir + "/" + slug + ".srt";

        bool has_png = fileExistsNonEmpty(png_dest);
        if (!has_png) {
            ensureDir(dir);
            std::string url = std::string(kGuidesBaseUrl) + "/thumbs/" + try_lang + "/" + slug + ".png";
            std::string dl_err;
            long code = downloadToFile(url, png_dest, 4 * 1024 * 1024, dl_err, nullptr);
            if (code == 200) {
                has_png = true;
            } else {
                out_error = dl_err;
                if (code != 404) break;
                continue;
            }
        }
        if (has_png) {
            out_thumb_path = png_dest;
            if (!srtExists(srt_dest)) {
                std::string srt_url = std::string(kGuidesBaseUrl) + "/subtitles/" + try_lang + "/" + slug + ".srt";
                std::string srt_err;
                downloadToFile(srt_url, srt_dest, 256 * 1024, srt_err, nullptr);
            }
            if (srtExists(srt_dest)) out_srt_path = srt_dest;
            return true;
        }
    }
    return false;
}

bool ensureGuideVideoCached(
    const std::string& slug,
    const std::string& lang,
    std::string& out_mp4_path,
    std::string& out_srt_path,
    std::string& out_error,
    std::function<void(size_t, size_t)> progress_cb) {
    out_mp4_path.clear();
    out_srt_path.clear();
    out_error.clear();

    // 1. Check exact-language local cache first (instant offline replay).
    std::string sd_dir = std::string(kSdGuidesDir) + "/" + lang;
    std::string sd_mp4 = sd_dir + "/" + slug + ".mp4";
    std::string sd_srt = sd_dir + "/" + slug + ".srt";
    if (fileExistsNonEmpty(sd_mp4)) {
        out_mp4_path = sd_mp4;
        if (srtExists(sd_srt)) out_srt_path = sd_srt;
        return true;
    }

    // 2. Check RomFS bundled video if present.
    std::string rom_mp4 = std::string("romfs:/guides/") + lang + "/" + slug + ".mp4";
    if (fileExistsNonEmpty(rom_mp4)) {
        out_mp4_path = rom_mp4;
        std::string rom_srt = std::string("romfs:/guides/") + lang + "/" + slug + ".srt";
        if (srtExists(rom_srt)) out_srt_path = rom_srt;
        return true;
    }

    // 3. Download on-demand from https://openpak.org/media/guides/ into SD cache.
    std::vector<std::string> try_langs = { lang };
    if (lang != "en") try_langs.push_back("en");

    for (const auto& try_lang : try_langs) {
        std::string dir = std::string(kSdGuidesDir) + "/" + try_lang;
        std::string mp4_dest = dir + "/" + slug + ".mp4";
        std::string srt_dest = dir + "/" + slug + ".srt";
        if (fileExistsNonEmpty(mp4_dest)) {
            out_mp4_path = mp4_dest;
            if (srtExists(srt_dest)) out_srt_path = srt_dest;
            return true;
        }

        ensureDir(dir);
        std::string mp4_url = std::string(kGuidesBaseUrl) + "/videos/" + try_lang + "/" + slug + ".mp4";
        std::string dl_err;
        long code = downloadToFile(mp4_url, mp4_dest, 16 * 1024 * 1024, dl_err, progress_cb);
        if (code == 200) {
            out_mp4_path = mp4_dest;
            // Best-effort subtitle fetch (never fails video playback)
            std::string srt_url = std::string(kGuidesBaseUrl) + "/subtitles/" + try_lang + "/" + slug + ".srt";
            std::string srt_err;
            if (downloadToFile(srt_url, srt_dest, 256 * 1024, srt_err, nullptr) == 200) {
                out_srt_path = srt_dest;
            }
            return true;
        }
        out_error = dl_err;
        // Only try English fallback on HTTP 404 (not on offline/timeout).
        if (code != 404) break;
    }
    return false;
}

} // namespace openpak::patcher
