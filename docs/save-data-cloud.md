# Save Data Cloud — the console's FS trusts OpenPak's key-seed packages

*Firmware 23.0.0 / 23.0.1 / 23.5.0 / 23.6.0, hekate (checked against v6.5.4; 23.5.0 needs v6.5.5, 23.6.0 needs v6.5.6).
v0.3.23 corrects retail key selection; v0.3.22 installed the patch but targeted the development key.
Host installation tests pass. Full save restore and upload still need hardware validation.*

## Why a console patch

A save-data transfer (`ISaveDataTransferManagerVersion2`) only imports an archive once FS has
accepted a **key-seed package** for it, and FS checks that package's RSA-2048 signature
(e = 65537) against a public modulus in its own `.rodata`: the prod KeySeedPackage-signing key that
config-init copies to `cryptoConfig+0x100`. A server cannot sign with Nintendo's key, so OpenPak
swaps the modulus for its own, the way the News patch swaps the BCAT key. The verifier still runs;
it now trusts what OpenPak's saves server signs. Nintendo's own save cloud stops verifying on a
patched console, the same trade as BCAT under the News key.

| FS KIP | hekate / fusée id (KIP SHA-256, first 8 bytes) | modulus vaddr | `.rodata` offset |
|---|---|---|---|
| 23.0.x FAT `0100000000000819` | `34383ee799926340` | `0x1e4550` | `0x5550` |
| 23.0.x exFAT `010000000000081b` | `fdaf163288e10805` | `0x1ef550` | `0x5550` |
| 23.5.0 FAT `0100000000000819` | `01ed6b874c1fef41` | `0x1e4550` | `0x5550` |
| 23.5.0 exFAT `010000000000081b` | `7b902837f2002749` | `0x1ef550` | `0x5550` |
| 23.6.0 FAT `0100000000000819` | `f4800749fa5f1188` | `0x1e6550` | `0x5550` |
| 23.6.0 exFAT `010000000000081b` | `18a5c20aca04ad0c` | `0x1f1550` | `0x5550` |

23.0.0 and 23.0.1 ship the same two FS KIPs. All six builds carry byte-identical moduli at that
offset (each verified unique in its image).

### Hardware verification and the v0.3.23 correction

On 2026-10-11, a retail Switch running 23.0.1 exFAT returned `IsDevelopment=false`
and `IsRetail=1`. A read-only probe found OpenPak's complete public modulus at the old
`0x5450` patch location, but `SetKeySeedPackage` returned module 2, description 7003.
The active FS configuration still held the adjacent original modulus, with selector 1.
The config-init code selects the second modulus when that selector is set: FAT
`0x1e4550`, exFAT `0x1ef550`. Our earlier retail/development labels were reversed.

v0.3.23 replaces only this retail modulus. Reapplying removes the previous OpenPak
patch lines and writes the corrected ones. Rebooting reconstructs FS from its original
KIP, restoring the development slot and replacing the retail slot. Package encryption,
RSA-PSS verification and challenge checks remain enabled. The encrypted probe fixture
verified offline with OpenPak's public key before being submitted to FS.

## How it reaches the console: hekate's `bootloader/patches.ini`

hekate rebuilds package2 on every boot and patches KIPs from its built-in table plus
`bootloader/patches.ini` (`pkg2_patch_kips`, `pkg2.c`). A `pkg3=`/`fss0=` boot unpacks only the
KIPs, kernel and exosphère from the package: **fusée never runs on a hekate boot**, so a
compiled-in fusée `AddPatch` does nothing there. patches.ini is therefore the route that works on
this console, and it keeps working if the console goes back to stock Atmosphère. The fusée route in
fs-transfer.md §6.3-interim only covers a standalone fusée boot and is not built.

**Selecting OpenPak** (on 23.0.0/23.0.1/23.5.0/23.6.0) does two things, in this order:

1. Appends OpenPak's block to `bootloader/patches.ini` (creating the file if there is none):

   ```
   # OpenPak Save Data Cloud (openpak.nro): firmware 23.0.x/23.5.0/23.6.0 FS trusts OpenPak's save transfer key.
   # OpenPak Save Data Cloud: undo by selecting Nintendo in OpenPak, or delete these lines and every kip1patch=openpak_ksp in bootloader/hekate_ipl.ini.
   [FS:34383ee799926340]
   .openpak_ksp=1:0x5550:0x40:<retail 0x00-0x3F>,<OpenPak 0x00-0x3F>
   .openpak_ksp=1:0x5590:0x40:<retail 0x40-0x7F>,<OpenPak 0x40-0x7F>
   .openpak_ksp=1:0x55D0:0x40:<retail 0x80-0xBF>,<OpenPak 0x80-0xBF>
   .openpak_ksp=1:0x5610:0x40:<retail 0xC0-0xFF>,<OpenPak 0xC0-0xFF>
   [FS:fdaf163288e10805]
   (the same four lines)
   [FS:01ed6b874c1fef41]
   (the same four lines)
   [FS:7b902837f2002749]
   (the same four lines)
   [FS:f4800749fa5f1188]
   (the same four lines)
   [FS:18a5c20aca04ad0c]
   (the same four lines)
   # OpenPak Save Data Cloud ends here.
   ```

   Section `1` is `.rodata`, and the offset counts from the start of the decompressed section.
   There are four 0x40-byte lines because hekate reads 511 bytes per line, and one 0x100-byte line
   would be 1054.
2. Includes `kip1patch=openpak_ksp` in OpenPak's own generated `[OpenPak (emuMMC)]` or
   `[OpenPak (sysMMC)]` boot entry (for **the same MMC the app is running on**) inside
   `/bootloader/ini/openpak.ini` and, when Launch menu mode is selected, inside the appended
   `# OpenPak start` … `# OpenPak end` block in `bootloader/hekate_ipl.ini`. The app asks
   exosphère (spl config 65007) whether it is on emuMMC. Existing user entries in
   `hekate_ipl.ini` (including `stock=1` entries) are never modified.

**Selecting Nintendo** removes OpenPak's appended block from `hekate_ipl.ini` (and strips
`kip1patch=openpak_ksp` from `openpak.ini`). Once neither `hekate_ipl.ini` nor `openpak.ini`
asks for `openpak_ksp`, it takes OpenPak's lines out of `patches.ini`, along with any `[FS:…]`
header that held only them. If OpenPak created the file, the file is deleted. If a user-edited
entry in `hekate_ipl.ini` still manually asks for `openpak_ksp`, `patches.ini` is left alone and
the app says so.

### What is kept

Every other line of both files keeps its bytes, including CRLF line endings, comments, other KIPs'
sections and other patches for the same FS (sigpatch packs ship `[FS:34383ee799926340]` too:
hekate merges sections with the same id). The only thing OpenPak may add to the user's own text is
a final newline, when the file had none. Before each edit, `patches.ini` is copied to
`/switch/openpak/system/patches.ini.previous`. Re-selecting OpenPak with the block already at the
end writes nothing.

## Safety

- **Firmware gate.** Save Data Cloud is set up only when `setsys` reports 23.0.0, 23.0.1, 23.5.0 or 23.6.0. The
  `[FS:…]` sections only match those six KIP hashes, so on any other FS hekate skips them.
- **hekate checks the bytes it replaces.** Each line carries the retail bytes (`src`). hekate writes
  `dst` only if the KIP holds `src` (or already `dst`). Otherwise it prints "Patch mismatch" and
  stops. A wrong `src` cannot corrupt FS; a wrong `dst` would only break save-cloud verification.
  FS still boots.
- **Only entries for this MMC.** A sysMMC on another firmware never gets the request (see the boot
  stop below).
- **Refusals leave files alone.** OpenPak does not edit a `patches.ini` that has a NUL byte, a line
  over 510 bytes (hekate would read it as two lines), or more than 64 KiB. It also does not edit one
  whose FS sections would go past hekate's 16 patch sets per KIP (hekate does not check that
  bound). In each case OpenPak still goes on, the request is not added, and the NRO shows why.
  None of this ever makes the OpenPak/Nintendo switch fail.
- **Log and dry run.** Every enable, and every remove that has something to do, writes
  `/switch/openpak/system/save-data-cloud.log`. It records the firmware, the MMC, and the lines
  added and removed in both files, and the boot entries that ask for `openpak_ksp`. In a dry run,
  OpenPak works everything out and logs it, but writes neither file, and the NRO says so on screen.
  Starting with v0.3.22, the default build writes the patch and boot request. Reapply OpenPak after
  updating from v0.3.21, which always ran dry, then reboot through the matching hekate entry.
  An empty file at `/switch/openpak/save-data-cloud.dry-run` opts in to a dry run. A build compiled
  with `OPENPAK_KSP_DRY_RUN=1` also always runs dry, regardless of that file.

### The retail bytes: extracted automatically on-console or supplied at runtime

`src` has to be the retail modulus from the console's FS KIP:

- **`openpak.nro` never ships Nintendo's bytes.** OpenPak does not distribute Nintendo's modulus
  bytes in source or binaries. Instead, `ksp_install` first checks for a cached 256-byte modulus at
  `sdmc:/config/openpak/ksp-retail-modulus.bin`.
- **On-console extraction (`BuiltInSystem` NAND + `sdmc:/switch/prod.keys`).** When the cached file
  is missing, `openpak.nro` reads the user's `package2_key_*` entries from `sdmc:/switch/prod.keys`
  (or `sdmc:/prod.keys`, dumped by the user with Lockpick_RCM), mounts the `0100000000000819` or
  `010000000000081b` BuiltInSystem data archive (`nx/package2`), decrypts the `PK21` header and
  sections in memory, finds the matching `FS` KIP by SHA-256 prefix, BLZ-decompresses `.rodata`,
  slices the 256-byte modulus at `.rodata + 0x5550`, and caches it at
  `sdmc:/config/openpak/ksp-retail-modulus.bin` (skipping the write in dry runs). If `prod.keys` is
  missing or outdated, `ksp_install` skips Save Data Cloud cleanly without failing the rest of the
  OpenPak switch and instructs the user to dump/update `prod.keys` with Lockpick_RCM. See
  [Switch setup — Cloud saves](https://docs.openpak.org/players/setup/switch/#cloud-saves).
- **hekate checks `src` before writing.** hekate compares `src` with the real FS KIP at every
  boot before writing `dst`, so a wrong file can only stop safely at hekate's prompt rather than
  corrupting FS. When host-only tests run `make test`, `tools/test-system.py` exercises both a
  cached 256-byte fixture and full AES-CTR `package2` + `prod.keys` extraction.

OpenPak's modulus (`dst`) is its public key; the saves server holds the private half.

## Things to know before relying on it

- **A firmware update while OpenPak is on stops the boot at hekate.** With a new FS the sections no
  longer match, the entry still asks for `openpak_ksp`, and hekate shows *Failed to apply
  'openpak_ksp'! Press POWER to continue*. POWER boots on without the patch. Select **Nintendo**
  before updating the firmware (OpenPak has to be set up again for a new firmware anyway).
- **Replacing `patches.ini` wholesale while OpenPak is on** (some sigpatch packs do) removes the
  sections while the entry still asks for them, which leads to the same prompt. Select OpenPak
  again afterwards: the block is appended to the new file.
- **hekate must know the FS** (23.0.0 is in hekate 6.5.4's built-in table, 23.5.0 needs 6.5.5, 23.6.0 needs 6.5.6).
  The emuMMC patch keys off the built-in entry, and OpenPak's section merges into it.

## Recovery without the console (PC card reader)

1. In `bootloader/hekate_ipl.ini`, delete every `kip1patch=openpak_ksp` line. If `openpak_ksp` was
   added to a `kip1patch=` line of your own, remove only that name and its comma. Do this first:
   an entry that asks for a set `patches.ini` no longer has stops the boot (see above).
2. In `bootloader/patches.ini`, delete from the first `# OpenPak Save Data Cloud` line through
   `# OpenPak Save Data Cloud ends here.`. If the file is then empty and was not there before
   OpenPak, delete it.
3. Optional: `/switch/openpak/system/patches.ini.previous` is the file as it was before OpenPak's
   last edit, and `boot.original` in the same folder is `hekate_ipl.ini` from before OpenPak.

Nothing here touches NAND. The patch exists only in the package2 that hekate builds in memory at
boot.

## Not yet verified

- On hardware: the console booting with the block, and FS accepting a package signed by OpenPak's
  key (fs-transfer.md §7.1).
- That this console's boot entry is a hekate `pkg3=`/`fss0=` launch and not a chainloaded fusée
  (fs-transfer.md §7.6). With a chainloaded fusée, patches.ini is not read at all.
