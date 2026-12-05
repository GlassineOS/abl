/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * GlassineOS block-list hand-off, the bootloader's side (GlassineOS/boot
 * docs/blocklist.md, "The record", format 1; GlassineOS/hub#55): when the
 * hand-back answers boot=set:<id>, boot the kernel image named by the record
 * near the end of the boot partition instead of that partition's own image.
 *
 * BlocklistParse.c holds every check of bytes read from disk, a SHA-256 and the
 * extent arithmetic. It uses no library function and no firmware service, so
 * glassine/test-blocklist compiles it on the host. Blocklist.c is the firmware
 * side (block I/O only; nothing is written, no register is touched).
 */
#ifndef __GLASSINE_BLOCKLIST_H__
#define __GLASSINE_BLOCKLIST_H__

#define BL_RECORD_SIZE      4096
/* The record is at (boot partition size - BL_RECORD_BACK). */
#define BL_RECORD_BACK      65536
#define BL_EXTENTS_MAX      248
#define BL_BLOCK            4096
#define BL_NAME_SIZE        32
/* An image is never larger than this whatever the partition says (the boot
 * partition is 64 MiB on the Note Air); the kernel image buffer is allocated
 * from it. */
#define BL_IMAGE_ABS_MAX    (128ULL << 20)

typedef struct {
  UINT64 First; /* in BL_BLOCK blocks from the start of the partition */
  UINT64 Count;
} BL_EXTENT;

typedef struct {
  CHAR8 Id[17];       /* 16 lower-case hex digits and a zero */
  UINT64 ImageSize;   /* bytes, a multiple of BL_BLOCK, > 0 */
  UINT8 Sha256[32];   /* of the image */
  UINT32 ExtentCount; /* 1 .. BL_EXTENTS_MAX */
  BL_EXTENT Extent[BL_EXTENTS_MAX];
} BL_RECORD;

/* An image read and checked by BlocklistLoad. Buffer is NULL when there is
 * none. Pages is what to free, Size is the boot image's own size (what
 * LoadImage reports for an image from the boot partition). */
typedef struct {
  VOID *Buffer;
  UINTN Pages;
  UINT32 Size;
} BL_IMAGE;

/* A record read from disk, checked as docs/blocklist.md says: magic, format 1,
 * the reserved bytes zero, the extent count, the partition name "userdata",
 * the image size (a multiple of the block, at most BootBytes minus
 * BL_RECORD_BACK and at most BL_IMAGE_ABS_MAX), every extent inside the
 * partition (UserBytes, without overflow), and the extents adding up to
 * exactly ImageSize. FALSE: no usable record. */
BOOLEAN
BlocklistParseRecord (CONST UINT8 *Rec, UINT64 UserBytes, UINT64 BootBytes,
                      BL_RECORD *Out);

/* The answer's id and the record's name the same image. SetRec is the answer's
 * set_rec (empty, or 64 lower-case hex digits). The comparison of set_rec with
 * the record is NOT decided yet (GlassineOS/boot docs/blocklist.md is being
 * revised): see the body. */
BOOLEAN
BlocklistRecordMatches (CONST BL_RECORD *Rec, CONST CHAR8 *Id,
                        CONST CHAR8 *SetRec);

/* SHA-256 of Len bytes, in plain C: this firmware's EFI_HASH2_PROTOCOL path
 * (avb_sha256_*) has never run on this device and swallows its errors. */
VOID
BlocklistSha256 (CONST UINT8 *Data, UINT64 Len, UINT8 Out[32]);

#ifndef GLASSINE_HOST_TEST
/* Firmware side (Blocklist.c): for boot=set:<Id> with set_rec SetRec, read the
 * record of the current slot's boot partition and the image it names from
 * userdata, and check them all. TRUE: Out holds the checked image. FALSE: Out
 * holds none and nothing is allocated; boot the boot partition. */
BOOLEAN
BlocklistLoad (CONST CHAR8 *Id, CONST CHAR8 *SetRec, BL_IMAGE *Out);
#endif

#endif
