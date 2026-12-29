/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * GlassineOS hand-back: this bootloader as the parent of the GlassineOS loader
 * (GlassineOS/boot specs/012-device-boot-partition, docs/handback.md,
 * docs/boot-partition.md "The raw form", format 1).
 *
 * HandbackParse.c holds the checks of what is read from disk and from the
 * loader's exit data. It uses no library function and no firmware service, so
 * glassine/test-handback compiles it on the host and runs it against the
 * contract's cases. Handback.c is the firmware side.
 */
#ifndef __GLASSINE_HANDBACK_H__
#define __GLASSINE_HANDBACK_H__

#include "Blocklist.h"

/* The boot partition's raw form (docs/boot-partition.md, "The raw form"): the
 * region table, at the start and in the last 4096 bytes. */
#define HB_TABLE_SIZE        4096
#define HB_TABLE_ENTRIES_MAX 62
/* The region "loader" (docs/handback.md, "The loader region"): a 4096-byte
 * header, then the image. */
#define HB_HEADER_SIZE       4096
#define HB_IMAGE_MAX         ((3ULL << 20) - 4096)

/* The exit data: the UCS-2 prefix "GLASSINE-HANDBACK" and its zero, then at
 * most HB_ANSWER_MAX bytes of answer. */
#define HB_PREFIX_BYTES      36
#define HB_ANSWER_MAX        4096

typedef enum {
  HB_FLOOR = 0,  /* no valid answer: boot the baseline */
  HB_BASELINE,
  HB_RECOVERY,
  HB_SET,
  HB_ANDROID,    /* boot=other:android: the Android slot, this start only */
} HB_BOOT;

/* What this parent announces in the load options (docs/handback.md, "Load
 * options", glassine.answers=): the boot= forms it acts on besides baseline. */
#define HB_LOAD_OPTIONS L"glassine.handback=1 glassine.answers=recovery,set,other:android"
/* Appended to HB_LOAD_OPTIONS: the slot the GPT names active when the loader
 * starts, one character: a, b, or - (none). Informative: the parent boots the
 * GlassineOS slot for every GlassineOS answer whatever this says
 * (HandbackOnce); a loader may log it or tell the system. */
#define HB_ACTIVE_WORD  L" glassine.active_slot=-"

/* What boot=recovery starts (LinuxLoader.c): the GlassineOS recovery, in a
 * partition of its own. Without the partition, or without an image in it, the
 * unsuffixed `recovery` partition, which every other recovery request starts
 * always (it holds the other system's recovery). */
#define HB_RECOVERY_PARTITION L"glassine-recovery"

typedef UINT32 (*HB_CRC32) (CONST UINT8 *Data, UINTN Size);

/* The region "loader" from one copy of the region table, which must be valid
 * as a whole for a partition of PartBytes bytes (magic, format, CRC, size, and
 * every entry: its CRC, name, alignment, bounds, no overlap, no repeat). FALSE:
 * this copy can't be used. */
BOOLEAN
HandbackFindLoader (CONST UINT8 *Table, UINT64 PartBytes, HB_CRC32 Crc,
                    UINT64 *Offset, UINT64 *Size);

/* The image size and its CRC-32 from the loader region's 4096-byte header, as
 * docs/handback.md, "The loader region", says. RegionBytes: the region's size.
 * FALSE: no loader. */
BOOLEAN
HandbackCheckHeader (CONST UINT8 *Header, UINT64 RegionBytes, HB_CRC32 Crc,
                     UINT64 *ImageSize, UINT32 *ImageCrc);

/* What the exit data asks for ("What the parent does with it"). Anything but
 * a whole, checked answer of format 1 with a known boot= is HB_FLOOR. For
 * HB_SET, Id gets the set's 16 hex digits and a zero, and SetRec the answer's
 * set_rec: empty, or 64 lower-case hex digits and a zero (a set_rec of any
 * other form, or given twice, makes the answer HB_FLOOR). */
HB_BOOT
HandbackParse (CONST UINT8 *Data, UINTN Size, HB_CRC32 Crc, CHAR8 Id[17],
               CHAR8 SetRec[65]);

/* The slot this start boots without FindBootableSlot (SetSlotOnce), from the
 * answer and the slot the GPT names active (Active: 'a', 'b', or 0 for none).
 * The loader runs on every normal start, whichever slot is active; its answer
 * decides, the GPT only decides when there is no answer:
 *   HB_FLOOR (no valid answer)   HB_ONCE_NONE: the GPT's slot, as before the
 *                                loader (FindBootableSlot)
 *   HB_RECOVERY                  HB_ONCE_NONE: HB_RECOVERY_PARTITION, else
 *                                the recovery partition
 *   HB_BASELINE, HB_SET          GlassineOS = slot _b: HB_ONCE_NONE when _b is
 *                                active (FindBootableSlot, as v3.5), else
 *                                HB_ONCE_B (no attribute written)
 *   HB_ANDROID                   HB_ONCE_A (no attribute written)
 * The answer is never written to the GPT: GlassineOS re-pins slot _b after a
 * start it accepts. */
typedef enum {
  HB_ONCE_NONE = 0,
  HB_ONCE_A,
  HB_ONCE_B,
} HB_ONCE;

HB_ONCE
HandbackOnce (HB_BOOT Answer, CHAR8 Active);

/* The firmware side: on every normal start of an A/B table, start the loader
 * and read its answer. Active is the GPT's active slot ('a', 'b', 0), passed
 * on in the load options (HB_ACTIVE_WORD). HB_RECOVERY or HB_ANDROID when the
 * loader asks for one of them; HB_SET only when the loader asks for a set and
 * BlocklistLoad read and checked its image (Set then holds it); HB_BASELINE
 * for the baseline and for a set that fails; every failure of the loader, its
 * partition or its answer is HB_FLOOR. */
HB_BOOT
HandbackAsk (EFI_HANDLE ParentImage, CHAR8 Active, BL_IMAGE *Set);

#endif
