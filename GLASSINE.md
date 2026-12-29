# GlassineOS ABL

This is the Android bootloader (ABL) that GlassineOS runs on the Onyx Boox Note Air
(Snapdragon 636). It is Qualcomm's open-source `LinuxLoader` with GlassineOS's changes on
top. The [Note Air page](https://docs.glassine.org/devices/onyx-noteair/#boot-chain)
describes the boot chain and what each change is for. Upstream's files describe the
EDK II tree itself.

**Status:** this is what the Note Air runs (v3.7, since 2026-12-29). The commit under
[Reproducing the flashed build](#reproducing-the-flashed-build) rebuilds the flashed
image byte for byte.

Written largely by AI agents and not reviewed by anyone who knows this bootloader well.
None of it has been sent upstream (`Glassine-Upstream: not-submitted (unreviewed)` in
each commit).

## Branches and tags

| Ref | What |
|---|---|
| `glassine/LA.UM.7.2.c25-12600-sdm660.0` | the default branch: the upstream tree, then GlassineOS's commits |
| `LA.UM.7.2.c25-12600-sdm660.0-glassine3` | the flashed build, v3.7: starts the GlassineOS recovery from its own partition (checksums in [Reproducing the flashed build](#reproducing-the-flashed-build)) |
| `LA.UM.7.2.c25-12600-sdm660.0-glassine2` | the build flashed before v3.7, v3.6: the loader on every normal start (checksums in [Reproducing the flashed build](#reproducing-the-flashed-build)) |
| `LA.UM.7.2.c25-12600-sdm660.0-glassine1` | the earlier flashed build, v3.2 (checksums in [Reproducing the flashed build](#reproducing-the-flashed-build)) |

The first commit imports the upstream tree, without its history:

| | |
|---|---|
| Upstream | `https://git.codelinaro.org/clo/la/abl/tianocore/edk2.git` |
| Tag | `LA.UM.7.2.c25-12600-sdm660.0` |
| Commit | `0503c04ea480ded66a23274e7c115ee96c4249ff` |
| Tree | `a48099efdfe2cb0f02006f273db1f2caf7989f96` (the import commit has the same tree) |

## Changes

One commit per change, in this order:

| Commit | Change |
|---|---|
| BaseTools: build with current GCC and Clang | two warnings off that newer compilers turn into errors |
| QcomModulePkg: no graphical fastboot menu | the menu hangs on the e-ink panel and blocks fastboot's USB |
| FastbootLib: add oem reboot-edl and oem reboot-recovery | reach EDL and recovery from fastboot |
| FastbootLib: add oem test-sensor | reads the hall sensor under a watchdog; a diagnostic |
| LinuxLoader: closed cover at power-on enters fastboot | a way into the bootloader without a working OS |
| LinuxLoader: send the Root of Trust as the stock bootloader does | Android's disk encryption key unseals; recovery can read the data |
| LinuxLoader: give Android the stock dm-verity command line | what Android's init expects |
| BootLib, avb: boot the recovery partition on an A/B table | stock A/B bootloaders only boot `boot_<slot>` |
| LinuxLoader: point the verity device at the active slot's system | stock hard-wires slot A's system partition |
| LinuxLoader: start the GlassineOS loader on slot B; the loader from the boot partition's region table (branch `glassine/handback`, flashed as v3.3) | the loader counts starts and can ask for the recovery; any failure boots `boot_b` as before |
| LinuxLoader: Android once from the hand-back, no slot attribute written (branch `glassine/android-once`, on `glassine/handback`; flashed as v3.4) | the loader's start menu can start slot A's Android for one start (`boot=other:android`); the slot is held in RAM, no GPT attribute is written, so the next start is slot B's |
| LinuxLoader: boot a block-list kernel set from the hand-back (branch `glassine/blocklist-set`, on `glassine/android-once`; flashed as v3.5) | `boot=set:<id>` boots the kernel image that the record in `boot_b` names (its extents on userdata, sha256 checked) through the path that boots `boot_b`'s image; any failure boots `boot_b`. FVMAIN_COMPACT 44,512 B free (was 46,832). `glassine/test-blocklist` |
| LinuxLoader: start the GlassineOS loader on every normal start, whichever slot is active (branch `glassine/loader-every-start`, on `glassine/blocklist-set`; flashed as v3.6, tag `…-glassine2`) | the loader no longer runs on slot B only: a permanent switch to slot A can't lock it out. Its answer decides (`HandbackOnce`): GlassineOS (baseline, set) = slot B, for this start only when A is active; Android once = slot A; no valid answer = the GPT's active slot as without the loader. No GPT write on this path. Load options gain `glassine.active_slot=a\|b\|-`. `glassine/test-handback` covers the decision. FVMAIN_COMPACT 44,376 B free (was 44,512) |
| LinuxLoader: the GlassineOS recovery from its own partition (branch `glassine/own-recovery`, on `glassine/loader-every-start`; flashed as v3.7) | the loader's `boot=recovery` starts the image in the partition `glassine-recovery`; without that partition, without an image header in it, or when it can't be loaded, `recovery` as before. The reboot reason, the boot control block and `oem reboot-recovery` never look at the new partition: they start `recovery`, which holds the other system's recovery (TWRP). An image that starts and then hangs isn't caught here: the cover at power-on, then `oem reboot-recovery`, still reaches `recovery` |

Each commit message says how the change can fail and the way back. Only the tag is
build-tested: the commits before it were split by hand and haven't been built one by
one.

Identifiers and log messages in the changes keep the `NA1` prefix (`NA1_HALL_GPIO_INOUT`,
`"NA1: VBSendRot success"`). The log strings are compiled into the image, so renaming
them would change the flashed build.

`.safety-scan` lists, one by one, the upstream files that the organization's safety scan
flags (prebuilt UEFI Shell binaries, Python's test certificates, EDK II's test signing
key, board data of other platforms). They are upstream's, public in the upstream tree,
and none goes into the ABL.

The changes are under the license of the file they're in: BSD-3-Clause for
`QcomModulePkg`, the BSD license of the EDK II package elsewhere. `glassine/` is
BSD-3-Clause.

## Building

Needs Docker and git.

```sh
glassine/build                 # output in ~/.cache/glassine/abl
glassine/build --out DIR
```

The script exports `HEAD` into the output folder, builds it in the image from
`glassine/Dockerfile` (Ubuntu 20.04, Clang 10), and signs it with
[qtestsign](https://github.com/msm8916-mainline/qtestsign) at a fixed commit. It writes
`abl-unsigned.elf` and `abl.elf` and prints both checksums. The first build takes about
five minutes.

**Signing format v5 is required.** The Note Air's XBL checks the ABL's signature
format but not its key, so qtestsign's dummy certificate chain is accepted. An image
signed in format v3 (qtestsign's default) is rejected without a message, and the device
drops into EDL. The script always passes `-v 5`. No signing key is involved, and none
is in this repository.

## Reproducing the flashed build

Upstream prints the build date and time (`__DATE__`, `__TIME__`) in "Loader Build Info"
and "Fastboot Build Info", so two builds of the same commit differ in those bytes.
`--stamps` sets them. With the stamps of the flashed build, the tag `…-glassine3` (v3.7)
builds the flashed image byte for byte:

```sh
git checkout LA.UM.7.2.c25-12600-sdm660.0-glassine3
glassine/build --stamps "Jun  3 2026 15:38:04" "Mar 30 2026 16:48:45"
```

| File | sha256 |
|---|---|
| `abl-unsigned.elf` | `536a415172cb646c3e657e60f7e204df8e00f9e859bb7961c6d27103dca0ad21` |
| `abl.elf` | `a8a976fc8c056cdc939ff2a02fce0f779f7580cb182c613edfbe31eeb59139be` |

The build before it (v3.6) is the tag `…-glassine2`; with the same command its
`abl-unsigned.elf` is `8b0f8a2e3c3d31755ee564bd56fb82d40061be09958ee07e8ab6163c79596579`
and its `abl.elf` is `f41f6cbfd4dfac8ab8030107479dac55084b8597eb3c018ea3bf6d8bb447b180`.

An earlier flashed build (v3.2) is the tag `…-glassine1`; with the same command its
`abl-unsigned.elf` is `dcb234f4dc4e0b217c3c9d312cb2f167460ea1c3a78ca7c9b122921ab95a369a`
and its `abl.elf` is `348be699ae2b5c58a4953e003cc8b2e0b7cc3601375aadadfb9676b4c3092183`.
The two stamps differ because that build compiled FastbootLib in an earlier, incremental
build.

Between v3.2 and v3.6, v3.3 (hand-back, `abl.elf` `ec947085…`), v3.4 (Android once, `bb5710ed…`)
and v3.5 (block-list set, `27edcd68…`) were flashed too; their commits are reachable
through the merge commits of their pull requests.

## Flashing

This README doesn't cover flashing. Write the
[gate](https://docs.glassine.org/guides/irreversible-operations/) first. The short
version: an ABL that doesn't boot leaves the device without fastboot and without
Android, so the only way back is the hardware EDL route with the last known-good build
on disk ([Undoing each
step](https://docs.glassine.org/devices/onyx-noteair/#undoing-each-step)). Before
flashing, have that route tried on the device, the battery charged, and the image you
restore checked against its sha256.

## Image size

`glassine/build` prints GenFv's size lines for each firmware volume. For the flashed
build:

| Volume | Size | Used | Free | Size set by |
|---|---|---|---|---|
| `FVMAIN` (uncompressed, holds `LinuxLoader.efi`) | 311,488 | 311,472 | 16 | its contents: `NumBlocks = 0` in `QcomModulePkg/QcomModulePkg.fdf` |
| `FVMAIN_COMPACT` (compressed `FVMAIN`, the image in `abl.elf`) | 139,264 | 89,800 | 49,464 | `BlockSize` × `NumBlocks` of the flash device in the same file |

The `glassine/handback` branch (the loader hand-back, flashed as v3.3) at `b4a896c` (and
`bb8ec3b`, a comment only: the same bytes), with
the flashed build's stamps: `FVMAIN` 315,584 / 315,568 / 16, `FVMAIN_COMPACT` 139,264 /
92,048 / 47,216 (2,248 bytes more than the flashed build); `abl.elf` sha256
`ec947085ee2d0ee4107b693d928e0e2529c16000de31eddb6fed1f5e6e554cb0`, the same in two
builds. `glassine/test-handback` runs the region table, header and answer checks on the
host.

The `glassine/android-once` branch (Android once, flashed as v3.4) at the commit that adds
it, with the same stamps: `FVMAIN` 319,680 / 319,664 / 16, `FVMAIN_COMPACT` 139,264 /
92,432 / 46,832 (384 bytes more than `glassine/handback`); `abl-unsigned.elf` sha256
`f8ea89dbba679e094fbec002fc4a27c42341ebdd475beba0a67d01c0cb455af0`, `abl.elf` sha256
`bb5710ed68ef7fdb28482c2b627f98ece86d081dd44640bf744676aa33943cad`, the same in two
builds. `glassine/test-handback` covers the `other:android` answer.

The `glassine/loader-every-start` branch (the loader on every start, flashed as v3.6, tag `…-glassine2`) at the
commit that adds it, with the same stamps: `FVMAIN` 327,872 / 327,856 / 16,
`FVMAIN_COMPACT` 139,264 / 94,888 / 44,376 (136 bytes more than `glassine/blocklist-set`);
`abl-unsigned.elf` sha256 `8b0f8a2e3c3d31755ee564bd56fb82d40061be09958ee07e8ab6163c79596579`,
`abl.elf` sha256 `f41f6cbfd4dfac8ab8030107479dac55084b8597eb3c018ea3bf6d8bb447b180`, the same
in two builds. Against a rebuild of `glassine/blocklist-set` (`27edcd68…`, the flashed
bytes), only `LinuxLoader.obj`, `Handback.obj`, `HandbackParse.obj`, `Blocklist.obj` and
`LinuxLoader.lib` differ; every other object (BootLib, avb, FastbootLib included) is
byte-identical.

The `glassine/own-recovery` branch (the GlassineOS recovery's own partition, flashed as
v3.7) at the commit that adds it, with the same stamps: `FVMAIN` 327,872 / 327,856 / 16,
`FVMAIN_COMPACT` 139,264 / 95,016 / 44,248 (128 bytes more than
`glassine/loader-every-start`); `abl-unsigned.elf` sha256
`536a415172cb646c3e657e60f7e204df8e00f9e859bb7961c6d27103dca0ad21`, `abl.elf` sha256
`a8a976fc8c056cdc939ff2a02fce0f779f7580cb182c613edfbe31eeb59139be`, the same in two
builds.

`FVMAIN` is sized to fit what it holds, so its 16 free bytes are alignment padding, not
a limit. A build with 8 KiB of data added to `LinuxLoader` gave an `FVMAIN` of 319,680
bytes, again with 16 free, and built and signed without an error. The limit that applies is `FVMAIN_COMPACT`'s: about
48 KiB of compressed room in a flash device region of 0x22000 bytes, set in the FDF.
Don't take the region's size as free to grow: the image is loaded at `0x9FA00000`, and
what follows the region in memory isn't known. A RELEASE build, without the DEBUG
strings, would be smaller (untested on the device). A change that
grows the image should still be flashed only under the
[irreversible-operation gate](https://docs.glassine.org/guides/irreversible-operations/).
