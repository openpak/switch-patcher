<img src="https://raw.githubusercontent.com/openpak/.github/main/profile/brand/openpak-icon-512.png" width="72" height="72" alt="">

# Switch Patcher

OpenPak's Switch Patcher.

| | |
| --- | --- |
| Console | Switch (custom firmware, Atmosphère) |
| Kind | HOME menu title, shipped as NSP (`01FE000000000000`) |
| Download | [Releases](https://github.com/openpak/switch-patcher/releases) (`vX.Y.Z` tags); updates from the OpenPak eShop |
| Licence | AGPL-3.0-only, see [LICENSE](LICENSE) |

## What it does

- Switches a CFW Switch between Nintendo's servers and OpenPak's, and back.
- Writes a marked block of `dns_mitm` host rules for the domain families OpenPak claims. Selecting Nintendo removes it.
- Installs the OpenPak CA into the console's certificate store, generates a per-console fallback client certificate bound to the console's hardware ECID via a salted SHA-256 tag (so consoles with `blank_prodinfo_emummc=1`, `blank_prodinfo_sysmmc=1`, Incognito, or a rebuilt PRODINFO work without editing `/exosphere.ini`, and any certificate copied from a third-party SD pack is regenerated automatically), and selects a boot package that lets OpenPak eShop titles start.
- Installs the News and Save Data Cloud changes, plus the few per-title patches for games that pin their own certificate.
- Installs `/atmosphere/config/openpak/qlaunch_brand.bin` with selectable HOME bar icon themes (**OpenPak Classic**, **Midnight Minimal**, **Vibrant Neon**, or **Stock Nintendo Icons**) so OpenPak's `ams_mitm` overrides the HOME menu buttons for **OpenPak Chat**, **OpenPak eShop** and **OpenPak Rewards**, the eShop loading screen, and the Community message notification toast purely in memory without touching NAND or overwriting custom NXThemes. Selecting Nintendo removes it. Branding changes the labels and icons only. The first button uses the network’s Chat page. Save and close suspended software before opening Chat to avoid a console freeze. The gold star opens Rewards.
- Applying OpenPak stages [Rewards 0.2.0](https://github.com/openpak/switch-rewards/releases/tag/v0.2.0) under `/switch/openpak/system/rewards-stage`, verifies both SHA-256 digests and activates the pair as `/atmosphere/contents/0100000000001048/`. Existing GameShare overrides are preserved. Selecting Nintendo removes only an intact, marked installation without extra files.
  The transparent Chat artwork uses the standard light/dark HOME button background. This requires both the updated branding payload (FlagThemeChat) and matching ams_mitm. Earlier modules still apply the solid background. Older opaque payloads keep their original fill.
- Ships the live HOME screen experience inside `package3-openpak` (`ams_mitm` `ns:am2` MITM scoped to `qlaunch`) fed purely over RAM IPC (`sfdnsres` command `65002`) by `openpak-fetchd` every 3 minutes: top-left online player pills (emerald normally, cyan person icon when local `friend:v` friends are playing), bottom-left catalogue badges enabled by default (green L, teal B or amber A), top-right purple E for active events, bottom-right amber update arrows (comparing NACP `display_version` against latest published versions), opt-in `ovln:snd` live event notifications, and instant live tile reload (`ApplicationView` icon tag on HOS 19+) with zero SD polling. Game titles stay unchanged.
- Includes a dedicated **OpenPak HOME Settings** screen (accessible directly from Screen 1 when OpenPak is active or via **X** from any screen) with live tile and HOME bar previews, per-feature toggles stored in `/atmosphere/config/openpak/home_settings.ini`, and instant zero-reboot live apply via `sfdnsres` cmd `65002` (`SentinelConfigOnly`).
- Detects the console's system language at startup (`setGetSystemLanguage` / `setMakeLanguage`) and localizes the UI across all Switch system languages (English, Japanese, French, German, Italian, Spanish, Simplified Chinese, Traditional Chinese, Korean, Dutch, Portuguese, and Russian, including regional variants) with an English fallback, loading the matching system shared-font stack (`plGetSharedFont`) for Latin, Cyrillic, and CJK glyphs. Saved `/switch/openpak/diagnostics.txt` reports remain in canonical English for support.

## Horizon-OC

Choose **OpenPak**, **OpenPak + HOC** or **Nintendo**. On emuMMC or sysMMC, the optional
HOC mode installs the bundled combined Horizon-OC 2.6.2 Loader and `hoc-clk` 2.6.2 sysmodule
(read-only KIP, exposing `hoc:clk` for `horizon-oc-overlay.ovl`, supported on firmware
23.0.0–23.6.0 with Atmosphère 1.12.3). No separate
download is needed. Press **Y** to accept the first-use warning or **B** to cancel.
Selecting either other mode removes the managed HOC files and keeps profiles.

See [experimental HOC tuning import](docs/horizon-oc.md#tuning-import) for supported builds and limits.

**Warning:** RAM overclocking can corrupt storage. Read [backups, boot entries and recovery](docs/horizon-oc.md) before enabling.

## Setup wizard

OpenPak Switch Patcher opens an 8-screen guided setup wizard (network, speed mode, target system — emuMMC, sysMMC, or both — Hekate startup method, Album button behavior, automatic new-game route updates, HOME screen live feature presets with a live preview tile, and review). Each screen shows a plain-language **About** card explaining what the highlighted choice does and doesn't do. Press **A** to continue or confirm, **B** to go back, **X** for **OpenPak HOME Settings**, or **Y** for diagnostics and console info.

- **Hekate startup (append-only or hands-off):** Switch Patcher never edits or deletes your existing Hekate launch entries and never blocks on `hekate_ipl.ini` (custom packs, `fusee.bin` entries, Xenosphere/Vista, or missing `hekate_ipl.ini` all work). You can choose to **Add to Launch menu & start automatically** (appends a `# OpenPak start` … `# OpenPak end` block and sets `[config] autoboot`, saving your prior Auto Boot), **Add to Launch menu only** (appends the OpenPak block without touching Auto Boot — pre-selected automatically when Auto Boot is off), or **More configs only** (never touches `hekate_ipl.ini` at all). `/bootloader/ini/openpak.ini` is always kept up to date with Save Data Cloud and HOC options.
- **OpenPak boot updates:** When the official Atmosphère package is current and the installed OpenPak package is a known older build, choose **OpenPak**, review the settings, select **Apply setup** and restart. The stock package check still runs separately.
- **Atmosphère check:** If `/atmosphere/package3` is missing, outdated, or from a custom Atmosphère install, selecting **OpenPak** opens a preflight check screen with step-by-step PC recovery instructions using **OpenPak SD Tool** and the matching **Fix video**, while leaving **Nintendo** removal available without modifying custom CFW files on the console.
- **Custom HOME menu or theme notice:** If a third-party HOME menu replacement (**CardsNX**, **uLaunch**) or HOME/overlay theme (**2on1 UI**, **NXThemes**) is detected under `/atmosphere/contents/0100000000001000` or `010000000000100c`, selecting **OpenPak** shows a non-blocking notice listing which OpenPak HOME branding or notification features will be skipped while preserving custom files.
- **Clock checks and manual sync:** At startup and in Network Diagnostics, Switch Patcher checks the user and network clocks against SNTP replies from `time.cloudflare.com`, `time.google.com` and `pool.ntp.org` over UDP 123. A missing or inaccurate clock or a difference of more than 120 seconds triggers a warning. Only **Sync clock** requests changes to the network and local clocks. Two distinct server addresses must agree within three seconds. Each reply must echo the request's transmit field. SNTP is unauthenticated, so use a trusted network. If the check fails, both clocks are left alone. After a successful write the patcher checks the clocks again and refreshes the connection.

Keep your console on while setup runs. The bottom bar stays visible with Back disabled. When it finishes, press **A** to reboot or **B** to exit and reboot later. If an error has a matching video, choose **Fix video** for help.

## Network Diagnostics

Press **Y** from any screen (or **X** on older builds) to open **Network Diagnostics**. It compares the installed hosts
files with the currently generated rules, checks for additional Atmosphère overrides,
queries slot `1033` in the console's `ssl` service to verify the OpenPak CA is active
(catching consoles booted with stock `package3` or `fusee.bin` instead of
`atmosphere/package3-openpak`, which causes NPLN error `2321-4992`), checks both system
clocks for skew or an uninitialized network clock (with a **Sync clock** button to fix both
immediately and retest), and verifies DNS, OpenPak endpoints, and UDP connectivity.
**Repair network configuration** offers a hosts-only repair on supported setups. Confirm with **A** or cancel with
**B**. Back up custom edits first. Repair preserves the original `.bak` files and
replaces the active rules. Reboot after repair, then retest.

**Y** saves the patcher version and categorical results to
`/switch/openpak/diagnostics.txt` without uploading anything. See the
[player guide](https://docs.openpak.org/players/troubleshooting/#switch-nat-type-f)
for interpreting the checks.

## Install

A first install needs the boot zip from the release. Updates then come from the OpenPak eShop.

1. Extract `OpenPak-Switch-Patcher-Boot-<tag>.zip` onto the SD card root. It needs [hekate](https://github.com/CTCaer/hekate/releases/tag/v6.5.6) (6.5.5 for 23.5.0, 6.5.6 for 23.6.0), [Atmosphère 1.12.3](https://github.com/Atmosphere-NX/Atmosphere/releases/tag/1.12.3) (corrected build `5a18bc2f0`) in `/atmosphere/package3`, and firmware 23.0.0, 23.0.1, 23.5.0 or 23.6.0.
2. Boot **OpenPak (emuMMC)** (or **OpenPak (sysMMC)** for sysNAND) from hekate's *More configs*.
3. Install `OpenPak-Switch-Patcher-<tag>.nsp` with an NSP installer (DBI, Goldleaf, Tinfoil and the like).
4. Start **OpenPak Switch Patcher** from HOME and select **OpenPak**.

Full steps are in [deploy](docs/deploy.md).

## Build

```sh
podman run --rm -v "$PWD":/src -w /src docker.io/devkitpro/devkita64 make
```

See [deploy](docs/deploy.md).

## Docs

- [Protocol](docs/protocol.md)
- [Deploy](docs/deploy.md)
- [Install trust](docs/install-trust.md)
- [Researched hosts](docs/researched-hosts.md)
- [Save Data Cloud](docs/save-data-cloud.md)

PRDs: openpak/prds (private)

## Local testing and contributing

Run the clean-checkout check without owner credentials or production access:

```sh
make test
```

Host unit tests run without a Switch console, devkitPro, or signing keys.
With [openpak-fetchd](https://github.com/openpak/openpak-fetchd) checked out alongside this repository,
run `tools/build-fetchd.sh --strict` to verify the bundled updater, its source hash and the boot reader limits.
Run `make -C ../openpak-fetchd test FETCHD_LIVE=1` to compare both clients against the current signed profile.

The HOME icon and in-app mark come from `icon.svg`. Run `tools/render-icon.sh` with librsvg and ImageMagick to refresh both.

- **Quickstart & starter tasks:** [Repository quickstarts](https://docs.openpak.org/contributors/quickstarts/) · [Contributor backlog](https://docs.openpak.org/contributors/backlog/) · [Ports](https://docs.openpak.org/contributors/ports/)
- **Owner & triage:** `clients / switch` team · [Issues](https://github.com/openpak/switch-patcher/issues) · [CONTRIBUTING.md](https://github.com/openpak/.github/blob/main/CONTRIBUTING.md) · [SECURITY.md](https://github.com/openpak/.github/blob/main/SECURITY.md)

## Licence

See [LICENSE](LICENSE).

## SD card troubleshooting

[OpenPak SD Inspector (Beta)](inspector/README.md) is a separate offline app for
checking the SD card before setup or recovery. It also runs from hbmenu.
