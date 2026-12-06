/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * GlassineOS block-list hand-off, the firmware side (GlassineOS/boot
 * docs/blocklist.md, hub#55): read the kernel image that the record near the
 * end of the slot's boot partition names, from the extents of that image's
 * file on userdata, and check it, before anything boots it. The caller then
 * boots the buffer through the path that boots an image from the boot
 * partition (LinuxLoader.c).
 *
 * The floor: every failure returns FALSE with nothing allocated, and the
 * caller boots the boot partition as without this code. Only the block I/O
 * protocol of two partitions (userdata, the slot's boot) is used, for reads;
 * no register is touched (no MMIO), no storage is written. The loops are
 * bounded: at most BL_EXTENTS_MAX extents of at most BL_IMAGE_ABS_MAX bytes
 * together, read in chunks.
 */
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/LinuxLoaderLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PartitionTableUpdate.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/BootLinux.h>
#include <Library/BootImage.h>
#include <Protocol/BlockIo.h>
#include <Uefi.h>

#include "Blocklist.h"

#define BL_CHUNK (4U << 20)

/* A partition by its GPT name: exactly one non-removable match, usable. */
STATIC EFI_BLOCK_IO_PROTOCOL *
FindPart (CHAR16 *Name, UINT64 *Bytes)
{
  PartiSelectFilter Filter;
  HandleInfo Info[1];
  UINT32 Count = 1;
  EFI_BLOCK_IO_PROTOCOL *BlkIo;

  Filter.RootDeviceType = NULL;
  Filter.PartitionLabel = Name;
  Filter.VolumeName = NULL;
  if (GetBlkIOHandles (BLK_IO_SEL_PARTITIONED_MBR |
                       BLK_IO_SEL_PARTITIONED_GPT |
                       BLK_IO_SEL_MEDIA_TYPE_NON_REMOVABLE |
                       BLK_IO_SEL_MATCH_PARTITION_LABEL,
                       &Filter, Info, &Count) != EFI_SUCCESS || Count != 1)
    return NULL;
  BlkIo = Info[0].BlkIo;
  if (BlkIo == NULL || BlkIo->Media == NULL || !BlkIo->Media->MediaPresent ||
      BlkIo->Media->BlockSize == 0 || (BL_BLOCK % BlkIo->Media->BlockSize) != 0)
    return NULL;
  *Bytes = (BlkIo->Media->LastBlock + 1) * (UINT64)BlkIo->Media->BlockSize;
  return BlkIo;
}

BOOLEAN
BlocklistLoad (CONST CHAR8 *Id, CONST CHAR8 *SetRec, BL_IMAGE *Out)
{
  EFI_BLOCK_IO_PROTOCOL *Boot;
  EFI_BLOCK_IO_PROTOCOL *User;
  UINT64 BootBytes = 0;
  UINT64 UserBytes = 0;
  CHAR16 BootName[MAX_GPT_NAME_SIZE];
  CHAR16 UserName[] = L"userdata";
  Slot Cur;
  UINT8 *RecBuf = NULL;
  UINT8 *Image = NULL;
  UINTN ImagePages = 0;
  UINT32 Bs;
  UINT32 Actual = 0;
  UINT32 PageSize = 0;
  UINT32 E;
  UINT64 Off = 0;
  UINT8 Digest[32];
  UINT32 I;
  BOOLEAN Ok = FALSE;
  STATIC BL_RECORD Rec; /* 4 KiB: not on the stack */

  Out->Buffer = NULL;

  /* The boot partition the baseline would boot: the current slot's. */
  Cur = GetCurrentSlotSuffix ();
  if (StrnCpyS (BootName, ARRAY_SIZE (BootName), L"boot", 4) != EFI_SUCCESS ||
      StrnCatS (BootName, ARRAY_SIZE (BootName), Cur.Suffix,
                StrLen (Cur.Suffix)) != EFI_SUCCESS)
    return FALSE;
  Boot = FindPart (BootName, &BootBytes);
  User = FindPart (UserName, &UserBytes);
  if (Boot == NULL || User == NULL) {
    DEBUG ((EFI_D_INFO, "glassine: set: no %s or no userdata: boot partition\n",
            BootName));
    return FALSE;
  }
  if (BootBytes <= BL_RECORD_BACK + BL_RECORD_SIZE ||
      ((BootBytes - BL_RECORD_BACK) % Boot->Media->BlockSize) != 0) {
    DEBUG ((EFI_D_INFO, "glassine: set: boot partition too small\n"));
    return FALSE;
  }

  RecBuf = AllocatePages (EFI_SIZE_TO_PAGES (BL_RECORD_SIZE));
  if (RecBuf == NULL)
    return FALSE;
  if (Boot->ReadBlocks (Boot, Boot->Media->MediaId,
                        (BootBytes - BL_RECORD_BACK) / Boot->Media->BlockSize,
                        BL_RECORD_SIZE, RecBuf) != EFI_SUCCESS) {
    DEBUG ((EFI_D_ERROR, "glassine: set: record unreadable: boot partition\n"));
    goto out;
  }
  if (!BlocklistParseRecord (RecBuf, UserBytes, BootBytes, &Rec) ||
      !BlocklistRecordMatches (&Rec, Id, SetRec)) {
    DEBUG ((EFI_D_INFO, "glassine: set %a: no matching record: boot "
                        "partition\n", Id));
    goto out;
  }

  /* The image, plus one zeroed page as LoadImage's buffer has room for. */
  ImagePages = EFI_SIZE_TO_PAGES ((UINTN)Rec.ImageSize) + 1;
  Image = AllocatePages (ImagePages);
  if (Image == NULL)
    goto out;
  gBS->SetMem (Image + Rec.ImageSize, EFI_PAGES_TO_SIZE (ImagePages) -
                                      (UINTN)Rec.ImageSize, 0);

  Bs = User->Media->BlockSize;
  for (E = 0; E < Rec.ExtentCount; E++) {
    UINT64 Pos = Rec.Extent[E].First * BL_BLOCK; /* < UserBytes: no overflow */
    UINT64 Left = Rec.Extent[E].Count * BL_BLOCK;

    while (Left > 0) {
      UINT64 N = Left < BL_CHUNK ? Left : BL_CHUNK;

      /* Off + N <= ImageSize: the extents add up to it exactly. */
      if (User->ReadBlocks (User, User->Media->MediaId, Pos / Bs, (UINTN)N,
                            Image + Off) != EFI_SUCCESS) {
        DEBUG ((EFI_D_ERROR, "glassine: set %a: extent %u unreadable: boot "
                             "partition\n", Id, E));
        goto out;
      }
      Pos += N;
      Off += N;
      Left -= N;
    }
  }
  if (Off != Rec.ImageSize)
    goto out;

  BlocklistSha256 (Image, Rec.ImageSize, Digest);
  for (I = 0; I < 32; I++) {
    if (Digest[I] != Rec.Sha256[I]) {
      DEBUG ((EFI_D_ERROR, "glassine: set %a: sha256 differs: boot "
                           "partition\n", Id));
      goto out;
    }
  }

  /* The checks LoadImage makes of an image from the boot partition. */
  if (CheckImageHeader (Image, BOOT_IMG_MAX_PAGE_SIZE, &Actual, &PageSize,
                        FALSE) != EFI_SUCCESS || Actual > Rec.ImageSize) {
    DEBUG ((EFI_D_ERROR, "glassine: set %a: not a boot image: boot "
                         "partition\n", Id));
    goto out;
  }

  Out->Buffer = Image;
  Out->Pages = ImagePages;
  Out->Size = Actual;
  Image = NULL;
  Ok = TRUE;
  DEBUG ((EFI_D_INFO, "glassine: set %a: %llu bytes read and checked\n", Id,
          Rec.ImageSize));

out:
  if (Image != NULL)
    gBS->FreePages ((EFI_PHYSICAL_ADDRESS)(UINTN)Image, ImagePages);
  if (RecBuf != NULL)
    gBS->FreePages ((EFI_PHYSICAL_ADDRESS)(UINTN)RecBuf,
                    EFI_SIZE_TO_PAGES (BL_RECORD_SIZE));
  return Ok;
}
