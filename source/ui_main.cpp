// SPDX-License-Identifier: AGPL-3.0-only
// OpenPak Switch Patcher — Full-screen Borealis Setup Wizard,
// Diagnostics and contextual troubleshooting.
// Uses the standard Borealis Switch Light/Dark theme with no custom coloring.

#include <borealis.hpp>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <vector>

#ifdef __SWITCH__
#include <switch.h>
#endif

extern "C" {
#include "ca.h"
#include "ceiling.h"
#include "clockcheck.h"
#include "crash.h"
#include "diagnostics.h"
#include "hosts.h"
#include "i18n.h"
#include "installtrust.h"
#include "netfetch.h"
#include "news.h"
#include "nssettings.h"
#include "policy.h"
#include "report.h"
#include "system.h"
}

#include "guide_catalog.hpp"
#include "video_player.hpp"

#ifndef OPENPAK_SERVER
#define OPENPAK_SERVER "145.241.199.19"
#endif

#ifndef OPENPAK_VERSION
#define OPENPAK_VERSION "dev"
#endif

#define CONFIG_DIR  "/switch/openpak"
#define CONFIG_PATH CONFIG_DIR "/server.txt"
#define UI_LOG_PATH CONFIG_DIR "/patcher-ui.log"

using namespace openpak::patcher;

namespace {

std::mutex& uiLogMutex() {
    static std::mutex mu;
    return mu;
}

void uiLog(const char* level, const std::string& msg) {
    std::lock_guard<std::mutex> lk(uiLogMutex());
    mkdir("/switch", 0777);
    mkdir(CONFIG_DIR, 0777);
    FILE* f = std::fopen(UI_LOG_PATH, "ab");
    if (!f) return;
    std::fprintf(f, "[%s] %s\n", level, msg.c_str());
    std::fflush(f);
    std::fclose(f);
}

void uiLogReset() {
    std::lock_guard<std::mutex> lk(uiLogMutex());
    mkdir("/switch", 0777);
    mkdir(CONFIG_DIR, 0777);
    FILE* f = std::fopen(UI_LOG_PATH, "wb");
    if (!f) return;
    std::fprintf(f, "=== OpenPak Switch Patcher v%s ===\n", OPENPAK_VERSION);
    std::fflush(f);
    std::fclose(f);
}

NVGcolor subtitleColor() {
    return brls::Application::getTheme()["brls/header/subtitle"];
}

static bool g_assets_ready = false;

#ifdef __SWITCH__
extern "C" {
void userAppInit(void) {
    appletLockExit();
    g_assets_ready = R_SUCCEEDED(romfsInit());
    openpak_i18n_init();
    plInitialize(PlServiceType_User);
    setsysInitialize();
    setInitialize();
    psmInitialize();
    nifmInitialize(NifmServiceType_User);
    lblInitialize();
    openpak_report_init("borealis");
}

void userAppExit(void) {
    lblExit();
    nifmExit();
    psmExit();
    setExit();
    setsysExit();
    plExit();
    if (g_assets_ready) romfsExit();
    appletUnlockExit();
}
}
#endif

void rebootConsole() {
#ifdef __SWITCH__
    if (R_FAILED(spsmInitialize())) return;
    spsmShutdown(true);
    spsmExit();
#endif
}

bool fileExists(const char* path) {
    struct stat st{};
    return stat(path, &st) == 0;
}

std::string loadConfiguredIp() {
    const char* from_profile = openpak_active_policy()->address;
    std::string ip = (from_profile && from_profile[0]) ? from_profile : OPENPAK_SERVER;
    FILE* f = std::fopen(CONFIG_PATH, "rb");
    if (!f) return ip;
    char saved[64]{};
    if (std::fgets(saved, sizeof(saved), f)) {
        saved[std::strcspn(saved, "\r\n")] = '\0';
        if (saved[0]) ip = saved;
    }
    std::fclose(f);
    return ip;
}

bool redirectsChanged(const std::string& ip) {
    if (openpak_fetchd_active()) return false;
    char installed[65]{}, pending[65]{};
    if (!openpak_installed_digest(installed)) return false;
    openpak_pending_digest(ip.c_str(), pending);
    return pending[0] && std::strcmp(installed, pending) != 0;
}

const char* sourceLabel(openpak_source s) {
    switch (s) {
        case OPENPAK_SOURCE_CACHE:         return openpak_tr(STR_SOURCE_CACHE);
        case OPENPAK_SOURCE_ROMFS:         return openpak_tr(STR_SOURCE_ROMFS);
        case OPENPAK_SOURCE_PROFILE:       return openpak_tr(STR_SOURCE_PROFILE);
        case OPENPAK_SOURCE_PROFILE_SAVED: return openpak_tr(STR_SOURCE_PROFILE_SAVED);
        default:                           return openpak_tr(STR_SOURCE_BUILTIN);
    }
}

std::string mmcTargetName(openpak_mmc_target t) {
    switch (t) {
        case OPENPAK_MMC_EMUMMC: return "emuMMC Only";
        case OPENPAK_MMC_SYSMMC: return "sysMMC Only";
        case OPENPAK_MMC_BOTH:
        default:                 return "Both (emuMMC + sysMMC)";
    }
}

std::string bootModeName(openpak_boot_mode m) {
    switch (m) {
        case OPENPAK_BOOT_AUTOBOOT:     return "Add to Launch menu & start automatically";
        case OPENPAK_BOOT_MORE_CONFIGS: return "More configs only (Launch menu untouched)";
        case OPENPAK_BOOT_LAUNCH_ONLY:
        default:                        return "Add to Launch menu only";
    }
}

struct AboutCardInfo {
    std::string heading;
    std::string doesText;
    std::string doesntText;
    std::string noteLabel;
    std::string noteText;
};

std::string stockStateLabel(openpak_stock_state st, const std::string& ver) {
    switch (st) {
        case OPENPAK_STOCK_OK:
            return "Official Atmosphère 1.12.3 (5a18bc2f0)";
        case OPENPAK_STOCK_OUTDATED:
            return ver.empty() ? "Older official Atmosphère" : ("Atmosphère " + ver + " (outdated)");
        case OPENPAK_STOCK_MISSING:
            return "Missing (/atmosphere/package3)";
        case OPENPAK_STOCK_WRONG_SIZE:
            return "Unexpected file size (/atmosphere/package3)";
        case OPENPAK_STOCK_CUSTOM:
        default:
            return "Custom / modified Atmosphère";
    }
}

std::string customHomeLabel(const openpak_home_info& h) {
    if (h.kind == OPENPAK_HOME_STOCK) {
        return "Stock HOME (OpenPak branding ready)";
    }
    std::string base = h.name[0] ? std::string(h.name) : std::string("Custom HOME");
    if (h.kind == OPENPAK_HOME_REPLACEMENT) {
        return base + " (HOME replacement)";
    }
    if (h.qlaunch_romfs && h.overlay_romfs) {
        return base + " (HOME + overlay theme)";
    }
    if (h.qlaunch_romfs) {
        return base + " (HOME theme)";
    }
    return base;
}

std::string customHomeMissingFeatures(const openpak_home_info& h) {
    if (h.kind == OPENPAK_HOME_REPLACEMENT) {
        return h.overlay_romfs
            ? "OpenPak HOME icons/labels, stock shortcuts & DM toast styling"
            : "OpenPak HOME icons/labels & stock eShop/Community shortcuts";
    }
    if (h.kind == OPENPAK_HOME_THEME) {
        if (h.qlaunch_romfs && h.overlay_romfs) {
            return "OpenPak HOME button icons & Community DM toast styling";
        }
        if (h.qlaunch_romfs) {
            return "OpenPak HOME button icons (your theme stays untouched)";
        }
        return "OpenPak Community DM toast styling (your overlay stays untouched)";
    }
    return "None";
}

bool isDescendantOf(brls::View* node, brls::View* ancestor) {
    while (node) {
        if (node == ancestor) return true;
        node = node->getParent();
    }
    return false;
}

void safeClearBox(brls::Box* box, brls::View* fallbackFocus) {
    if (!box) return;
    brls::View* cur = brls::Application::getCurrentFocus();
    if (cur && isDescendantOf(cur, box) && fallbackFocus) {
        brls::Application::giveFocus(fallbackFocus);
    }
    box->clearViews(true);
}

brls::DetailCell* makeInfoRow(const std::string& label, const std::string& value) {
    auto* cell = new brls::DetailCell();
    cell->setText(label);
    cell->setDetailText(value);
    cell->setFocusable(true);
    return cell;
}

brls::DetailCell* makeStaticInfoRow(const std::string& label, const std::string& value) {
    auto* cell = new brls::DetailCell();
    cell->setText(label);
    cell->setDetailText(value);
    cell->setFocusable(false);
    return cell;
}

brls::Box* buildAboutCard(const AboutCardInfo& info) {
    auto* card = new brls::Box(brls::Axis::COLUMN);
    card->setPadding(14, 18, 14, 18);
    card->setMarginTop(18);
    card->setCornerRadius(8);
    card->setBackgroundColor(brls::Application::getTheme()["brls/sidebar/background"]);

    auto* head = new brls::Label();
    head->setText(info.heading);
    head->setFontSize(16);
    head->setTextColor(brls::Application::getTheme()["brls/accent"]);
    head->setMarginBottom(8);
    card->addView(head);

    auto addFact = [card](const std::string& k, const std::string& v, bool last) {
        auto* row = new brls::Box(brls::Axis::ROW);
        row->setAlignItems(brls::AlignItems::FLEX_START);
        if (!last) row->setMarginBottom(6);

        auto* kl = new brls::Label();
        kl->setText(k);
        kl->setFontSize(16);
        kl->setWidth(175);
        kl->setMarginRight(12);
        row->addView(kl);

        auto* vl = new brls::Label();
        vl->setText(v);
        vl->setFontSize(16);
        vl->setTextColor(subtitleColor());
        vl->setGrow(1.0f);
        row->addView(vl);

        card->addView(row);
    };

    addFact("What it does", info.doesText, false);
    addFact("What it doesn't", info.doesntText, false);
    addFact(info.noteLabel, info.noteText, true);
    return card;
}

std::string homeThemeName(int theme) {
    switch (theme) {
        case OPENPAK_HOME_THEME_MIDNIGHT: return "Midnight Minimal";
        case OPENPAK_HOME_THEME_NEON:     return "Vibrant Neon";
        case OPENPAK_HOME_THEME_STOCK:    return "Stock Nintendo Icons";
        case OPENPAK_HOME_THEME_CLASSIC:
        default:                          return "OpenPak Classic";
    }
}

class BadgeTilePreviewView : public brls::View {
public:
    explicit BadgeTilePreviewView(const openpak_home_settings& st, float tileSize = 144.0f)
        : m_settings(st), m_tileSize(tileSize) {
        setWidth(tileSize);
        setHeight(tileSize);
        setFocusable(false);
    }

    void setSettings(const openpak_home_settings& st) {
        m_settings = st;
    }

    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style, brls::FrameContext*) override {
        const float size = std::min(width, height);
        const float tx = x + (width - size) * 0.5f;
        const float ty = y + (height - size) * 0.5f;
        const float r = 10.0f;
        const float s = size / 256.0f;

        nvgSave(vg);

        // Subtle drop shadow under tile
        NVGpaint shadow = nvgBoxGradient(vg, tx, ty + 3.0f, size, size, r, 10.0f,
                                         nvgRGBA(0, 0, 0, 110), nvgRGBA(0, 0, 0, 0));
        nvgBeginPath(vg);
        nvgRect(vg, tx - 10.0f, ty - 6.0f, size + 20.0f, size + 20.0f);
        nvgRoundedRect(vg, tx, ty, size, size, r);
        nvgPathWinding(vg, NVG_HOLE);
        nvgFillPaint(vg, shadow);
        nvgFill(vg);

        // Clip to rounded game tile
        nvgIntersectScissor(vg, tx, ty, size, size);

        // Vibrant Switch game cover sky-to-horizon gradient
        NVGpaint bg = nvgLinearGradient(vg, tx, ty, tx + size, ty + size,
                                        nvgRGB(28, 63, 148), nvgRGB(20, 168, 152));
        nvgBeginPath(vg);
        nvgRoundedRect(vg, tx, ty, size, size, r);
        nvgFillPaint(vg, bg);
        nvgFill(vg);

        // Soft glowing sun disc in center-upper
        NVGpaint sun = nvgRadialGradient(vg, tx + size * 0.50f, ty + size * 0.38f,
                                         size * 0.04f, size * 0.34f,
                                         nvgRGBA(255, 224, 130, 180), nvgRGBA(255, 190, 90, 0));
        nvgBeginPath(vg);
        nvgCircle(vg, tx + size * 0.50f, ty + size * 0.38f, size * 0.34f);
        nvgFillPaint(vg, sun);
        nvgFill(vg);

        // Stylized layered mountain / horizon artwork
        nvgBeginPath(vg);
        nvgMoveTo(vg, tx, ty + size);
        nvgLineTo(vg, tx, ty + size * 0.70f);
        nvgLineTo(vg, tx + size * 0.34f, ty + size * 0.48f);
        nvgLineTo(vg, tx + size * 0.66f, ty + size * 0.72f);
        nvgLineTo(vg, tx + size, ty + size * 0.56f);
        nvgLineTo(vg, tx + size, ty + size);
        nvgClosePath(vg);
        nvgFillColor(vg, nvgRGBA(13, 34, 78, 155));
        nvgFill(vg);

        nvgBeginPath(vg);
        nvgMoveTo(vg, tx, ty + size);
        nvgLineTo(vg, tx, ty + size * 0.80f);
        nvgLineTo(vg, tx + size * 0.45f, ty + size * 0.64f);
        nvgLineTo(vg, tx + size, ty + size * 0.84f);
        nvgLineTo(vg, tx + size, ty + size);
        nvgClosePath(vg);
        nvgFillColor(vg, nvgRGBA(10, 22, 48, 200));
        nvgFill(vg);

        const int fontId = brls::Application::getFont(brls::FONT_REGULAR);
        const float pad = 11.0f * s;

        // 1. Top-left: Online player pill (emerald normally, cyan silhouette when friends are playing)
        if (m_settings.badges) {
            const float ph = 42.0f * s;
            const float pw = 80.0f * s;
            const float px = tx + pad;
            const float py = ty + pad;
            const float pr = ph * 0.5f;

            nvgBeginPath(vg);
            nvgRoundedRect(vg, px, py + 2.5f * s, pw, ph, pr);
            nvgFillColor(vg, nvgRGBA(0, 0, 0, 120));
            nvgFill(vg);

            nvgBeginPath(vg);
            nvgRoundedRect(vg, px, py, pw, ph, pr);
            nvgFillColor(vg, m_settings.friends ? nvgRGBA(12, 26, 40, 232) : nvgRGBA(16, 21, 31, 226));
            nvgFill(vg);

            nvgBeginPath(vg);
            nvgRoundedRect(vg, px + 0.5f, py + 0.5f, pw - 1.0f, ph - 1.0f, pr);
            nvgStrokeColor(vg, m_settings.friends ? nvgRGBA(56, 210, 255, 220) : nvgRGBA(255, 255, 255, 76));
            nvgStrokeWidth(vg, m_settings.friends ? 1.5f : 1.1f);
            nvgStroke(vg);

            const float dotR = 7.2f * s;
            const float dotX = px + 19.0f * s;
            const float dotY = py + ph * 0.5f;
            nvgBeginPath(vg);
            if (m_settings.friends) {
                nvgCircle(vg, dotX, dotY - 6.5f * s, 4.8f * s);
                nvgMoveTo(vg, dotX - 9.0f * s, dotY + 10.0f * s);
                nvgArc(vg, dotX, dotY + 10.0f * s, 9.0f * s, NVG_PI, 2.0f * NVG_PI, NVG_CW);
                nvgClosePath(vg);
            } else {
                nvgCircle(vg, dotX, dotY, dotR);
            }
            nvgFillColor(vg, m_settings.friends ? nvgRGB(56, 210, 255) : nvgRGB(34, 211, 107));
            nvgFill(vg);

            nvgFontFaceId(vg, fontId);
            nvgFontSize(vg, ph * 0.62f);
            nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
            nvgFillColor(vg, nvgRGB(255, 255, 255));
            nvgText(vg, dotX + dotR + 8.0f * s, dotY + 0.5f, "12", nullptr);
        }

        const float radius = 18.0f * s;
        const float inset = 12.0f * s + radius;
        auto drawLetter = [&](float cx, float cy, const char* text, NVGcolor color) {
            nvgBeginPath(vg);
            nvgCircle(vg, cx, cy + 2.0f * s, radius);
            nvgFillColor(vg, nvgRGBA(0, 0, 0, 115));
            nvgFill(vg);
            nvgBeginPath(vg);
            nvgCircle(vg, cx, cy, radius);
            nvgFillColor(vg, color);
            nvgFill(vg);
            nvgStrokeWidth(vg, s);
            nvgStrokeColor(vg, nvgRGBA(255, 255, 255, 110));
            nvgStroke(vg);
            nvgFontFaceId(vg, fontId);
            nvgFontSize(vg, 23.0f * s);
            nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
            nvgFillColor(vg, nvgRGB(255, 255, 255));
            nvgText(vg, cx, cy, text, nullptr);
        };
        if (m_settings.supported_marks)
            drawLetter(tx + inset, ty + size - inset, "L", nvgRGB(8, 115, 61));
        if (m_settings.event_tags)
            drawLetter(tx + size - inset, ty + inset, "E", nvgRGB(118, 56, 206));

        // 3. Bottom-right: Amber upward-arrow update badge
        if (m_settings.update_badges) {
            const float cr = radius;
            const float cx = tx + size - inset;
            const float cy = ty + size - inset;

            nvgBeginPath(vg);
            nvgCircle(vg, cx, cy + 2.0f * s, cr);
            nvgFillColor(vg, nvgRGBA(0, 0, 0, 115));
            nvgFill(vg);

            nvgBeginPath(vg);
            nvgCircle(vg, cx, cy, cr);
            nvgFillColor(vg, nvgRGB(245, 166, 26));
            nvgFill(vg);

            nvgBeginPath(vg);
            nvgCircle(vg, cx, cy, cr - 0.5f);
            nvgStrokeColor(vg, nvgRGBA(255, 248, 224, 195));
            nvgStrokeWidth(vg, 1.1f);
            nvgStroke(vg);

            // Upward arrow glyph
            nvgBeginPath(vg);
            nvgMoveTo(vg, cx, cy + 7.5f * s);
            nvgLineTo(vg, cx, cy - 7.5f * s);
            nvgMoveTo(vg, cx - 6.5f * s, cy - 1.0f * s);
            nvgLineTo(vg, cx, cy - 7.5f * s);
            nvgLineTo(vg, cx + 6.5f * s, cy - 1.0f * s);
            nvgStrokeColor(vg, nvgRGB(22, 24, 30));
            nvgStrokeWidth(vg, 3.0f * s);
            nvgLineCap(vg, NVG_ROUND);
            nvgLineJoin(vg, NVG_ROUND);
            nvgStroke(vg);
        }

        nvgRestore(vg);

        // Crisp Switch HOME tile frame
        nvgBeginPath(vg);
        nvgRoundedRect(vg, tx + 0.75f, ty + 0.75f, size - 1.5f, size - 1.5f, r);
        nvgStrokeColor(vg, nvgRGBA(255, 255, 255, 58));
        nvgStrokeWidth(vg, 1.5f);
        nvgStroke(vg);
    }

private:
    openpak_home_settings m_settings{};
    float m_tileSize = 144.0f;
};

class HomeBarPreviewView : public brls::View {
public:
    explicit HomeBarPreviewView(int theme) : m_theme(theme) {
        setWidth(256);
        setHeight(68);
        setFocusable(false);
    }

    void setTheme(int theme) {
        m_theme = theme;
    }

    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style, brls::FrameContext*) override {
        NVGcolor shopBg, commBg, rewBg;
        const char* labels[3];
        if (m_theme == OPENPAK_HOME_THEME_MIDNIGHT) {
            shopBg = nvgRGB(56, 72, 96);
            commBg = nvgRGB(45, 58, 78);
            rewBg  = nvgRGB(96, 146, 178);
            labels[0] = "eShop"; labels[1] = "Community"; labels[2] = "Rewards";
        } else if (m_theme == OPENPAK_HOME_THEME_NEON) {
            shopBg = nvgRGB(138, 66, 255);
            commBg = nvgRGB(0, 195, 255);
            rewBg  = nvgRGB(0, 212, 150);
            labels[0] = "eShop"; labels[1] = "Community"; labels[2] = "Rewards";
        } else if (m_theme == OPENPAK_HOME_THEME_STOCK) {
            shopBg = nvgRGB(240, 134, 24);
            commBg = nvgRGB(224, 52, 46);
            rewBg  = nvgRGB(218, 36, 44);
            labels[0] = "eShop"; labels[1] = "News"; labels[2] = "NSO";
        } else {
            shopBg = nvgRGB(28, 166, 158);
            commBg = nvgRGB(32, 122, 224);
            rewBg  = nvgRGB(238, 154, 34);
            labels[0] = "eShop"; labels[1] = "Community"; labels[2] = "Rewards";
        }

        NVGcolor cols[3] = { shopBg, commBg, rewBg };
        const char* glyphs[3] = { "S", "C", "R" };
        if (m_theme == OPENPAK_HOME_THEME_STOCK) {
            glyphs[0] = "E"; glyphs[1] = "N"; glyphs[2] = "+";
        }

        const int fontId = brls::Application::getFont(brls::FONT_REGULAR);
        const float r = 20.0f;
        const float cy = y + 24.0f;
        const float step = width / 3.0f;

        for (int i = 0; i < 3; ++i) {
            const float cx = x + step * (i + 0.5f);
            nvgBeginPath(vg);
            nvgCircle(vg, cx, cy, r);
            nvgFillColor(vg, cols[i]);
            nvgFill(vg);

            nvgBeginPath(vg);
            nvgCircle(vg, cx, cy, r - 0.5f);
            nvgStrokeColor(vg, nvgRGBA(255, 255, 255, 75));
            nvgStrokeWidth(vg, 1.2f);
            nvgStroke(vg);

            nvgFontFaceId(vg, fontId);
            nvgFontSize(vg, 18.0f);
            nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
            nvgFillColor(vg, nvgRGB(255, 255, 255));
            nvgText(vg, cx, cy + 1.0f, glyphs[i], nullptr);

            nvgFontSize(vg, 12.0f);
            nvgFillColor(vg, subtitleColor());
            nvgText(vg, cx, y + height - 8.0f, labels[i], nullptr);
        }
    }

private:
    int m_theme = OPENPAK_HOME_THEME_CLASSIC;
};

brls::Box* buildAboutCardWithTilePreview(const AboutCardInfo& info, const openpak_home_settings& previewCfg, const std::string& caption) {
    auto* outer = new brls::Box(brls::Axis::ROW);
    outer->setAlignItems(brls::AlignItems::CENTER);
    outer->setPadding(14, 18, 14, 18);
    outer->setMarginTop(18);
    outer->setCornerRadius(8);
    outer->setBackgroundColor(brls::Application::getTheme()["brls/sidebar/background"]);

    auto* left = new brls::Box(brls::Axis::COLUMN);
    left->setGrow(1.0f);
    left->setMarginRight(20);

    auto* head = new brls::Label();
    head->setText(info.heading);
    head->setFontSize(16);
    head->setTextColor(brls::Application::getTheme()["brls/accent"]);
    head->setMarginBottom(8);
    left->addView(head);

    auto addFact = [left](const std::string& k, const std::string& v, bool last) {
        auto* row = new brls::Box(brls::Axis::ROW);
        row->setAlignItems(brls::AlignItems::FLEX_START);
        if (!last) row->setMarginBottom(6);

        auto* kl = new brls::Label();
        kl->setText(k);
        kl->setFontSize(16);
        kl->setWidth(155);
        kl->setMarginRight(10);
        row->addView(kl);

        auto* vl = new brls::Label();
        vl->setText(v);
        vl->setFontSize(16);
        vl->setTextColor(subtitleColor());
        vl->setGrow(1.0f);
        row->addView(vl);

        left->addView(row);
    };

    addFact("What it does", info.doesText, false);
    addFact("What it doesn't", info.doesntText, false);
    addFact(info.noteLabel, info.noteText, true);
    outer->addView(left);

    auto* right = new brls::Box(brls::Axis::COLUMN);
    right->setAlignItems(brls::AlignItems::CENTER);
    right->setWidth(196);

    right->addView(new BadgeTilePreviewView(previewCfg, 136.0f));

    auto* cap = new brls::Label();
    cap->setText(caption);
    cap->setFontSize(13);
    cap->setTextColor(subtitleColor());
    cap->setHorizontalAlign(brls::HorizontalAlign::CENTER);
    cap->setMarginTop(8);
    right->addView(cap);

    outer->addView(right);
    return outer;
}

void openGuideModal(const GuideEntry& guide) {
    auto* root = new brls::Box(brls::Axis::COLUMN);
    root->setAlignItems(brls::AlignItems::STRETCH);
    root->setPadding(24, 28, 20, 28);
    root->setWidth(760);

    auto* title = new brls::Label();
    title->setText(guide.title);
    title->setFontSize(22);
    title->setMarginBottom(6);
    root->addView(title);

    std::string lang = activeGuideLang();
    bool cached = !findLocalGuideVideo(guide.slug, lang).empty();
    auto* meta = new brls::Label();
    meta->setText(std::string(guide.category) + "  ·  Language: " + lang +
                  (cached ? "  ·  Cached on SD" : "  ·  Downloads on play"));
    meta->setFontSize(15);
    meta->setTextColor(subtitleColor());
    meta->setMarginBottom(12);
    root->addView(meta);

    auto* summary = new brls::Label();
    summary->setText(guide.summary);
    summary->setFontSize(17);
    summary->setMarginBottom(14);
    root->addView(summary);

    auto* stepsHdr = new brls::Header();
    stepsHdr->setTitle("Quick Fix Steps");
    root->addView(stepsHdr);

    auto* stepsLbl = new brls::Label();
    stepsLbl->setText(guide.steps);
    stepsLbl->setFontSize(16);
    stepsLbl->setMarginBottom(14);
    root->addView(stepsLbl);

    auto* comm = new brls::Label();
    comm->setText("Still need help? Open OpenPak Community and ask in " + communityHelpChannel() + ".");
    comm->setFontSize(15);
    comm->setTextColor(subtitleColor());
    root->addView(comm);

    auto* dialog = new brls::Dialog(root);
    dialog->setCancelable(true);
    dialog->addButton("Play Video Guide", [guide, lang]() {
        brls::Application::pushActivity(new VideoGuideActivity(guide, lang));
    });
    dialog->addButton("Close", []() {});
    dialog->open();
}

void showSdToolFixDialog(openpak_stock_state st, const std::string& ver) {
    auto* root = new brls::Box(brls::Axis::COLUMN);
    root->setAlignItems(brls::AlignItems::STRETCH);
    root->setPadding(24, 28, 20, 28);
    root->setWidth(780);

    auto* title = new brls::Label();
    title->setText("Switch to Official Atmosphère on PC");
    title->setFontSize(22);
    title->setMarginBottom(8);
    root->addView(title);

    auto* why = new brls::Label();
    if (st == OPENPAK_STOCK_CUSTOM) {
        why->setText("Replacing a custom Atmosphère pack from inside the console can cause boot failures "
                     "if Hekate, sysmodules, or KIPs are out of sync. Update safely from a PC instead.");
    } else if (st == OPENPAK_STOCK_OUTDATED) {
        why->setText("Your SD card currently has Atmosphère " + (ver.empty() ? std::string("an older version") : ver) +
                     ". Update to official Atmosphère 1.12.3 (5a18bc2f0) and Hekate 6.5.6 from a PC.");
    } else {
        why->setText("Official Atmosphère 1.12.3 (5a18bc2f0) is needed in /atmosphere/package3 before OpenPak "
                     "can build its boot package.");
    }
    why->setFontSize(16);
    why->setTextColor(subtitleColor());
    why->setMarginBottom(14);
    root->addView(why);

    auto* stepsHdr = new brls::Header();
    stepsHdr->setTitle("Recommended: OpenPak SD Tool (PC)");
    root->addView(stepsHdr);

    auto* steps = new brls::Label();
    steps->setText(
        "1. Power off your Switch and insert the microSD card into your PC.\n"
        "2. Open OpenPak SD Tool (docs.openpak.org) and select your SD card.\n"
        "3. Choose Prepare / Update SD and enable Official Atmosphère 1.12.3 + Hekate 6.5.6.\n"
        "   SD Tool automatically backs up replaced files and verifies SHA-256 checksums.\n"
        "4. Safely eject the SD card, boot your Switch, and run Switch Patcher again.");
    steps->setFontSize(16);
    steps->setMarginBottom(14);
    root->addView(steps);

    auto* manual = new brls::Label();
    manual->setText("Prefer manual setup? Back up your SD card, install official Atmosphère 1.12.3 (5a18bc2f0) "
                    "and Hekate 6.5.6, and check docs.openpak.org for help in " + communityHelpChannel() + ".");
    manual->setFontSize(15);
    manual->setTextColor(subtitleColor());
    root->addView(manual);

    auto* dlg = new brls::Dialog(root);
    dlg->setCancelable(true);
    if (const auto* g = findGuideBySlug("03-fix-unknown-package3")) {
        dlg->addButton("Watch Fix Video", [g]() { openGuideModal(*g); });
    }
    dlg->addButton("Close", []() {});
    dlg->open();
}

// ============================================================================
// Shared Patcher State & Managed Background Workers
// ============================================================================
struct PatcherState {
    std::mutex mu;
    bool assets_ready = false;
    bool hoc_recovered = true;
    bool hoc_active = false;
    bool enabled = false;
    bool fw_supported = false;
    std::string firmware;
    int running_emummc = -1;
    bool emummc_configured = false;
    int hekate_autoboot = -1;
    int saved_boot_mode = -1;
    int pkg_outdated = 0;
    openpak_stock_state stock_state = OPENPAK_STOCK_OK;
    std::string stock_version;
    openpak_home_info home_info{};
    bool pending_reboot = false;
    bool net_refresh_done = false;
    openpak_clock_status clock_status{};
    bool clock_syncing = false;

    std::string ip = OPENPAK_SERVER;
    std::string net_note;
    std::string boot_note;
    std::string loader_note;
    std::string album_note;
    bool album_ok = false;
    std::string ksp_note;
    std::string fetchd_note;

    bool has_saved_report = false;
    std::string saved_report_msg;

    struct Listener {
        std::shared_ptr<std::atomic<bool>> alive;
        std::function<void()> cb;
    };
    std::vector<Listener> listeners;

    struct WorkerSlot {
        std::thread th;
        std::shared_ptr<std::atomic<bool>> done;
    };
    std::mutex workers_mu;
    std::vector<WorkerSlot> workers;
    std::atomic<bool> shutting_down{false};

    void addListener(std::shared_ptr<std::atomic<bool>> alive, std::function<void()> cb) {
        std::lock_guard<std::mutex> lk(mu);
        listeners.push_back({ std::move(alive), std::move(cb) });
    }

    void notify() {
        if (shutting_down.load()) return;
        std::vector<Listener> snap;
        {
            std::lock_guard<std::mutex> lk(mu);
            listeners.erase(
                std::remove_if(listeners.begin(), listeners.end(),
                    [](const Listener& l) { return l.alive && !l.alive->load(); }),
                listeners.end());
            snap = listeners;
        }
        brls::sync([snap = std::move(snap)]() {
            for (const auto& l : snap) {
                if (!l.alive || l.alive->load()) l.cb();
            }
        });
    }

    void spawnWorker(std::function<void()> fn) {
        std::lock_guard<std::mutex> lk(workers_mu);
        if (shutting_down.load()) return;
        for (auto it = workers.begin(); it != workers.end(); ) {
            if (it->done && it->done->load()) {
                if (it->th.joinable()) it->th.join();
                it = workers.erase(it);
            } else {
                ++it;
            }
        }
        auto done = std::make_shared<std::atomic<bool>>(false);
        std::thread th([fn = std::move(fn), done]() {
            try {
                fn();
            } catch (const std::exception& e) {
                uiLog("WORKER_EX", e.what());
            } catch (...) {
                uiLog("WORKER_EX", "unknown exception");
            }
            done->store(true);
        });
        workers.push_back({ std::move(th), std::move(done) });
    }

    void joinWorkers() {
        shutting_down.store(true);
        std::vector<WorkerSlot> snap;
        {
            std::lock_guard<std::mutex> lk(workers_mu);
            snap = std::move(workers);
            workers.clear();
        }
        for (auto& w : snap) {
            if (w.th.joinable()) w.th.join();
        }
    }

    void initAtLaunch() {
        assets_ready = g_assets_ready;
        hoc_recovered = openpak_hoc_recover();
        hoc_active = openpak_hoc_active();
        enabled = openpak_enabled();

        char fw[64]{};
        fw_supported = openpak_firmware_supported(fw, sizeof(fw));
        firmware = fw;
        running_emummc = openpak_running_emummc();
        emummc_configured = openpak_emummc_configured();
        hekate_autoboot = openpak_hekate_autoboot_status();
        saved_boot_mode = openpak_saved_boot_mode();
        pkg_outdated = enabled ? openpak_package_outdated() : 0;
        refreshStockPackage();
        openpak_custom_home_detect(&home_info);
        ip = loadConfiguredIp();

        char rep_buf[384]{};
        if (openpak_report_offer(rep_buf, sizeof(rep_buf), openpak_tr(STR_REPORT_SAVED))) {
            has_saved_report = true;
            saved_report_msg = rep_buf;
        }
    }

    void refreshStockPackage() {
        char ver[32]{};
        openpak_stock_state st = openpak_stock_package_check(ver, sizeof(ver));
        std::lock_guard<std::mutex> lk(mu);
        stock_state = st;
        stock_version = ver;
    }

    void startBackgroundRefresh() {
        spawnWorker([this]() {
            char note[256]{};
            openpak_clock_status clk{};
            {
                std::lock_guard<std::mutex> nlk(networkMutex());
                openpak_clock_check(&clk);
                openpak_network_refresh(note, sizeof(note));
            }
            std::string fresh_ip = loadConfiguredIp();
            {
                std::lock_guard<std::mutex> lk(mu);
                clock_status = clk;
                net_note = note;
                ip = fresh_ip;
                net_refresh_done = true;
            }
            notify();
        });
    }

    void syncClockAsync(std::function<void(bool ok, const std::string& err)> done_cb = nullptr) {
        {
            std::lock_guard<std::mutex> lk(mu);
            if (clock_syncing) return;
            clock_syncing = true;
        }
        notify();
        spawnWorker([this, done_cb = std::move(done_cb)]() {
            openpak_clock_status clk{};
            char err[256]{};
            char note[256]{};
            bool ok = false;
            {
                std::lock_guard<std::mutex> nlk(networkMutex());
                ok = openpak_clock_sync(&clk, err, sizeof(err));
                if (ok) {
                    openpak_network_refresh(note, sizeof(note));
                }
            }
            std::string fresh_ip = ok ? loadConfiguredIp() : std::string();
            {
                std::lock_guard<std::mutex> lk(mu);
                if (ok || clk.state != OPENPAK_CLOCK_UNKNOWN) {
                    clock_status = clk;
                }
                if (ok) {
                    net_note = note;
                    ip = fresh_ip;
                    net_refresh_done = true;
                }
                clock_syncing = false;
            }
            notify();
            if (done_cb) {
                std::string err_s(err);
                brls::sync([done_cb, ok, err_s]() {
                    done_cb(ok, err_s);
                });
            }
        });
    }
};

// ============================================================================
// Secondary View: Network Diagnostics (opened via Y button)
// ============================================================================
class DiagnosticsView : public brls::Box {
public:
    explicit DiagnosticsView(PatcherState* state)
        : m_state(state), m_alive(std::make_shared<std::atomic<bool>>(true)) {
        this->setAxis(brls::Axis::COLUMN);
        this->setAlignItems(brls::AlignItems::STRETCH);

        auto* scroll = new brls::ScrollingFrame();
        scroll->setGrow(1.0f);

        auto* content = new brls::Box(brls::Axis::COLUMN);
        content->setPadding(24, 60, 32, 60);

        auto* bar = new brls::Box(brls::Axis::ROW);
        bar->setMarginBottom(16);
        bar->setAlignItems(brls::AlignItems::CENTER);

        m_retestBtn = new brls::Button();
        m_retestBtn->setStyle(&brls::BUTTONSTYLE_PRIMARY);
        m_retestBtn->setText(openpak_tr(STR_HINT_RETEST));
        m_retestBtn->setMarginRight(12);
        m_retestBtn->registerClickAction([this](brls::View*) {
            runDiagnosticsAsync();
            return true;
        });
        bar->addView(m_retestBtn);

        m_repairBtn = new brls::Button();
        m_repairBtn->setStyle(&brls::BUTTONSTYLE_DEFAULT);
        m_repairBtn->setText(openpak_tr(STR_HINT_REPAIR_NET));
        m_repairBtn->setMarginRight(12);
        m_repairBtn->registerClickAction([this](brls::View*) {
            confirmRepairDialog();
            return true;
        });
        bar->addView(m_repairBtn);

        m_syncClockBtn = new brls::Button();
        m_syncClockBtn->setStyle(&brls::BUTTONSTYLE_DEFAULT);
        m_syncClockBtn->setText(openpak_tr(STR_HINT_SYNC_CLOCK));
        m_syncClockBtn->setMarginRight(12);
        m_syncClockBtn->setVisibility(brls::Visibility::GONE);
        m_syncClockBtn->registerClickAction([this](brls::View*) {
            syncClockFromDiagnostics();
            return true;
        });
        bar->addView(m_syncClockBtn);

        m_saveBtn = new brls::Button();
        m_saveBtn->setStyle(&brls::BUTTONSTYLE_BORDERED);
        m_saveBtn->setText(openpak_tr(STR_HINT_SAVE_REPORT));
        m_saveBtn->registerClickAction([this](brls::View*) {
            saveDiagnosticsReport();
            return true;
        });
        bar->addView(m_saveBtn);
        content->addView(bar);

        m_recommendBox = new brls::Box(brls::Axis::COLUMN);
        content->addView(m_recommendBox);

        auto* hdr = new brls::Header();
        hdr->setTitle(openpak_tr(STR_DIAG_TITLE));
        content->addView(hdr);

        for (int i = 0; i < DIAG_ROWS; ++i) {
            m_rows[i] = makeInfoRow(diag_label_ui(i), "Checking...");
            content->addView(m_rows[i]);
        }

        auto* adviceHdr = new brls::Header();
        adviceHdr->setTitle("Summary");
        adviceHdr->setMarginTop(14);
        content->addView(adviceHdr);

        m_adviceLbl = new brls::Label();
        m_adviceLbl->setText(openpak_tr(STR_TESTING_NET));
        m_adviceLbl->setFontSize(17);
        m_adviceLbl->setMarginTop(4);
        content->addView(m_adviceLbl);

        m_disclaimerLbl = new brls::Label();
        m_disclaimerLbl->setText(openpak_tr(STR_DIAG_DISCLAIMER));
        m_disclaimerLbl->setFontSize(14);
        m_disclaimerLbl->setTextColor(subtitleColor());
        m_disclaimerLbl->setMarginTop(6);
        content->addView(m_disclaimerLbl);

        auto* infoHdr = new brls::Header();
        infoHdr->setTitle("Console & Network Information");
        content->addView(infoHdr);

        std::string fw, net_note, stock_ver;
        int emu = -1;
        openpak_stock_state stock_st = OPENPAK_STOCK_OK;
        openpak_home_info home_inf{};
        int saved_bm = -1, hek_ab = -1;
        {
            std::lock_guard<std::mutex> lk(m_state->mu);
            fw = m_state->firmware;
            emu = m_state->running_emummc;
            net_note = m_state->net_note;
            stock_st = m_state->stock_state;
            stock_ver = m_state->stock_version;
            home_inf = m_state->home_info;
            saved_bm = m_state->saved_boot_mode;
            hek_ab = m_state->hekate_autoboot;
        }
        const openpak_policy* pol = openpak_active_policy();
        long long ceil_ver = openpak_ceiling_current()->version;

        content->addView(makeInfoRow("Patcher Version", "v" OPENPAK_VERSION));
        content->addView(makeInfoRow("Switch Firmware", fw.empty() ? "Unknown" : fw));
        content->addView(makeInfoRow("Stock Atmosphère", stockStateLabel(stock_st, stock_ver)));
        content->addView(makeInfoRow("HOME Menu", customHomeLabel(home_inf)));
        content->addView(makeInfoRow("Boot Environment", emu == 1 ? "emuMMC" : emu == 0 ? "sysMMC" : "Unknown"));
        std::string hekInfo = (saved_bm >= 0) ? bootModeName(static_cast<openpak_boot_mode>(saved_bm))
                            : (hek_ab == 1) ? "Auto Boot enabled"
                            : (hek_ab == 0) ? "Launch menu (no Auto Boot)"
                            : "More configs only";
        content->addView(makeInfoRow("Hekate Startup", hekInfo));
        content->addView(makeInfoRow("System Language", activeGuideLang()));

        char rules_buf[160];
        if (pol->sequence) {
            std::snprintf(rules_buf, sizeof(rules_buf), "%d rules (%s, rev %lld)",
                          pol->count, sourceLabel(pol->source), static_cast<long long>(pol->sequence));
        } else {
            std::snprintf(rules_buf, sizeof(rules_buf), "%d rules (%s)",
                          pol->count, sourceLabel(pol->source));
        }
        content->addView(makeInfoRow("Active Network Rules", rules_buf));
        content->addView(makeInfoRow("Signed Ceiling", ceil_ver ? ("v" + std::to_string(ceil_ver)) : "Built-in"));
        if (!net_note.empty()) {
            content->addView(makeInfoRow("Last Online Check", net_note));
        }

        int consent_idx = 0;
        report_consent cur_c = openpak_report_consent();
        if (cur_c == REPORT_ALWAYS) consent_idx = 1;
        else if (cur_c == REPORT_NEVER) consent_idx = 2;

        auto* consentCell = new brls::SelectorCell();
        consentCell->init(
            "Crash & Failure Reports",
            { "Ask every time", "Always send", "Never send" },
            consent_idx,
            [](int idx) {
                if (idx == 0) openpak_report_set_consent(REPORT_ASK);
                else if (idx == 1) openpak_report_set_consent(REPORT_ALWAYS);
                else if (idx == 2) openpak_report_set_consent(REPORT_NEVER);
                brls::Application::notify("Report preference updated.");
            });
        content->addView(consentCell);

        scroll->setContentView(content);
        this->addView(scroll);

        registerAction(openpak_tr(STR_HINT_RETEST), brls::ControllerButton::BUTTON_Y, [this](brls::View*) {
            runDiagnosticsAsync();
            return true;
        });

        runDiagnosticsAsync();
    }

    ~DiagnosticsView() override {
        m_alive->store(false);
    }

private:
    PatcherState* m_state = nullptr;
    std::shared_ptr<std::atomic<bool>> m_alive;
    diagnostics m_result{};
    bool m_hasResult = false;

    brls::Button* m_retestBtn = nullptr;
    brls::Button* m_repairBtn = nullptr;
    brls::Button* m_syncClockBtn = nullptr;
    brls::Button* m_saveBtn = nullptr;
    brls::Box* m_recommendBox = nullptr;
    brls::DetailCell* m_rows[DIAG_ROWS]{};
    brls::Label* m_adviceLbl = nullptr;
    brls::Label* m_disclaimerLbl = nullptr;

    void runDiagnosticsAsync() {
        m_adviceLbl->setText(openpak_tr(STR_TESTING_NET));
        for (int i = 0; i < DIAG_ROWS; ++i) {
            m_rows[i]->setDetailText("Checking...");
        }
        safeClearBox(m_recommendBox, m_retestBtn);

        bool enabled = false, pending = false;
        std::string ip;
        {
            std::lock_guard<std::mutex> lk(m_state->mu);
            enabled = m_state->enabled;
            pending = m_state->pending_reboot;
            ip = m_state->ip;
        }

        auto alive = m_alive;
        // Only the UI callback may touch this view. The network check can
        // finish after the user has left Diagnostics.
        auto complete = [this, alive](const diagnostics& res) {
            if (!alive->load()) return;
            if (res.clock_detail.state != OPENPAK_CLOCK_UNKNOWN) {
                {
                    std::lock_guard<std::mutex> lk(m_state->mu);
                    m_state->clock_status = res.clock_detail;
                }
                m_state->notify();
            }
            m_result = res;
            m_hasResult = true;
            renderDiagnostics();
        };
        m_state->spawnWorker([complete, enabled, pending, ip]() {
            diagnostics res{};
            res.enabled = enabled;
            res.hosts_ok = enabled && openpak_hosts_match(ip.c_str());
            res.reboot = pending;
            {
                std::lock_guard<std::mutex> nlk(networkMutex());
                diag_run(&res);
            }
            brls::sync([complete, res]() { complete(res); });
        });
    }

    void renderDiagnostics() {
        for (int i = 0; i < DIAG_ROWS; ++i) {
            if (i == 2 && m_result.clock == CLOCK_OUT_OF_SYNC) {
                char skew[64]{};
                openpak_clock_format_skew(&m_result.clock_detail, skew, sizeof(skew));
                if (skew[0]) {
                    m_rows[i]->setDetailText(std::string(diag_value_ui(&m_result, i)) + " (" + skew + ")");
                    continue;
                }
            }
            m_rows[i]->setDetailText(diag_value_ui(&m_result, i));
        }
        m_adviceLbl->setText(diag_advice_ui(&m_result));

        bool fw_ok = false, enabled = false, assets = false, pending = false;
        int pkg_old = 0;
        openpak_stock_state stock_st = OPENPAK_STOCK_OK;
        std::string ksp_n, loader_n;
        {
            std::lock_guard<std::mutex> lk(m_state->mu);
            fw_ok = m_state->fw_supported;
            enabled = m_state->enabled;
            assets = m_state->assets_ready;
            pending = m_state->pending_reboot;
            pkg_old = m_state->pkg_outdated;
            stock_st = m_state->stock_state;
            ksp_n = m_state->ksp_note;
            loader_n = m_state->loader_note;
        }
        m_repairBtn->setVisibility((enabled && assets && fw_ok && !pending)
            ? brls::Visibility::VISIBLE : brls::Visibility::GONE);
        m_syncClockBtn->setVisibility((m_result.online || m_result.clock == CLOCK_OUT_OF_SYNC)
            ? brls::Visibility::VISIBLE : brls::Visibility::GONE);
        m_syncClockBtn->setStyle(m_result.clock == CLOCK_OUT_OF_SYNC
            ? &brls::BUTTONSTYLE_PRIMARY : &brls::BUTTONSTYLE_DEFAULT);

        safeClearBox(m_recommendBox, m_retestBtn);
        const GuideEntry* rec = recommendGuideForDiagnostics(&m_result, fw_ok, pkg_old, ksp_n, loader_n);
        if (!rec && stock_st != OPENPAK_STOCK_OK) {
            rec = findGuideBySlug("03-fix-unknown-package3");
        }
        if (rec) {
            auto* recHdr = new brls::Header();
            recHdr->setTitle(std::string("Suggested Fix Guide: ") + rec->title);
            m_recommendBox->addView(recHdr);

            auto* desc = new brls::Label();
            desc->setText(std::string(rec->summary) + "\nStill stuck? Ask in OpenPak Community (" + communityHelpChannel() + ").");
            desc->setFontSize(15);
            desc->setTextColor(subtitleColor());
            desc->setMarginBottom(8);
            m_recommendBox->addView(desc);

            auto* btn = new brls::Button();
            btn->setStyle(&brls::BUTTONSTYLE_DEFAULT);
            btn->setText("Watch Fix Video");
            btn->setMarginBottom(16);
            btn->registerClickAction([rec](brls::View*) { openGuideModal(*rec); return true; });
            m_recommendBox->addView(btn);
        }
    }

    void syncClockFromDiagnostics() {
        brls::Application::notify(openpak_tr(STR_CLOCK_SYNCING));
        auto alive = m_alive;
        m_state->syncClockAsync([this, alive](bool ok, const std::string& err) {
            if (!alive->load()) return;
            if (ok) {
                brls::Application::notify(openpak_tr(STR_CLOCK_SYNCED));
                runDiagnosticsAsync();
            } else {
                brls::Application::notify(err.empty() ? openpak_tr(STR_CLOCK_SYNC_FAILED) : err);
            }
        });
    }

    void confirmRepairDialog() {
        auto* dlg = new brls::Dialog(
            std::string(openpak_tr(STR_DIAG_CONFIRM_REPAIR)) + "\n\n" + openpak_tr(STR_DIAG_CONFIRM_BAK));
        dlg->setCancelable(true);
        dlg->addButton(openpak_tr(STR_HINT_CONFIRM_REPAIR), [this]() {
            std::string ip;
            {
                std::lock_guard<std::mutex> lk(m_state->mu);
                ip = m_state->ip;
            }
            char err[256]{};
            if (openpak_enable(ip.c_str(), err, sizeof(err)) && openpak_hosts_match(ip.c_str())) {
                {
                    std::lock_guard<std::mutex> lk(m_state->mu);
                    m_state->pending_reboot = true;
                }
                brls::Application::notify(openpak_tr(STR_DIAG_REPAIRED));
                runDiagnosticsAsync();
            } else {
                brls::Application::notify(openpak_tr(STR_DIAG_REPAIR_INCOMPLETE));
            }
        });
        dlg->addButton(openpak_tr(STR_HINT_CANCEL), []() {});
        dlg->open();
    }

    void saveDiagnosticsReport() {
        if (!m_hasResult) {
            brls::Application::notify("Run Diagnostics first.");
            return;
        }
        char report[768]{}, err[128]{};
        diag_report(&m_result, report, sizeof(report));
        mkdir(CONFIG_DIR, 0777);
        bool saved = openpak_write_file_atomic(
            CONFIG_DIR "/diagnostics.txt", report, std::strlen(report), err, sizeof(err));
        brls::Application::notify(openpak_tr(saved ? STR_DIAG_SAVED_OK : STR_DIAG_SAVE_FAILED));
    }
};

class DiagnosticsActivity : public brls::Activity {
public:
    explicit DiagnosticsActivity(std::shared_ptr<PatcherState> state)
        : m_state(std::move(state)) {}

    brls::View* createContentView() override {
        auto* frame = new brls::AppletFrame(new DiagnosticsView(m_state.get()));
        frame->setTitle(openpak_tr(STR_DIAG_TITLE));
        return frame;
    }

private:
    std::shared_ptr<PatcherState> m_state;
};

// ============================================================================
// Dedicated HOME Screen Settings (Instant Live Apply + Theme Selector)
// ============================================================================
class HomeSettingsView : public brls::Box {
public:
    explicit HomeSettingsView(std::function<void()> onSaved = nullptr)
        : m_onSaved(std::move(onSaved)) {
        this->setAxis(brls::Axis::COLUMN);
        this->setAlignItems(brls::AlignItems::STRETCH);

        openpak_home_settings_load(&m_settings);

        auto* scroll = new brls::ScrollingFrame();
        scroll->setGrow(1.0f);

        auto* content = new brls::Box(brls::Axis::COLUMN);
        content->setPadding(24, 80, 28, 80);

        auto* intro = new brls::Label();
        intro->setText("Customize live game tiles, event alerts, and HOME bar icons. "
                       "Tile changes apply immediately on your HOME screen with no reboot needed.");
        intro->setFontSize(16);
        intro->setTextColor(subtitleColor());
        intro->setMarginBottom(16);
        content->addView(intro);

        // Live preview card (tile + bottom-bar icon theme)
        auto* card = new brls::Box(brls::Axis::ROW);
        card->setAlignItems(brls::AlignItems::CENTER);
        card->setPadding(16, 22, 16, 22);
        card->setMarginBottom(18);
        card->setCornerRadius(10);
        card->setBackgroundColor(brls::Application::getTheme()["brls/sidebar/background"]);

        m_tilePreview = new BadgeTilePreviewView(m_settings, 136.0f);
        card->addView(m_tilePreview);

        auto* mid = new brls::Box(brls::Axis::COLUMN);
        mid->setGrow(1.0f);
        mid->setMarginLeft(22);
        mid->setMarginRight(20);

        auto* prevHdr = new brls::Label();
        prevHdr->setText("LIVE HOME PREVIEW");
        prevHdr->setFontSize(14);
        prevHdr->setTextColor(brls::Application::getTheme()["brls/accent"]);
        prevHdr->setMarginBottom(6);
        mid->addView(prevHdr);

        m_hintLabel = new brls::Label();
        m_hintLabel->setFontSize(14);
        m_hintLabel->setTextColor(subtitleColor());
        mid->addView(m_hintLabel);

        card->addView(mid);

        auto* barCol = new brls::Box(brls::Axis::COLUMN);
        barCol->setAlignItems(brls::AlignItems::CENTER);

        auto* barHdr = new brls::Label();
        barHdr->setText("HOME BAR ICONS");
        barHdr->setFontSize(13);
        barHdr->setTextColor(subtitleColor());
        barHdr->setMarginBottom(6);
        barCol->addView(barHdr);

        m_barPreview = new HomeBarPreviewView(m_settings.home_theme);
        barCol->addView(m_barPreview);
        card->addView(barCol);

        content->addView(card);

        // Live tile & alert toggles
        auto* liveHdr = new brls::Header();
        liveHdr->setTitle("Live Game Tiles & Alerts (Instant — No Reboot)");
        content->addView(liveHdr);

        m_cellBadges = addToggle(content, "Online player count badge",
            "Shows how many OpenPak players are currently online in the top-left corner of game tiles.",
            m_settings.badges, [this](bool v) { m_settings.badges = v; saveAndApply(false); });

        m_cellFriends = addToggle(content, "Highlight games friends are playing",
            "Replaces the green dot with a cyan person icon when a friend is playing that game.",
            m_settings.friends, [this](bool v) { m_settings.friends = v; saveAndApply(false); });

        m_cellEvents = addToggle(content, "Live event tags",
            "Shows a purple E in the top-right corner when a weekend event or tournament is active.",
            m_settings.event_tags, [this](bool v) { m_settings.event_tags = v; saveAndApply(false); });

        m_cellUpdates = addToggle(content, "Game and app update badges",
            "Shows an amber arrow in the bottom-right corner when a game or app update is available.",
            m_settings.update_badges, [this](bool v) { m_settings.update_badges = v; saveAndApply(false); });

        m_cellSupported = addToggle(content, "Game support status",
            "Shows a green L for Live, teal B for Beta or amber A for Alpha in the bottom-left corner.",
            m_settings.supported_marks, [this](bool v) { m_settings.supported_marks = v; saveAndApply(false); });

        m_cellToasts = addToggle(content, "Live event pop-up alerts",
            "Shows a quick top-left HOME notification whenever a new OpenPak live event starts.",
            m_settings.toasts, [this](bool v) { m_settings.toasts = v; saveAndApply(false); });

        // HOME bar icon theme
        auto* lookHdr = new brls::Header();
        lookHdr->setTitle("HOME Bar Appearance (Applies After Reboot)");
        lookHdr->setMarginTop(14);
        content->addView(lookHdr);

        m_cellTheme = new brls::SelectorCell();
        m_cellTheme->init(
            "HOME bar icon theme",
            { "OpenPak Classic", "Midnight Minimal", "Vibrant Neon", "Stock Nintendo Icons" },
            m_settings.home_theme,
            [this](int selected) {
                m_settings.home_theme = selected;
                saveAndApply(true);
            });
        m_cellTheme->getFocusEvent()->subscribe([this](brls::View*) {
            if (m_hintLabel) {
                m_hintLabel->setText("Choose colors for the OpenPak eShop, Community, and Rewards HOME buttons, or keep Nintendo's stock icons.");
            }
        });
        content->addView(m_cellTheme);

        // Reset defaults
        auto* resetCell = new brls::DetailCell();
        resetCell->setText("Reset HOME settings to defaults");
        resetCell->setDetailText("Classic");
        resetCell->registerClickAction([this](brls::View*) {
            openpak_home_settings_defaults(&m_settings);
            syncControls();
            saveAndApply(true);
            return true;
        });
        resetCell->getFocusEvent()->subscribe([this](brls::View*) {
            if (m_hintLabel) {
                m_hintLabel->setText("Restores the recommended OpenPak HOME defaults and Classic icon theme.");
            }
        });
        content->addView(resetCell);

        scroll->setContentView(content);
        this->addView(scroll);

        scroll->registerAction(openpak_tr(STR_HINT_BACK), brls::ControllerButton::BUTTON_B, [this](brls::View*) {
            this->dismiss();
            return true;
        });

        refreshPreview();
        brls::Application::giveFocus(m_cellBadges);
    }

private:
    openpak_home_settings m_settings{};
    std::function<void()> m_onSaved;
    BadgeTilePreviewView* m_tilePreview = nullptr;
    HomeBarPreviewView*   m_barPreview  = nullptr;
    brls::Label*          m_hintLabel   = nullptr;
    brls::BooleanCell*    m_cellBadges    = nullptr;
    brls::BooleanCell*    m_cellFriends   = nullptr;
    brls::BooleanCell*    m_cellEvents    = nullptr;
    brls::BooleanCell*    m_cellUpdates   = nullptr;
    brls::BooleanCell*    m_cellSupported = nullptr;
    brls::BooleanCell*    m_cellToasts    = nullptr;
    brls::SelectorCell*   m_cellTheme     = nullptr;

    brls::BooleanCell* addToggle(brls::Box* parent, const std::string& title, const std::string& hint,
                                 bool initial, std::function<void(bool)> onChanged) {
        auto* cell = new brls::BooleanCell();
        cell->init(title, initial, std::move(onChanged));
        cell->getFocusEvent()->subscribe([this, hint](brls::View*) {
            if (m_hintLabel) m_hintLabel->setText(hint);
        });
        parent->addView(cell);
        return cell;
    }

    void syncControls() {
        if (m_cellBadges)    m_cellBadges->setOn(m_settings.badges, false);
        if (m_cellFriends)   m_cellFriends->setOn(m_settings.friends, false);
        if (m_cellEvents)    m_cellEvents->setOn(m_settings.event_tags, false);
        if (m_cellUpdates)   m_cellUpdates->setOn(m_settings.update_badges, false);
        if (m_cellSupported) m_cellSupported->setOn(m_settings.supported_marks, false);
        if (m_cellToasts)    m_cellToasts->setOn(m_settings.toasts, false);
        if (m_cellTheme)     m_cellTheme->setSelection(m_settings.home_theme, true);
    }

    void refreshPreview() {
        if (m_tilePreview) m_tilePreview->setSettings(m_settings);
        if (m_barPreview)  m_barPreview->setTheme(m_settings.home_theme);
    }

    void saveAndApply(bool fromThemeAction) {
        refreshPreview();
        bool themeChanged = false;
        if (openpak_home_settings_apply_live(&m_settings, &themeChanged)) {
            if (themeChanged || fromThemeAction) {
                brls::Application::notify("Saved! Icon theme takes effect after reboot.");
            } else {
                brls::Application::notify("Updated live on HOME — no reboot needed.");
            }
            if (m_onSaved) m_onSaved();
        } else {
            brls::Application::notify("Could not save HOME settings. Check your SD card.");
        }
    }
};

class HomeSettingsActivity : public brls::Activity {
public:
    explicit HomeSettingsActivity(std::function<void()> onSaved = nullptr)
        : m_onSaved(std::move(onSaved)) {}

    brls::View* createContentView() override {
        auto* frame = new brls::AppletFrame(new HomeSettingsView(m_onSaved));
        frame->setTitle("OpenPak HOME Settings");
        return frame;
    }

private:
    std::function<void()> m_onSaved;
};

// ============================================================================
// Main Full-Screen Setup Wizard
// ============================================================================
class WizardView : public brls::Box {
public:
    explicit WizardView(std::shared_ptr<PatcherState> state)
        : m_state(std::move(state)), m_alive(std::make_shared<std::atomic<bool>>(true)) {
        this->setAxis(brls::Axis::COLUMN);
        this->setAlignItems(brls::AlignItems::STRETCH);

        {
            std::lock_guard<std::mutex> lk(m_state->mu);
            m_wantOpenPak = true;
            m_wantHoc = m_state->hoc_active;
            if (m_state->enabled) {
                m_mmcTarget = openpak_detected_mmc_target();
            } else if (m_state->running_emummc == 1 || m_state->emummc_configured) {
                m_mmcTarget = OPENPAK_MMC_EMUMMC;
            } else if (m_state->running_emummc == 0) {
                m_mmcTarget = OPENPAK_MMC_SYSMMC;
            } else {
                m_mmcTarget = OPENPAK_MMC_BOTH;
            }
            // Smart default for Hekate startup: preserve last choice, else match existing Auto Boot.
            if (m_state->saved_boot_mode >= 0 && m_state->saved_boot_mode <= OPENPAK_BOOT_MORE_CONFIGS) {
                m_bootMode = static_cast<openpak_boot_mode>(m_state->saved_boot_mode);
            } else if (m_state->hekate_autoboot == 1) {
                m_bootMode = OPENPAK_BOOT_AUTOBOOT;
            } else if (m_state->hekate_autoboot == 0) {
                m_bootMode = OPENPAK_BOOT_LAUNCH_ONLY;
            } else {
                m_bootMode = OPENPAK_BOOT_MORE_CONFIGS;
            }
            m_optFetchd = !m_state->enabled || fileExists("/atmosphere/openpak-fetchd.auto");
            openpak_home_settings_load(&m_homeSettings);
            m_optBadges = openpak_online_badges_enabled();
        }

        auto* scroll = new brls::ScrollingFrame();
        scroll->setGrow(1.0f);

        auto* content = new brls::Box(brls::Axis::COLUMN);
        content->setPadding(30, 88, 28, 88);

        m_alertBox = new brls::Box(brls::Axis::COLUMN);
        content->addView(m_alertBox);

        m_progress = new brls::Label();
        m_progress->setFontSize(22);
        getAppletFrameItem()->setHintView(m_progress);

        m_stepHeader = new brls::Label();
        m_stepHeader->setFontSize(28);
        m_stepHeader->setMarginBottom(10);
        content->addView(m_stepHeader);

        m_summary = new brls::Label();
        m_summary->setFontSize(17);
        m_summary->setTextColor(subtitleColor());
        m_summary->setMarginBottom(18);
        content->addView(m_summary);

        m_stepBody = new brls::Box(brls::Axis::COLUMN);
        content->addView(m_stepBody);

        m_aboutHost = new brls::Box(brls::Axis::COLUMN);
        content->addView(m_aboutHost);

        scroll->setContentView(content);
        this->addView(scroll);

        m_scroll = scroll;
        scroll->registerAction("HOME Settings", brls::ControllerButton::BUTTON_X, [this](brls::View*) {
            brls::Application::pushActivity(new HomeSettingsActivity([this]() {
                openpak_home_settings_load(&m_homeSettings);
                m_optBadges = openpak_online_badges_enabled();
            }));
            return true;
        });
        scroll->registerAction(openpak_tr(STR_HINT_DIAGNOSTICS), brls::ControllerButton::BUTTON_Y, [this](brls::View*) {
            brls::Application::pushActivity(new DiagnosticsActivity(m_state));
            return true;
        });

        // B goes back inside the wizard; on Step 1 lets AppletFrame handle exit
        scroll->registerAction(openpak_tr(STR_HINT_BACK), brls::ControllerButton::BUTTON_B, [this](brls::View*) {
            if (m_step == STEP_ATMOSPHERE_CHECK || m_step == STEP_CUSTOM_HOME_WARN) {
                m_step = STEP_NETWORK;
                renderStep(true);
                return true;
            }
            if (m_step == STEP_EXPERIENCE) {
                m_step = STEP_NETWORK;
                renderStep(true);
                return true;
            }
            if (m_step == STEP_MMC) {
                m_step = STEP_EXPERIENCE;
                renderStep(true);
                return true;
            }
            if (m_step == STEP_HEKATE) {
                m_step = STEP_MMC;
                renderStep(true);
                return true;
            }
            if (m_step == STEP_ALBUM) {
                m_step = STEP_HEKATE;
                renderStep(true);
                return true;
            }
            if (m_step == STEP_UPDATES) {
                m_step = STEP_ALBUM;
                renderStep(true);
                return true;
            }
            if (m_step == STEP_BADGES) {
                m_step = STEP_UPDATES;
                renderStep(true);
                return true;
            }
            if (m_step == STEP_REVIEW) {
                m_step = m_wantOpenPak ? (m_optFetchd ? STEP_BADGES : STEP_UPDATES) : STEP_NETWORK;
                renderStep(true);
                return true;
            }
            this->dismiss();
            return true;
        });

        m_state->addListener(m_alive, [this]() {
            refreshStatusAndAlerts();
        });

        refreshStatusAndAlerts();
        renderStep(false);
    }

    ~WizardView() override {
        m_alive->store(false);
    }

private:
    enum Step {
        STEP_NETWORK = 0,
        STEP_EXPERIENCE = 1,
        STEP_MMC = 2,
        STEP_HEKATE = 3,
        STEP_ALBUM = 4,
        STEP_UPDATES = 5,
        STEP_BADGES = 6,
        STEP_REVIEW = 7,
        STEP_ATMOSPHERE_CHECK = 8,
        STEP_CUSTOM_HOME_WARN = 9,
        STEP_APPLYING = 10,
        STEP_DONE = 11,
    };

    std::shared_ptr<PatcherState> m_state;
    std::shared_ptr<std::atomic<bool>> m_alive;

    Step m_step = STEP_NETWORK;
    bool m_wantOpenPak = true;
    bool m_wantHoc = false;
    bool m_hocAccepted = false;
    bool m_hocImportTuning = false;
    HocPreview m_hocPreview{};
    bool m_hasHocPreview = false;
    openpak_mmc_target m_mmcTarget = OPENPAK_MMC_EMUMMC;
    openpak_boot_mode m_bootMode = OPENPAK_BOOT_LAUNCH_ONLY;
    bool m_optAlbum = true;
    bool m_optFetchd = true;
    bool m_optBadges = true;
    openpak_home_settings m_homeSettings{};

    bool m_lastSuccess = false;
    std::string m_lastHeadline;
    std::string m_lastError;

    brls::Label* m_summary = nullptr;
    brls::Box* m_aboutHost = nullptr;
    brls::Box* m_alertBox = nullptr;
    brls::ScrollingFrame* m_scroll = nullptr;
    brls::Box* m_statusPage = nullptr;
    brls::Label* m_progress = nullptr;
    brls::Label* m_stepHeader = nullptr;
    brls::Box* m_stepBody = nullptr;
    brls::View* m_selectedOption = nullptr;

    void setAboutCard(const AboutCardInfo& info) {
        if (!m_aboutHost) return;
        m_aboutHost->clearViews(true);
        m_aboutHost->addView(buildAboutCard(info));
        m_aboutHost->setVisibility(brls::Visibility::VISIBLE);
    }

    void setAboutCardWithTilePreview(const AboutCardInfo& info, const openpak_home_settings& previewCfg, const std::string& caption) {
        if (!m_aboutHost) return;
        m_aboutHost->clearViews(true);
        m_aboutHost->addView(buildAboutCardWithTilePreview(info, previewCfg, caption));
        m_aboutHost->setVisibility(brls::Visibility::VISIBLE);
    }

    void clearAboutCard() {
        if (!m_aboutHost) return;
        m_aboutHost->clearViews(true);
        m_aboutHost->setVisibility(brls::Visibility::GONE);
    }

    brls::View* addOptionRow(
        const std::string& heading,
        const std::string& detail,
        const AboutCardInfo& about,
        bool selected,
        std::function<void()> onClick,
        const std::string& actionHint = "Next") {
        auto* cell = new brls::RadioCell();
        cell->title->setText(heading);
        if (!detail.empty()) {
            auto* value = new brls::Label();
            value->setText(detail);
            value->setFontSize(18);
            value->setMarginRight(18);
            value->setTextColor(subtitleColor());
            cell->addView(value, 1);
        }
        cell->getFocusEvent()->subscribe([this, about](brls::View*) {
            setAboutCard(about);
        });
        cell->setSelected(selected);
        cell->registerClickAction([cb = std::move(onClick)](brls::View*) {
            cb();
            return true;
        });
        cell->updateActionHint(brls::BUTTON_A, actionHint);
        m_stepBody->addView(cell);
        if (selected) {
            m_selectedOption = cell;
            setAboutCard(about);
        }
        return cell;
    }

    brls::View* addBadgeOptionRow(
        const std::string& heading,
        const std::string& detail,
        const AboutCardInfo& about,
        const openpak_home_settings& previewCfg,
        const std::string& previewCaption,
        bool selected,
        std::function<void()> onClick) {
        auto* cell = new brls::RadioCell();
        cell->title->setText(heading);
        if (!detail.empty()) {
            auto* value = new brls::Label();
            value->setText(detail);
            value->setFontSize(18);
            value->setMarginRight(18);
            value->setTextColor(subtitleColor());
            cell->addView(value, 1);
        }
        cell->getFocusEvent()->subscribe([this, about, previewCfg, previewCaption](brls::View*) {
            setAboutCardWithTilePreview(about, previewCfg, previewCaption);
        });
        cell->setSelected(selected);
        cell->registerClickAction([cb = std::move(onClick)](brls::View*) {
            cb();
            return true;
        });
        cell->updateActionHint(brls::BUTTON_A, "Next");
        m_stepBody->addView(cell);
        if (selected) {
            m_selectedOption = cell;
            setAboutCardWithTilePreview(about, previewCfg, previewCaption);
        }
        return cell;
    }

    void refreshStatusAndAlerts() {
        bool enabled = false, fw_ok = false, assets = false, hoc_rec = true;
        bool has_rep = false, net_done = false, clock_syncing = false, stock_ok = false;
        int pkg_old = 0;
        openpak_clock_status clk{};
        std::string fw, ip, rep_msg;
        {
            std::lock_guard<std::mutex> lk(m_state->mu);
            enabled = m_state->enabled;
            fw_ok = m_state->fw_supported;
            assets = m_state->assets_ready;
            hoc_rec = m_state->hoc_recovered;
            pkg_old = m_state->pkg_outdated;
            stock_ok = m_state->stock_state == OPENPAK_STOCK_OK;
            fw = m_state->firmware;
            ip = m_state->ip;
            has_rep = m_state->has_saved_report;
            rep_msg = m_state->saved_report_msg;
            net_done = m_state->net_refresh_done;
            clk = m_state->clock_status;
            clock_syncing = m_state->clock_syncing;
        }

        safeClearBox(m_alertBox, m_stepBody);

        auto addAlert = [this](const std::string& text, const GuideEntry* guide) {
            auto* lbl = new brls::Label();
            lbl->setText(text);
            lbl->setFontSize(16);
            lbl->setMarginBottom(guide ? 6 : 12);
            m_alertBox->addView(lbl);

            if (guide) {
                auto* btn = new brls::Button();
                btn->setStyle(&brls::BUTTONSTYLE_DEFAULT);
                btn->setText(std::string("Watch Fix Video: ") + guide->title);
                btn->setMarginBottom(14);
                btn->registerClickAction([guide](brls::View*) {
                    openGuideModal(*guide);
                    return true;
                });
                m_alertBox->addView(btn);
            }
        };

        if (!hoc_rec) {
            addAlert(openpak_tr(STR_HOC_RECOVERY_FAILED), findGuideBySlug("10-openpak-hoc"));
        } else if (!assets) {
            addAlert(openpak_tr(STR_ASSETS_MISSING), nullptr);
        } else if (enabled && !fw_ok) {
            char buf[256];
            std::snprintf(buf, sizeof(buf), openpak_tr(STR_UNSUPPORTED_FW_LAUNCH), fw.c_str());
            addAlert(buf, findGuideBySlug("02-update-firmware-atmosphere"));
        } else if (enabled && pkg_old > 0 && stock_ok) {
            // A known older OpenPak package is upgraded by Apply setup.
            // Keep the repair guide on the separate stock Atmosphère check.
            addAlert(openpak_tr(STR_BOOT_PKG_OUTDATED), nullptr);
        } else if (enabled && net_done && redirectsChanged(ip)) {
            addAlert(openpak_tr(STR_REDIRECTS_CHANGED), nullptr);
        }

        if (clk.state == OPENPAK_CLOCK_OUT_OF_SYNC) {
            char skew[64]{}, buf[320]{};
            openpak_clock_format_skew(&clk, skew, sizeof(skew));
            std::snprintf(buf, sizeof(buf), openpak_tr(STR_CLOCK_ALERT), skew[0] ? skew : "out of sync");
            auto* lbl = new brls::Label();
            lbl->setText(buf);
            lbl->setFontSize(16);
            lbl->setMarginBottom(6);
            m_alertBox->addView(lbl);

            auto* syncBtn = new brls::Button();
            syncBtn->setStyle(&brls::BUTTONSTYLE_PRIMARY);
            syncBtn->setText(openpak_tr(clock_syncing ? STR_CLOCK_SYNCING : STR_HINT_SYNC_CLOCK));
            syncBtn->setMarginBottom(14);
            syncBtn->registerClickAction([this](brls::View*) {
                brls::Application::notify(openpak_tr(STR_CLOCK_SYNCING));
                auto alive = m_alive;
                m_state->syncClockAsync([alive](bool ok, const std::string& err) {
                    if (!alive->load()) return;
                    if (ok) {
                        brls::Application::notify(openpak_tr(STR_CLOCK_SYNCED));
                    } else {
                        brls::Application::notify(err.empty() ? openpak_tr(STR_CLOCK_SYNC_FAILED) : err);
                    }
                });
                return true;
            });
            m_alertBox->addView(syncBtn);
        }

        if (has_rep) {
            auto* lbl = new brls::Label();
            lbl->setText(rep_msg);
            lbl->setFontSize(16);
            lbl->setMarginBottom(8);
            m_alertBox->addView(lbl);

            auto* row = new brls::Box(brls::Axis::ROW);
            row->setMarginBottom(14);

            auto* sendBtn = new brls::Button();
            sendBtn->setStyle(&brls::BUTTONSTYLE_PRIMARY);
            sendBtn->setText(openpak_tr(STR_HINT_SEND));
            sendBtn->setMarginRight(10);
            sendBtn->registerClickAction([this](brls::View*) { handleReportAction(1); return true; });
            row->addView(sendBtn);

            auto* alwaysBtn = new brls::Button();
            alwaysBtn->setStyle(&brls::BUTTONSTYLE_DEFAULT);
            alwaysBtn->setText(openpak_tr(STR_HINT_ALWAYS));
            alwaysBtn->setMarginRight(10);
            alwaysBtn->registerClickAction([this](brls::View*) { handleReportAction(2); return true; });
            row->addView(alwaysBtn);

            auto* dropBtn = new brls::Button();
            dropBtn->setStyle(&brls::BUTTONSTYLE_BORDERED);
            dropBtn->setText(openpak_tr(STR_HINT_DONT_SEND));
            dropBtn->setMarginRight(10);
            dropBtn->registerClickAction([this](brls::View*) { handleReportAction(3); return true; });
            row->addView(dropBtn);

            auto* neverBtn = new brls::Button();
            neverBtn->setStyle(&brls::BUTTONSTYLE_BORDERED);
            neverBtn->setText(openpak_tr(STR_HINT_NEVER));
            neverBtn->registerClickAction([this](brls::View*) { handleReportAction(4); return true; });
            row->addView(neverBtn);

            m_alertBox->addView(row);
        }
    }

    void handleReportAction(int action) {
        if (action == 3) {
            openpak_report_discard_all();
            {
                std::lock_guard<std::mutex> lk(m_state->mu);
                m_state->has_saved_report = false;
            }
            brls::Application::notify(openpak_tr(STR_REPORT_DISCARDED));
            refreshStatusAndAlerts();
            return;
        }
        if (action == 4) {
            openpak_report_set_consent(REPORT_NEVER);
            openpak_report_discard_all();
            {
                std::lock_guard<std::mutex> lk(m_state->mu);
                m_state->has_saved_report = false;
            }
            brls::Application::notify(openpak_tr(STR_REPORT_DISABLED));
            refreshStatusAndAlerts();
            return;
        }
        if (action == 2) {
            openpak_report_set_consent(REPORT_ALWAYS);
        }
        brls::Application::notify(openpak_tr(STR_REPORT_SENDING));
        auto alive = m_alive;
        m_state->spawnWorker([this, alive]() {
            char msg[256]{};
            {
                std::lock_guard<std::mutex> nlk(networkMutex());
                openpak_report_send_all(msg, sizeof(msg));
            }
            {
                std::lock_guard<std::mutex> lk(m_state->mu);
                m_state->has_saved_report = false;
            }
            brls::sync([this, alive, msg_s = std::string(msg)]() {
                if (!alive->load()) return;
                brls::Application::notify(msg_s.empty() ? openpak_tr(STR_REPORT_SENT) : msg_s);
                refreshStatusAndAlerts();
            });
        });
    }

    void showHocDisclosureDialog(std::function<void()> onAccepted) {
        auto* root = new brls::Box(brls::Axis::COLUMN);
        root->setPadding(22, 26, 18, 26);
        root->setWidth(760);

        auto* title = new brls::Label();
        title->setText(openpak_tr(STR_HOC_WARN_TITLE));
        title->setFontSize(22);
        title->setMarginBottom(10);
        root->addView(title);

        static constexpr openpak_str_id kLines[] = {
            STR_HOC_WARN_L1, STR_HOC_WARN_L2, STR_HOC_WARN_L3,
            STR_HOC_WARN_L4, STR_HOC_WARN_L5, STR_HOC_WARN_L6,
        };
        for (auto id : kLines) {
            auto* l = new brls::Label();
            l->setText(openpak_tr(id));
            l->setFontSize(16);
            l->setMarginBottom(6);
            root->addView(l);
        }

        auto* dlg = new brls::Dialog(root);
        dlg->setCancelable(true);
        dlg->addButton(openpak_tr(STR_HINT_HOC_ACCEPT), [this, cb = std::move(onAccepted)]() {
            m_hocAccepted = true;
            cb();
        });
        dlg->addButton(openpak_tr(STR_HINT_CANCEL), []() {});
        dlg->open();
    }

    void showHocImportDialog(const HocPreview& p, std::function<void(bool importExisting)> onChosen) {
        auto* root = new brls::Box(brls::Axis::COLUMN);
        root->setPadding(22, 26, 18, 26);
        root->setWidth(760);

        auto* title = new brls::Label();
        title->setText(openpak_tr(STR_HOC_IMP_TITLE));
        title->setFontSize(22);
        title->setMarginBottom(8);
        root->addView(title);

        auto* pathLbl = new brls::Label();
        pathLbl->setText(p.path ? p.path : "");
        pathLbl->setFontSize(15);
        pathLbl->setTextColor(subtitleColor());
        pathLbl->setMarginBottom(10);
        root->addView(pathLbl);

        if (p.valid) {
            char buf[256];
            std::snprintf(buf, sizeof(buf), openpak_tr(STR_HOC_IMP_DIFF), p.build ? p.build : "");
            auto* l1 = new brls::Label(); l1->setText(buf); l1->setFontSize(16); l1->setMarginBottom(6); root->addView(l1);
            std::snprintf(buf, sizeof(buf), openpak_tr(STR_HOC_IMP_ROW1), p.timing, p.voltage);
            auto* l2 = new brls::Label(); l2->setText(buf); l2->setFontSize(16); l2->setMarginBottom(4); root->addView(l2);
            std::snprintf(buf, sizeof(buf), openpak_tr(STR_HOC_IMP_ROW2), p.uv, p.other);
            auto* l3 = new brls::Label(); l3->setText(buf); l3->setFontSize(16); l3->setMarginBottom(8); root->addView(l3);
            auto* l4 = new brls::Label(); l4->setText(openpak_tr(STR_HOC_IMP_RISK)); l4->setFontSize(15); l4->setTextColor(subtitleColor()); root->addView(l4);
        } else {
            auto* l1 = new brls::Label();
            l1->setText(openpak_tr(STR_HOC_IMP_UNAVAIL));
            l1->setFontSize(16);
            l1->setMarginBottom(6);
            root->addView(l1);
            auto* l2 = new brls::Label();
            l2->setText(openpak_tr(p.build ? STR_HOC_IMP_LIMITS : STR_HOC_IMP_UNKNOWN));
            l2->setFontSize(15);
            l2->setTextColor(subtitleColor());
            root->addView(l2);
        }

        auto* dlg = new brls::Dialog(root);
        dlg->setCancelable(true);
        if (p.valid) {
            dlg->addButton(openpak_tr(STR_HINT_IMPORT_TUNING), [cb = onChosen]() { cb(true); });
        }
        dlg->addButton(openpak_tr(STR_HINT_USE_BUNDLED), [cb = onChosen]() { cb(false); });
        dlg->addButton(openpak_tr(STR_HINT_CANCEL), []() {});
        dlg->open();
    }

    void renderStep(bool refocus) {
        const bool numbered = m_step <= STEP_REVIEW &&
                              (m_step != STEP_REVIEW || m_wantOpenPak);
        if (numbered) {
            const int totalSteps = m_optFetchd ? 8 : 7;
            const int displayStep = (!m_optFetchd && m_step == STEP_REVIEW) ? 7 : (static_cast<int>(m_step) + 1);
            m_progress->setText(std::to_string(displayStep) + "/" + std::to_string(totalSteps));
        } else {
            m_progress->setText("");
        }

        if (m_step == STEP_APPLYING || m_step == STEP_DONE) {
            showStatusPage();
            return;
        }
        m_scroll->setVisibility(brls::Visibility::VISIBLE);
        m_selectedOption = nullptr;
        safeClearBox(m_stepBody, this);
        clearAboutCard();

        bool enabled = false, hoc = false, fw_ok = false, assets = false, emu_cfg = false;
        int run_emu = -1, hek_ab = -1, saved_bm = -1;
        openpak_stock_state stock_st = OPENPAK_STOCK_OK;
        openpak_home_info home_inf{};
        std::string fw, stock_ver;
        {
            std::lock_guard<std::mutex> lk(m_state->mu);
            enabled = m_state->enabled;
            hoc = m_state->hoc_active;
            fw_ok = m_state->fw_supported;
            assets = m_state->assets_ready;
            emu_cfg = m_state->emummc_configured;
            run_emu = m_state->running_emummc;
            hek_ab = m_state->hekate_autoboot;
            saved_bm = m_state->saved_boot_mode;
            fw = m_state->firmware;
            stock_st = m_state->stock_state;
            stock_ver = m_state->stock_version;
            home_inf = m_state->home_info;
        }

        brls::View* firstFocus = nullptr;
        m_summary->setVisibility(brls::Visibility::VISIBLE);

        if (m_step == STEP_NETWORK) {
            m_stepHeader->setText("Choose a network");
            m_summary->setText("Connect your Switch to OpenPak, or remove OpenPak and go back to Nintendo.");

            std::string openpakDetail = enabled ? "Current" : "Recommended";
            std::string openpakDoes = "Sets up your Switch to connect to OpenPak for online play, OpenPak eShop, Community, and Rewards.";
            if (stock_st == OPENPAK_STOCK_CUSTOM) {
                openpakDetail = "Custom Atmosphère";
                openpakDoes = "Custom Atmosphère was detected on your SD card. Next screen shows how to switch safely to official Atmosphère 1.12.3.";
            } else if (stock_st == OPENPAK_STOCK_OUTDATED) {
                openpakDetail = "Update needed";
                openpakDoes = "An older Atmosphère version was detected. Next screen shows how to update to official Atmosphère 1.12.3.";
            } else if (stock_st == OPENPAK_STOCK_MISSING || stock_st == OPENPAK_STOCK_WRONG_SIZE) {
                openpakDetail = "Atmosphère required";
                openpakDoes = "Official Atmosphère 1.12.3 is needed first. Next screen shows how to set it up from a PC.";
            } else if (home_inf.kind != OPENPAK_HOME_STOCK) {
                std::string homeName = home_inf.name[0] ? std::string(home_inf.name) : std::string("a custom HOME setup");
                openpakDoes = "Connects your Switch to OpenPak while keeping " + homeName + " untouched.";
            }

            firstFocus = addOptionRow(
                "OpenPak",
                openpakDetail,
                { "ABOUT: OPENPAK",
                  openpakDoes,
                  "Never touches your saved games, installed titles, or your original Switch system files.",
                  "Reversible",
                  "You can switch back to Nintendo anytime from this screen — everything is cleanly undone." },
                m_wantOpenPak,
                [this, stock_st, home_kind = home_inf.kind]() {
                    m_wantOpenPak = true;
                    if (stock_st != OPENPAK_STOCK_OK) {
                        m_step = STEP_ATMOSPHERE_CHECK;
                    } else if (home_kind != OPENPAK_HOME_STOCK) {
                        m_step = STEP_CUSTOM_HOME_WARN;
                    } else {
                        m_step = STEP_EXPERIENCE;
                    }
                    renderStep(true);
                });

            addOptionRow(
                "Nintendo",
                !enabled ? "Current" : "Remove OpenPak",
                { "ABOUT: NINTENDO",
                  "Removes OpenPak and puts your Switch back to connecting to Nintendo normally.",
                  "Never deletes your games, saves, homebrew apps, or any of your own Hekate menu buttons.",
                  "Always available",
                  "Works on any Switch system version, even if you already updated your console." },
                !m_wantOpenPak,
                [this]() {
                    m_wantOpenPak = false;
                    m_wantHoc = false;
                    m_step = STEP_REVIEW;
                    renderStep(true);
                });

            if (enabled) {
                auto* hsCell = new brls::DetailCell();
                hsCell->setText("OpenPak HOME Settings");
                hsCell->setDetailText("Live badges & themes");
                hsCell->getFocusEvent()->subscribe([this](brls::View*) {
                    setAboutCard({
                        "ABOUT: OPENPAK HOME SETTINGS",
                        "Toggle live online counts, friend highlights, event tags, update arrows, pop-up alerts, and HOME bar icon themes.",
                        "Never restarts your console for live tile toggles — changes show up on HOME right away.",
                        "Quick tip",
                        "You can also press X from any setup screen to open HOME Settings directly."
                    });
                });
                hsCell->registerClickAction([this](brls::View*) {
                    brls::Application::pushActivity(new HomeSettingsActivity([this]() {
                        openpak_home_settings_load(&m_homeSettings);
                        m_optBadges = openpak_online_badges_enabled();
                    }));
                    return true;
                });
                hsCell->updateActionHint(brls::BUTTON_A, "Open");
                m_stepBody->addView(hsCell);
            }
        } else if (m_step == STEP_ATMOSPHERE_CHECK) {
            if (stock_st == OPENPAK_STOCK_CUSTOM) {
                m_stepHeader->setText("Custom Atmosphère detected");
                m_summary->setText(
                    "OpenPak found a custom Atmosphère install on your SD card. Official Atmosphère 1.12.3 "
                    "is required, and Switch Patcher will not overwrite custom files on the console.");
            } else if (stock_st == OPENPAK_STOCK_OUTDATED) {
                m_stepHeader->setText("Outdated Atmosphère detected");
                m_summary->setText(
                    "Your SD card has Atmosphère " +
                    (stock_ver.empty() ? std::string("an older version") : stock_ver) +
                    ". Update to official Atmosphère 1.12.3 from a PC before enabling OpenPak.");
            } else if (stock_st == OPENPAK_STOCK_WRONG_SIZE) {
                m_stepHeader->setText("Unsupported Atmosphère install");
                m_summary->setText(
                    "The Atmosphère file on your SD card doesn't match official Atmosphère 1.12.3. "
                    "Restore it from a PC before enabling OpenPak.");
            } else {
                m_stepHeader->setText("Official Atmosphère missing");
                m_summary->setText(
                    "Official Atmosphère 1.12.3 was not found on your SD card. "
                    "Install it from a PC before enabling OpenPak.");
            }

            m_stepBody->addView(makeStaticInfoRow("Detected on SD", stockStateLabel(stock_st, stock_ver)));
            m_stepBody->addView(makeStaticInfoRow("Required", "Official Atmosphère 1.12.3"));
            m_stepBody->addView(makeStaticInfoRow("Recommended fix", "OpenPak SD Tool on PC (backs up SD first)"));

            firstFocus = addOptionRow(
                "View PC Fix Steps",
                "Recommended",
                { "ABOUT: PC FIX STEPS",
                  "Shows step-by-step instructions to back up your SD card and install official Atmosphère with OpenPak SD Tool.",
                  "Does not write or modify anything on your Switch right now.",
                  "Safe update",
                  "Updating from a PC keeps your SD card backed up and avoids boot issues." },
                true,
                [stock_st, stock_ver]() {
                    showSdToolFixDialog(stock_st, stock_ver);
                },
                "Open");

            if (const auto* guide = findGuideBySlug("03-fix-unknown-package3")) {
                addOptionRow(
                    "Watch Fix Video",
                    "Guided walkthrough",
                    { "ABOUT: FIX VIDEO",
                      "Plays a short walkthrough showing how to restore official Atmosphère 1.12.3.",
                      "Does not change any files on your Switch.",
                      "Need help?",
                      "You can also ask in OpenPak Community if you get stuck." },
                    false,
                    [guide]() {
                        openGuideModal(*guide);
                    },
                    "Play");
            }

            if (enabled) {
                addOptionRow(
                    "Switch back to Nintendo",
                    "Remove OpenPak",
                    { "ABOUT: SWITCH TO NINTENDO",
                      "Removes OpenPak and puts your Switch back to connecting to Nintendo normally.",
                      "Never deletes your games, saves, or custom Hekate buttons.",
                      "Always allowed",
                      "You can remove OpenPak even without updating Atmosphère first." },
                    false,
                    [this]() {
                        m_wantOpenPak = false;
                        m_wantHoc = false;
                        m_step = STEP_REVIEW;
                        renderStep(true);
                    },
                    "Next");
            }
        } else if (m_step == STEP_CUSTOM_HOME_WARN) {
            std::string homeName = home_inf.name[0] ? std::string(home_inf.name) : std::string("Custom HOME");
            m_stepHeader->setText(homeName + " detected");
            if (home_inf.kind == OPENPAK_HOME_REPLACEMENT) {
                m_summary->setText(
                    "OpenPak will keep " + homeName + " untouched. Some built-in HOME icons won't appear "
                    "while a custom HOME menu is active, but online play and all OpenPak services still work.");
            } else {
                m_summary->setText(
                    "OpenPak will preserve your custom theme files, skipping visual changes where your theme "
                    "customizes the same area. Online play, OpenPak eShop, and Community still work.");
            }

            auto* cardBox = new brls::Box(brls::Axis::COLUMN);
            cardBox->setFocusable(true);
            cardBox->setHideHighlight(true);
            cardBox->addView(makeStaticInfoRow("Detected on SD", customHomeLabel(home_inf)));
            cardBox->addView(makeStaticInfoRow("Skipped visuals", customHomeMissingFeatures(home_inf)));
            cardBox->addView(makeStaticInfoRow("Still works", "Online play, OpenPak eShop, Community, Cloud Saves & News"));
            cardBox->registerAction("Continue setup", brls::BUTTON_A, [this](brls::View*) {
                m_step = STEP_EXPERIENCE;
                renderStep(true);
                return true;
            });
            m_stepBody->addView(cardBox);
            firstFocus = cardBox;
        } else if (m_step == STEP_EXPERIENCE) {
            m_stepHeader->setText("Choose console speed mode");
            m_summary->setText("Standard keeps normal Switch speeds. Horizon-OC adds optional overclocking support.");

            firstFocus = addOptionRow(
                "Standard",
                (enabled && !hoc) ? "Current" : "Recommended",
                { "ABOUT: STANDARD",
                  "Runs your Switch at normal, official speeds with no extra tuning tools.",
                  "Never changes your Switch speeds or touches any overclocking setup you already use.",
                  "Best for",
                  "Most players — best stability and battery life." },
                !m_wantHoc,
                [this]() {
                    m_wantHoc = false;
                    m_hocImportTuning = false;
                    m_step = STEP_MMC;
                    renderStep(true);
                });

            addOptionRow(
                "OpenPak + Horizon-OC",
                (enabled && hoc) ? "Current · Experimental" : "Experimental",
                { "ABOUT: OPENPAK + HORIZON-OC",
                  "Adds optional Horizon-OC support so you can boost game performance with your own tuning settings.",
                  "Never erases your existing Horizon-OC profiles and backs up previous files automatically.",
                  "Caution",
                  "High overclock settings can cause crashes — keep a backup of your SD card before trying it." },
                m_wantHoc,
                [this]() {
                    auto proceedHoc = [this]() {
                        m_wantHoc = true;
                        m_hasHocPreview = openpak_hoc_preview(&m_hocPreview);
                        if (m_hasHocPreview) {
                            showHocImportDialog(m_hocPreview, [this](bool importExisting) {
                                m_hocImportTuning = importExisting;
                                m_step = STEP_MMC;
                                renderStep(true);
                            });
                        } else {
                            m_hocImportTuning = false;
                            m_step = STEP_MMC;
                            renderStep(true);
                        }
                    };
                    if (!m_hocAccepted && !openpak_hoc_accepted()) {
                        showHocDisclosureDialog(proceedHoc);
                    } else {
                        proceedHoc();
                    }
                });
        } else if (m_step == STEP_MMC) {
            std::string det = "Currently running on ";
            det += (run_emu == 1) ? "emuMMC" : (run_emu == 0) ? "sysMMC" : "Unknown";
            det += emu_cfg ? "  ·  emuMMC found on your SD card." : "  ·  no emuMMC found on SD card.";

            m_stepHeader->setText("Where should OpenPak be active?");
            m_summary->setText(det);

            firstFocus = addOptionRow(
                "emuMMC Only",
                (run_emu == 1 || emu_cfg) ? "Recommended" : "",
                { "ABOUT: EMUMMC ONLY",
                  "Turns on OpenPak only on your SD card system (emuMMC).",
                  "Leaves your internal Switch system completely untouched for normal Nintendo play.",
                  "Best for",
                  "Anyone using emuMMC who wants OpenPak kept separate from Nintendo." },
                m_mmcTarget == OPENPAK_MMC_EMUMMC,
                [this]() {
                    m_mmcTarget = OPENPAK_MMC_EMUMMC;
                    m_step = STEP_HEKATE;
                    renderStep(true);
                });

            addOptionRow(
                "sysMMC Only",
                (run_emu == 0 && !emu_cfg) ? "Recommended" : "",
                { "ABOUT: SYSMMC ONLY",
                  "Turns on OpenPak on your internal Switch system (sysMMC).",
                  "Doesn't change any SD card emuMMC setup.",
                  "Best for",
                  "Consoles that don't use emuMMC." },
                m_mmcTarget == OPENPAK_MMC_SYSMMC,
                [this]() {
                    m_mmcTarget = OPENPAK_MMC_SYSMMC;
                    m_step = STEP_HEKATE;
                    renderStep(true);
                });

            addOptionRow(
                "Both (emuMMC + sysMMC)",
                "",
                { "ABOUT: BOTH SYSTEMS",
                  "Turns on OpenPak on both your SD card system and your internal Switch system.",
                  "Never affects starting your Switch normally into regular Nintendo mode.",
                  "Good to know",
                  "Pick this only if you want OpenPak active on both sides." },
                m_mmcTarget == OPENPAK_MMC_BOTH,
                [this]() {
                    m_mmcTarget = OPENPAK_MMC_BOTH;
                    m_step = STEP_HEKATE;
                    renderStep(true);
                });
        } else if (m_step == STEP_HEKATE) {
            m_stepHeader->setText("How should Hekate start OpenPak?");
            if (hek_ab == 1) {
                m_summary->setText("Hekate Auto Boot is currently on. Setting OpenPak as the default keeps your Switch starting automatically.");
            } else if (hek_ab == 0) {
                m_summary->setText("Hekate Auto Boot is currently off. Adding OpenPak to your Launch menu keeps your startup menu the same.");
            } else {
                m_summary->setText("No Hekate Launch menu was found on your SD card. More configs is ready to use without creating extra files.");
            }

            auto badgeFor = [saved_bm, hek_ab](openpak_boot_mode mode, const char* fallback) -> std::string {
                if (saved_bm == static_cast<int>(mode)) return "Current";
                if (saved_bm < 0) {
                    if (mode == OPENPAK_BOOT_AUTOBOOT && hek_ab == 1) return "Recommended";
                    if (mode == OPENPAK_BOOT_LAUNCH_ONLY && hek_ab == 0) return "Recommended";
                    if (mode == OPENPAK_BOOT_MORE_CONFIGS && hek_ab < 0) return "Recommended";
                }
                return fallback;
            };

            firstFocus = addOptionRow(
                "Add to Launch menu & start automatically",
                badgeFor(OPENPAK_BOOT_AUTOBOOT, hek_ab < 0 ? "Creates menu + Auto Boot" : "Auto Boot"),
                { "ABOUT: ADD TO LAUNCH MENU & START AUTOMATICALLY",
                  "Adds a new OpenPak button to Hekate's Launch menu and sets Hekate to start OpenPak automatically on power-on.",
                  "Never edits or removes any of your existing Hekate buttons — works with any setup or pack.",
                  "How you start",
                  "Just turn on your Switch to boot straight into OpenPak. Hold Volume Down to open Hekate's menu anytime." },
                m_bootMode == OPENPAK_BOOT_AUTOBOOT,
                [this]() {
                    m_bootMode = OPENPAK_BOOT_AUTOBOOT;
                    m_step = STEP_ALBUM;
                    renderStep(true);
                });

            addOptionRow(
                "Add to Launch menu only",
                badgeFor(OPENPAK_BOOT_LAUNCH_ONLY, hek_ab == 1 ? "Keep current Auto Boot" : (hek_ab < 0 ? "Creates Launch menu" : "")),
                { "ABOUT: ADD TO LAUNCH MENU ONLY",
                  "Adds a new OpenPak button to Hekate's Launch menu and keeps More configs → OpenPak ready.",
                  "Never turns on Auto Boot and never edits any of your existing Hekate buttons.",
                  "How you start",
                  "Open Hekate → Launch → OpenPak whenever you want to play on OpenPak." },
                m_bootMode == OPENPAK_BOOT_LAUNCH_ONLY,
                [this]() {
                    m_bootMode = OPENPAK_BOOT_LAUNCH_ONLY;
                    m_step = STEP_ALBUM;
                    renderStep(true);
                });

            addOptionRow(
                "More configs only (don't touch Launch menu)",
                badgeFor(OPENPAK_BOOT_MORE_CONFIGS, "Hands-off"),
                { "ABOUT: MORE CONFIGS ONLY",
                  "Adds a dedicated OpenPak option inside Hekate's More configs menu only.",
                  "Never opens, checks, or changes your main Hekate Launch menu at all.",
                  "How you start",
                  "Open Hekate → More configs → OpenPak (or set Auto Boot to it yourself inside Hekate)." },
                m_bootMode == OPENPAK_BOOT_MORE_CONFIGS,
                [this]() {
                    m_bootMode = OPENPAK_BOOT_MORE_CONFIGS;
                    m_step = STEP_ALBUM;
                    renderStep(true);
                });
        } else if (m_step == STEP_ALBUM) {
            m_stepHeader->setText("Album button behavior");
            m_summary->setText("Choose what happens when you tap the Album icon on your HOME menu.");

            firstFocus = addOptionRow(
                "Open Album normally (hold R for Homebrew Menu)",
                "Recommended",
                { "ABOUT: OPEN ALBUM NORMALLY",
                  "Tapping Album opens your screenshots and videos like a normal Switch. Hold R while tapping Album whenever you want the Homebrew Menu.",
                  "Doesn't remove the Homebrew Menu — and holding R while opening any game still opens the Homebrew Menu too.",
                  "Why recommended",
                  "OpenPak apps live right on your HOME menu, so your Album button can work normally again." },
                m_optAlbum,
                [this]() {
                    m_optAlbum = true;
                    m_step = STEP_UPDATES;
                    renderStep(true);
                });

            addOptionRow(
                "Keep current Album behavior",
                "Leave untouched",
                { "ABOUT: KEEP CURRENT ALBUM BEHAVIOR",
                  "Leaves your Album button working exactly the way it does right now.",
                  "Makes zero changes to your button shortcuts.",
                  "When to pick",
                  "Choose this if you prefer tapping Album directly to open the Homebrew Menu." },
                !m_optAlbum,
                [this]() {
                    m_optAlbum = false;
                    m_step = STEP_UPDATES;
                    renderStep(true);
                });
        } else if (m_step == STEP_UPDATES) {
            m_stepHeader->setText("Automatic updates for new games");
            m_summary->setText("Choose whether OpenPak stays ready for newly added games automatically.");

            firstFocus = addOptionRow(
                "Update automatically",
                "Recommended",
                { "ABOUT: UPDATE AUTOMATICALLY",
                  "Keeps your Switch ready for newly supported OpenPak games automatically in the background whenever you're online, and lets you show live online player badges on HOME.",
                  "Never changes your own settings, never runs offline, and doesn't slow down your Switch.",
                  "Clean removal",
                  "Switching back to Nintendo removes it completely." },
                m_optFetchd,
                [this]() {
                    m_optFetchd = true;
                    m_step = STEP_BADGES;
                    renderStep(true);
                });

            addOptionRow(
                "Manual updates only",
                "Nothing in background",
                { "ABOUT: MANUAL UPDATES ONLY",
                  "Sets up today's supported OpenPak games once with nothing running in the background.",
                  "Never checks for updates on its own and turns off live online player badges on HOME tiles.",
                  "Good to know",
                  "When OpenPak adds new games later, just open Switch Patcher and apply once to get them." },
                !m_optFetchd,
                [this]() {
                    m_optFetchd = false;
                    m_step = STEP_REVIEW;
                    renderStep(true);
                });
        } else if (m_step == STEP_BADGES) {
            m_stepHeader->setText("HOME screen live features");
            m_summary->setText("Choose how OpenPak displays live players, friends, events, and updates on your Switch HOME screen.");

            openpak_home_settings presetFull{};
            openpak_home_settings_defaults(&presetFull);
            presetFull.home_theme = m_homeSettings.home_theme;

            openpak_home_settings presetQuiet = presetFull;
            presetQuiet.toasts = false;

            openpak_home_settings presetStock{};
            presetStock.home_theme = m_homeSettings.home_theme;

            const bool isFull = m_homeSettings.badges && m_homeSettings.toasts;
            const bool isQuiet = m_homeSettings.badges && !m_homeSettings.toasts;
            const bool isStock = !m_homeSettings.badges &&
                                 !m_homeSettings.event_tags && !m_homeSettings.update_badges &&
                                 !m_homeSettings.supported_marks && !m_homeSettings.toasts;

            firstFocus = addBadgeOptionRow(
                "Full Live HOME",
                "Recommended",
                { "ABOUT: FULL LIVE HOME",
                  "Shows player counts, friend icons, game support status, event badges, update arrows and event alerts.",
                  "Game titles and saves stay unchanged.",
                  "Customizable",
                  "Fine-tune any toggle or pick a HOME bar icon theme anytime in OpenPak HOME Settings (press X)." },
                presetFull,
                "Badges + event alerts",
                isFull,
                [this, presetFull]() {
                    m_homeSettings = presetFull;
                    m_optBadges = true;
                    m_step = STEP_REVIEW;
                    renderStep(true);
                });

            addBadgeOptionRow(
                "Quiet Badges Only",
                "Icons only",
                { "ABOUT: QUIET BADGES ONLY",
                  "Shows player counts, friend icons, game support status, event badges and update arrows on game tiles.",
                  "Live events appear on tiles without pop-up alerts.",
                  "Customizable",
                  "You can turn individual badges on or off live anytime in HOME Settings without rebooting." },
                presetQuiet,
                "Badges on tiles only",
                isQuiet,
                [this, presetQuiet]() {
                    m_homeSettings = presetQuiet;
                    m_optBadges = true;
                    m_step = STEP_REVIEW;
                    renderStep(true);
                });

            addBadgeOptionRow(
                "Keep Everything Stock",
                "All off",
                { "ABOUT: KEEP EVERYTHING STOCK",
                  "Leaves every game icon on your HOME screen completely untouched, with no live event pop-ups.",
                  "Never fetches live player counts or overlays anything on your HOME screen.",
                  "Good to know",
                  "You can still see who is online anytime on openpak.org or turn this on later in HOME Settings." },
                presetStock,
                "Completely stock",
                isStock,
                [this, presetStock]() {
                    m_homeSettings = presetStock;
                    m_optBadges = false;
                    m_step = STEP_REVIEW;
                    renderStep(true);
                });
        } else if (m_step == STEP_REVIEW) {
            m_stepHeader->setText(m_wantOpenPak ? "Review your setup" : "Restore Nintendo");
            auto* reviewBox = new brls::Box(brls::Axis::COLUMN);

            if (m_wantOpenPak) {
                m_summary->setText("Check your choices below, then select Apply setup.");
                std::string modeStr = m_wantHoc
                    ? (m_hocImportTuning ? "OpenPak + Horizon-OC (existing tuning)" : "OpenPak + Horizon-OC (defaults)")
                    : "Standard";
                reviewBox->addView(makeInfoRow("Speed mode", modeStr));
                reviewBox->addView(makeInfoRow("Where to use OpenPak", mmcTargetName(m_mmcTarget)));
                reviewBox->addView(makeInfoRow("Starting from Hekate", bootModeName(m_bootMode)));
                reviewBox->addView(makeInfoRow(
                    "Album button",
                    m_optAlbum ? "Open Album normally (hold R for Homebrew)" : "Keep current behavior"));
                reviewBox->addView(makeInfoRow(
                    "New game updates",
                    m_optFetchd ? "Update automatically" : "Manual updates only"));
                std::string homeSummary = "Off (requires automatic updates)";
                if (m_optFetchd) {
                    if (m_homeSettings.badges && m_homeSettings.toasts) homeSummary = "Full Live HOME";
                    else if (m_homeSettings.badges) homeSummary = "Quiet Badges Only";
                    else if (m_optBadges) homeSummary = "Custom (HOME Settings)";
                    else homeSummary = "Keep Everything Stock";
                }
                reviewBox->addView(makeInfoRow("HOME live features", homeSummary));
                reviewBox->addView(makeInfoRow("HOME bar icons", homeThemeName(m_homeSettings.home_theme)));
                bool has_keys = fileExists("/switch/prod.keys") || fileExists("/prod.keys") ||
                                fileExists("/config/openpak/ksp-retail-modulus.bin");
                reviewBox->addView(makeInfoRow(
                    "Cloud saves",
                    has_keys ? "Ready" : "Optional · prod.keys not found"));
            } else {
                m_summary->setText("OpenPak will be removed cleanly. Your games, saves, and your own Hekate buttons stay safe.");
                reviewBox->addView(buildAboutCard({
                    "WHAT HAPPENS WHEN YOU REMOVE OPENPAK",
                    "Removes OpenPak online settings, HOME branding, automatic game updates, and optional Horizon-OC changes.",
                    "Never deletes your games, saved data, screenshots, homebrew apps, or your own Hekate menu buttons.",
                    "Hekate menu",
                    "Removes the OpenPak Launch button and restores your previous Auto Boot setting without touching your own buttons."
                }));
            }

            auto* applyButton = new brls::Button();
            applyButton->setText(m_wantOpenPak ? "Apply setup" : "Remove OpenPak");
            applyButton->setStyle(&brls::BUTTONSTYLE_PRIMARY);
            applyButton->setMarginBottom(12);
            applyButton->registerClickAction(
                [this, fw_ok, assets, fw](brls::View*) {
                    if (m_wantOpenPak && !assets) {
                        brls::Application::notify(openpak_tr(STR_ASSETS_MISSING_ENABLE));
                        return true;
                    }
                    if (m_wantOpenPak && !fw_ok) {
                        char buf[256];
                        std::snprintf(buf, sizeof(buf), openpak_tr(STR_UNSUPPORTED_FW_ENABLE), OPENPAK_FIRMWARE, fw.c_str());
                        brls::Application::notify(buf);
                        if (const auto* g = findGuideBySlug("02-update-firmware-atmosphere")) openGuideModal(*g);
                        return true;
                    }
                    startApplyAsync();
                    return true;
                });

            m_stepBody->addView(applyButton);
            m_stepBody->addView(reviewBox);
            firstFocus = applyButton;
        }

        if (m_selectedOption) firstFocus = m_selectedOption;
        if (refocus && firstFocus) {
            brls::Application::giveFocus(firstFocus);
        }
        if (m_statusPage) {
            removeView(m_statusPage);
            m_statusPage = nullptr;
        }
    }

    void showStatusPage() {
        const bool applying = m_step == STEP_APPLYING;
        auto* page = new brls::Box(brls::Axis::COLUMN);
        page->setGrow(1);
        page->setPadding(24, 80, 24, 80);
        page->setJustifyContent(brls::JustifyContent::CENTER);
        page->setFocusable(true);
        page->setHideHighlight(true);
        auto line = [page](const std::string& text, int size) {
            if (text.empty()) return;
            auto* label = new brls::Label();
            label->setFontSize(size);
            label->setHorizontalAlign(brls::HorizontalAlign::CENTER);
            label->setText(text);
            label->setMarginBottom(12);
            page->addView(label);
        };

        if (applying) {
            auto* spinner = new brls::ProgressSpinner(brls::ProgressSpinnerSize::LARGE);
            spinner->setAlignSelf(brls::AlignSelf::CENTER);
            spinner->setWidth(72);
            spinner->setHeight(72);
            spinner->setMarginBottom(24);
            page->addView(spinner);
            line(m_wantOpenPak ? "Applying setup…" : "Restoring Nintendo…", 32);
            line("Keep your console on.", 20);

        } else {
            line(m_lastSuccess ? "Setup complete" : "Setup failed", 32);
            line(m_lastHeadline, 20);
            const GuideEntry* guide = nullptr;
            if (m_lastSuccess) {
                std::lock_guard<std::mutex> lk(m_state->mu);
                line(m_state->boot_note, 17);
                line(m_state->loader_note, 16);
                line(m_state->album_note, 16);
                line(m_state->ksp_note, 16);
                line(m_state->fetchd_note, 16);
                if (!m_state->loader_note.empty())
                    guide = findGuideBySlug("06-fix-boot-config-changed");
                else if (m_state->ksp_note.find("prod.keys") != std::string::npos)
                    guide = findGuideBySlug("09-fix-cloud-saves-prodkeys");
                page->registerAction(openpak_tr(STR_HINT_REBOOT_NOW), brls::BUTTON_A,
                    [](brls::View*) { rebootConsole(); return true; });
                page->registerAction("Done", brls::BUTTON_B,
                    [](brls::View*) { brls::Application::quit(); return true; });
            } else {
                guide = recommendGuideForError(m_lastError);
                page->registerAction(openpak_tr(STR_HINT_BACK), brls::BUTTON_B, [this](brls::View*) {
                    m_step = STEP_REVIEW;
                    renderStep(true);
                    return true;
                });
            }
            if (guide) {
                line(guide->title, 18);
                page->registerAction("Fix video", m_lastSuccess ? brls::BUTTON_X : brls::BUTTON_A,
                    [guide](brls::View*) { openGuideModal(*guide); return true; });
            }
        }

        m_scroll->setVisibility(brls::Visibility::GONE);
        addView(page);
        // Keep the native footer visible without allowing Back during SD writes.
        getAppletFrame()->setActionAvailable(brls::BUTTON_B, !applying);
        brls::Application::setGlobalQuit(!applying);
        brls::Application::giveFocus(page);
        if (m_statusPage) removeView(m_statusPage);
        m_statusPage = page;
    }

    void startApplyAsync() {
        m_step = STEP_APPLYING;
        renderStep(false);

        bool want_openpak = m_wantOpenPak;
        bool want_hoc = m_wantHoc;
        bool import_hoc = m_hocImportTuning && m_hasHocPreview;
        HocPreview preview_copy = m_hocPreview;
        openpak_mmc_target target = m_mmcTarget;
        openpak_boot_mode boot_mode = m_bootMode;
        bool opt_album = m_optAlbum;
        bool opt_fetchd = m_optFetchd;
        bool opt_badges = m_optBadges;
        openpak_home_settings home_cfg = m_homeSettings;
        std::string ip;
        bool was_enabled = false, was_hoc = false;
        {
            std::lock_guard<std::mutex> lk(m_state->mu);
            ip = m_state->ip;
            was_enabled = m_state->enabled;
            was_hoc = m_state->hoc_active;
        }
        bool again = (want_openpak == was_enabled) && (!want_openpak || (want_hoc == was_hoc));
        const char* mode_label = !want_openpak ? "Nintendo" : (want_hoc ? "OpenPak + HOC" : "OpenPak");

        auto alive = m_alive;
        m_state->spawnWorker([this, alive, want_openpak, want_hoc, import_hoc, preview_copy, target, boot_mode, opt_album, opt_fetchd, opt_badges, home_cfg, ip, again, mode_label]() {
            char err[256]{};
            openpak_set_mmc_target(target);
            openpak_set_boot_mmc(static_cast<int>(target));
            openpak_set_boot_mode(boot_mode);
            if (want_openpak) {
                openpak_home_settings_save(&home_cfg);
            }

            bool applied = openpak_hoc_begin_import(want_openpak && want_hoc, import_hoc ? &preview_copy : nullptr, err, sizeof(err));
            if (applied) {
                applied = want_openpak ? openpak_system_install(err, sizeof(err))
                                       : openpak_system_remove(err, sizeof(err));
            }
            if (applied) {
                if (want_openpak) {
                    int bundles = openpak_ca_install(err, sizeof(err));
                    int patches = openpak_patches_install();
                    {
                        char news_err[128]{};
                        openpak_news_reset_once(news_err, sizeof(news_err));
                    }
                    openpak_news_subscribe();
                    {
                        char ns_err[128]{};
                        openpak_nssettings_ensure(ns_err, sizeof(ns_err));
                    }
                    applied = bundles > 0 && patches > 0;
                    if (!applied) std::snprintf(err, sizeof(err), "%s", openpak_tr(STR_ERR_CERT_SYS_SETUP));
                } else {
                    openpak_ca_remove(err, sizeof(err));
                    openpak_patches_remove();
                    openpak_news_unsubscribe();
                }
            }
            if (applied) {
                applied = want_openpak ? openpak_enable(ip.c_str(), err, sizeof(err))
                                       : openpak_disable(err, sizeof(err));
            }
            applied = openpak_hoc_finish(applied, err, sizeof(err));
            bool now_hoc = openpak_hoc_active();

            char loader_n[320]{}, album_n[320]{}, ksp_n[320]{}, fetchd_n[320]{};
            bool album_ok = false;
            if (applied) {
                char kip[64]{};
                if (want_openpak && !now_hoc && openpak_loader_override(kip, sizeof(kip))) {
                    std::snprintf(loader_n, sizeof(loader_n), openpak_tr(STR_LOADER_OVERRIDE), kip);
                }
                if (want_openpak) {
                    if (opt_album) {
                        album_ok = openpak_album_install(album_n, sizeof(album_n));
                        if (album_ok) std::snprintf(album_n, sizeof(album_n), "%s", openpak_tr(STR_ALBUM_NOTE));
                    }
                    std::snprintf(ksp_n, sizeof(ksp_n), "%s", openpak_ksp_note());
                    if (opt_fetchd) {
                        openpak_fetchd_install(fetchd_n, sizeof(fetchd_n));
                        if (opt_badges) {
                            openpak_home_settings_apply_live(&home_cfg, nullptr);
                        } else {
                            openpak_online_badges_set(false);
                        }
                    } else {
                        openpak_fetchd_remove(fetchd_n, sizeof(fetchd_n));
                    }
                } else {
                    album_ok = openpak_album_remove(album_n, sizeof(album_n));
                    if (album_ok) album_n[0] = '\0';
                    std::snprintf(ksp_n, sizeof(ksp_n), "%s", openpak_ksp_note());
                    openpak_fetchd_remove(fetchd_n, sizeof(fetchd_n));
                }
            } else {
                openpak_report_failure(want_openpak ? "install" : "remove", nullptr, err);
            }

            {
                std::lock_guard<std::mutex> lk(m_state->mu);
                m_state->hoc_active = now_hoc;
                if (applied) {
                    m_state->enabled = want_openpak;
                    m_state->pending_reboot = true;
                    m_state->pkg_outdated = want_openpak ? openpak_package_outdated() : 0;
                    m_state->hekate_autoboot = openpak_hekate_autoboot_status();
                    m_state->saved_boot_mode = openpak_saved_boot_mode();
                    m_state->boot_note = openpak_boot_note();
                    m_state->loader_note = loader_n;
                    m_state->album_note = album_n;
                    m_state->album_ok = album_ok;
                    m_state->ksp_note = ksp_n;
                    m_state->fetchd_note = fetchd_n;
                } else {
                    char rep_buf[384]{};
                    if (openpak_report_offer(rep_buf, sizeof(rep_buf), openpak_tr(STR_REPORT_SAVED))) {
                        m_state->has_saved_report = true;
                        m_state->saved_report_msg = rep_buf;
                    }
                }
            }

            char headline[384]{};
            if (applied) {
                std::snprintf(headline, sizeof(headline),
                              openpak_tr(again ? STR_SETUP_UPDATED : STR_SETUP_SELECTED), mode_label);
            } else {
                std::snprintf(headline, sizeof(headline), openpak_tr(STR_FAILED_PREFIX), err);
            }

            std::string hl_s(headline);
            std::string err_s(err);
            m_state->notify();
            brls::sync([this, alive, applied, hl_s, err_s]() {
                if (!alive->load()) return;
                m_lastSuccess = applied;
                m_lastHeadline = hl_s;
                m_lastError = err_s;
                m_step = STEP_DONE;
                renderStep(true);
            });
        });
    }
};

// ============================================================================
// Main Activity
// ============================================================================
class PatcherActivity : public brls::Activity {
public:
    explicit PatcherActivity(std::shared_ptr<PatcherState> state)
        : m_state(std::move(state)) {}

    brls::View* createContentView() override {
        auto* frame = new brls::AppletFrame(new WizardView(m_state));
        frame->setTitle("OpenPak Switch Patcher");
        return frame;
    }

private:
    std::shared_ptr<PatcherState> m_state;
};

} // namespace

int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;

    uiLogReset();
    uiLog("BOOT", std::string("main start, romfs=") + (g_assets_ready ? "ok" : "FAIL"));

    brls::Logger::setLogLevel(brls::LogLevel::LOG_INFO);
    brls::Logger::getLogEvent()->subscribe([](brls::Logger::TimePoint, brls::LogLevel level, const std::string& log) {
        if (level > brls::LogLevel::LOG_INFO) return;
        const char* tag = "BRLS_INF";
        if (level == brls::LogLevel::LOG_ERROR) tag = "BRLS_ERR";
        else if (level == brls::LogLevel::LOG_WARNING) tag = "BRLS_WRN";
        uiLog(tag, log);
    });

    brls::Platform::APP_LOCALE_DEFAULT = brls::LOCALE_EN_US;

    auto state = std::make_shared<PatcherState>();
    bool app_inited = false;
    bool exited_cleanly = false;

    try {
        if (!brls::Application::init()) {
            uiLog("FATAL", "brls::Application::init() returned false");
            openpak_report_failure("startup", nullptr, "Could not start the Borealis display");
            return EXIT_FAILURE;
        }
        app_inited = true;

        brls::Application::createWindow("OpenPak Switch Patcher");
        brls::Application::setGlobalQuit(true);

        state->initAtLaunch();

        brls::Application::pushActivity(new PatcherActivity(state));
        state->startBackgroundRefresh();

        while (brls::Application::mainLoop()) {
        }
        exited_cleanly = true;
    } catch (const std::exception& e) {
        uiLog("EXCEPTION", e.what());
        openpak_report_failure("ui_exception", nullptr, e.what());
    } catch (...) {
        uiLog("EXCEPTION", "unknown C++ exception");
        openpak_report_failure("ui_exception", nullptr, "unknown C++ exception");
    }

    state->joinWorkers();
    if (app_inited && !exited_cleanly) {
        try {
            brls::Application::quit();
            brls::Application::mainLoop();
        } catch (...) {
            brls::Threading::stop();
        }
    }
    return exited_cleanly ? EXIT_SUCCESS : EXIT_FAILURE;
}
