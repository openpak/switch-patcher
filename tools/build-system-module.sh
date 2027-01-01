#!/usr/bin/env bash
set -euo pipefail
# Rebuild the open-source Atmosphere components bundled in the NRO: ams_mitm (the SSL overlay),
# Loader and fusee (store trust). All three build natively under $DEVKITPRO with devkitARM r68 and
# devkitA64 r30 (GCC 16.1); the devkitpro/devkita64 image carries GCC 15.2, whose fusee has
# different MTC overlays from the official package3 (checked below). Atmosphere 1.12 also needs
# a libnx newer than the 4.12.0 release (pgl's shell event API, libnx a13cd19): build libnx master
# as of the Atmosphere 1.12.0 release (146c3d1) and install it into a copy of $DEVKITPRO whose other
# entries link to the system one. python3-lz4 must be importable for fusee. Builds go under $TMPDIR: point it at the workspace,
# not the shared /tmp, and run this under `flock /tmp/openpak-build.lock`.
repo_dir=$(cd -- "$(dirname -- "$0")/.." && pwd)
build_dir=$(mktemp -d -t openpak-atmosphere-XXXXXX)
ams=1.12.3   # the Atmosphere release these are built from; system.c pins its package3
trap 'rm -rf -- "$build_dir"' EXIT
# The corrected 1.12.3 release zip includes the post-tag non-exFAT emuMMC fix.
revision=5a18bc2f00f87a53d229c65d8060e29eeff40b17
git init -q "$build_dir/source"
git -C "$build_dir/source" fetch --depth 1 https://github.com/Atmosphere-NX/Atmosphere.git "$revision"
git -C "$build_dir/source" checkout -b release "$revision"
# Firmware 23's dns.mitm (new c-ares resolver) is upstream since 1.12.1; 1.12.0 needed tools/atmosphere-dns-*.patch.
git -C "$build_dir/source" apply "$repo_dir/tools/atmosphere-ssl.patch" "$repo_dir/tools/atmosphere-store-trust.patch" \
    "$repo_dir/tools/atmosphere-ip-redirect.patch"
git -C "$build_dir/source" apply "$repo_dir/tools/atmosphere-ssl-client-pki.patch"
git -C "$build_dir/source" apply "$repo_dir/tools/atmosphere-dns-udp.patch"
git -C "$build_dir/source" apply "$repo_dir/tools/atmosphere-dns-wildcard.patch"
git -C "$build_dir/source" apply "$repo_dir/tools/atmosphere-nro-wake.patch"
git -C "$build_dir/source" apply --include='stratosphere/ams_mitm/source/amsmitm_fs_utils.cpp' \
    --include='stratosphere/ams_mitm/source/fs_mitm/fsmitm_*' "$repo_dir/tools/atmosphere-qlaunch-brand.patch"
git -C "$build_dir/source" apply "$repo_dir/tools/atmosphere-ns-online-badges.patch"
# atmosphere-dns-wildcard.patch: replaces Atmosphère's clibs/wildcardcmp (which never resets
# pattern = w on mismatch and turns *.ea.com into a subsequence match hijacking Cloudflare R2,
# SteamGridDB, Googleapis, etc.) with a standard backtracking glob matcher.
# atmosphere-nro-wake.patch: dns_mitm hook in GetRedirectedHostByName that forwards
# <32hex>.nro-{probe,claim}.hac.<env>.savanna.srv.nintendo.net tokens to
# /atmosphere/openpak-fetchd/nro.{probe,claim} and returns 0.0.0.0 immediately.
# atmosphere-qlaunch-brand.patch: in-memory fs_mitm override for qlaunch (0100000000001000)
# that swaps RdtIcoShop^s / RdtIcoLR_00^s in ResidentMenu.szs and RdtSystemTitle_{Shop,Lhub}
# in message/*/qlaunch.msbt.szs when /atmosphere/config/openpak/qlaunch_brand.bin is present.
# atmosphere-ns-online-badges.patch: qlaunch-only ns:am2 mitm + sfdnsres cmd 65002 that receives
# live Switch online player counts from openpak-fetchd in RAM, composites a crisp player-count pill
# badge onto game tile JPEGs when players > 0, and bumps the per-title ApplicationView icon tag
# (cmds 1704/1706, HOS 19+) on count changes so qlaunch live-reloads changed tiles automatically.
# atmosphere-ip-redirect.patch: a bsd:u mitm in ams_mitm that rewrites the hard-coded IPv4
# destinations the signed ceiling lists (ip_redirects, written for it by openpak-fetchd), only for
# the programs those rules name.
# atmosphere-ssl-client-pki.patch: a destination-gated ssl / ssl:s mitm in ams_mitm that injects a
# per-console fallback client certificate when RegisterInternalPki(DeviceClientCertDefault) fails
# on blanked/rebuilt PRODINFO, only for hosts redirected by dns_mitm to a non-loopback address.
# atmosphere-dns-udp.patch: fixes Atmosphère dns_mitm returning IPPROTO_TCP for SOCK_DGRAM queries
# (and emits both TCP+UDP when unspecified) plus expands '%' environment placeholders on lookup.
# The git stamp is pinned to the release commit so two builds of these sources match: fusee byte
# for byte; Loader only differs in its 20-byte GNU build ID, which hashes the absolute build path
# held in the debug info.
pin=(ATMOSPHERE_GIT_BRANCH= ATMOSPHERE_GIT_REVISION=-${revision:0:7}-dirty ATMOSPHERE_GIT_HASH=${revision:0:17})
export DEVKITPRO=${DEVKITPRO:-/opt/devkitpro}
export DEVKITARM=$DEVKITPRO/devkitARM PATH=$DEVKITPRO/tools/bin:$PATH
for tool in devkitARM/bin/arm-none-eabi-gcc:16.1 devkitA64/bin/aarch64-none-elf-gcc:16.1; do
    "$DEVKITPRO/${tool%:*}" --version | head -n1 | grep -q " ${tool#*:}" || { echo "need GCC ${tool#*:}: $DEVKITPRO/${tool%:*}" >&2; exit 1; }
done
python3 -c 'import lz4.block'
grep -q pglEventObserverGetShellEvent "$DEVKITPRO/libnx/include/switch/services/pgl.h" ||
    { echo "need libnx with pglEventObserverGetShellEvent in $DEVKITPRO/libnx (see above)" >&2; exit 1; }
make -C "$build_dir/source/stratosphere/ams_mitm" -j"${JOBS:-4}" "${pin[@]}"
make -C "$build_dir/source/stratosphere/loader" -j"${JOBS:-4}" "${pin[@]}"
make -C "$build_dir/source/fusee" -j"${JOBS:-4}" "${pin[@]}"
# package3 keeps fusee's two MTC overlays outside fusee.bin. They must still be the official ones,
# or a fusee built from these sources would run against tables it was not built with.
python3 - "$build_dir/source/fusee/program/out/nintendo_nx_arm_armv4t/release/program.bin" <<'EOF'
import hashlib, sys
program = open(sys.argv[1], "rb").read()
official = ["2aa383a692f6cc307ba509ae70eb40f2d19bdc6f19f1a29f9fb3c63bf2b9efca",
            "e0b1784a0ac881d22de8a085baad421bed98f916f35893e920bf3bedc2927fc5"]
for i, want in enumerate(official, 1):
    ovl = program[0x2B000 + 0x14000 * i:0x2B000 + 0x14000 * (i + 1)]
    stored = ovl[:-4] + hashlib.sha256(ovl[:-4]).digest()[:4]   # as package3 holds it
    assert hashlib.sha256(stored).hexdigest() == want, f"MTC overlay {i} differs from the official package3's"
EOF
cp "$build_dir/source/stratosphere/ams_mitm/out/nintendo_nx_arm64_armv8a/release/ams_mitm.kip" "$repo_dir/romfs/system/ams_mitm-$ams.kip"
cp "$build_dir/source/stratosphere/loader/out/nintendo_nx_arm64_armv8a/release/loader.kip" "$repo_dir/romfs/system/loader-$ams.kip"
cp "$build_dir/source/fusee/out/nintendo_nx_arm_armv4t/release/fusee.bin" "$repo_dir/romfs/system/fusee-$ams.bin"
sha256sum "$repo_dir"/romfs/system/{ams_mitm,loader}-$ams.kip "$repo_dir/romfs/system/fusee-$ams.bin"
echo "tools/test-system.py pins the package these build (STORE_SHA): new bytes need a new hardware test."
