/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * GlassineOS block-list hand-off: the checks of the record and a SHA-256
 * (GlassineOS/boot docs/blocklist.md, "The record", format 1; hub#55).
 *
 * Everything here reads bytes that came from disk, so every length is bounded
 * by a constant or the caller's partition sizes, every sum is checked for
 * overflow, and no library function is called (a BaseLib string function
 * ASSERTs on bad input in a DEBUG build, and an ASSERT is a hang).
 */
#ifdef GLASSINE_HOST_TEST
#include "HostTypes.h"
#else
#include <Uefi.h>
#endif
#include "Blocklist.h"

STATIC UINT32
Le32 (CONST UINT8 *P)
{
  return (UINT32)P[0] | ((UINT32)P[1] << 8) | ((UINT32)P[2] << 16) |
         ((UINT32)P[3] << 24);
}

STATIC UINT64
Le64 (CONST UINT8 *P)
{
  return (UINT64)Le32 (P) | ((UINT64)Le32 (P + 4) << 32);
}

STATIC BOOLEAN
IsLowerHex (UINT8 C)
{
  return (C >= '0' && C <= '9') || (C >= 'a' && C <= 'f');
}

BOOLEAN
BlocklistParseRecord (CONST UINT8 *Rec, UINT64 UserBytes, UINT64 BootBytes,
                      BL_RECORD *Out)
{
  STATIC CONST CHAR8 Magic[8] = {'G', 'L', 'B', 'L', 'K', 'L', 'S', 'T'};
  STATIC CONST CHAR8 Name[9] = {'u', 's', 'e', 'r', 'd', 'a', 't', 'a', 0};
  UINT64 UserBlocks;
  UINT64 MaxImage;
  UINT64 Sum = 0;
  UINT32 Count;
  UINT32 I;
  UINT32 K;

  if (Rec == NULL || Out == NULL)
    return FALSE;
  for (I = 0; I < 8; I++) {
    if (Rec[I] != (UINT8)Magic[I])
      return FALSE;
  }
  if (Le32 (Rec + 8) != 1)
    return FALSE;
  Count = Le32 (Rec + 12);
  if (Count < 1 || Count > BL_EXTENTS_MAX)
    return FALSE;
  for (I = 0; I < 16; I++) {
    if (!IsLowerHex (Rec[16 + I]))
      return FALSE;
  }
  /* The partition name: "userdata", then zeros to the end of the field. */
  for (I = 0; I < BL_NAME_SIZE; I++) {
    UINT8 Want = I < 9 ? (UINT8)Name[I] : 0;
    if (Rec[32 + I] != Want)
      return FALSE;
  }
  for (I = 104; I < 128; I++) {
    if (Rec[I] != 0)
      return FALSE;
  }

  if (BootBytes <= BL_RECORD_BACK)
    return FALSE;
  MaxImage = BootBytes - BL_RECORD_BACK;
  if (MaxImage > BL_IMAGE_ABS_MAX)
    MaxImage = BL_IMAGE_ABS_MAX;
  Out->ImageSize = Le64 (Rec + 64);
  if (Out->ImageSize == 0 || (Out->ImageSize % BL_BLOCK) != 0 ||
      Out->ImageSize > MaxImage)
    return FALSE;

  UserBlocks = UserBytes / BL_BLOCK;
  for (I = 0; I < Count; I++) {
    UINT64 First = Le64 (Rec + 128 + 16 * I);
    UINT64 N = Le64 (Rec + 128 + 16 * I + 8);

    if (N == 0 || First >= UserBlocks || N > UserBlocks - First)
      return FALSE;
    /* Sum <= ImageSize / BL_BLOCK at every step, so it can't overflow. */
    if (N > Out->ImageSize / BL_BLOCK - Sum)
      return FALSE;
    Sum += N;
    Out->Extent[I].First = First;
    Out->Extent[I].Count = N;
  }
  if (Sum != Out->ImageSize / BL_BLOCK)
    return FALSE;

  for (I = 0; I < 16; I++)
    Out->Id[I] = (CHAR8)Rec[16 + I];
  Out->Id[16] = 0;
  for (K = 0; K < 32; K++)
    Out->Sha256[K] = Rec[72 + K];
  Out->ExtentCount = Count;
  return TRUE;
}

BOOLEAN
BlocklistRecordMatches (CONST BL_RECORD *Rec, CONST CHAR8 *Id,
                        CONST CHAR8 *SetRec)
{
  UINTN I;

  if (Rec == NULL || Id == NULL)
    return FALSE;
  for (I = 0; I < 16; I++) {
    if (Id[I] != Rec->Id[I])
      return FALSE;
  }
  /* set_rec is the image's sha256 (record bytes 72..103) as 64 lower-case hex
   * digits (GlassineOS/boot docs/blocklist.md). Empty or different: no match. */
  if (SetRec == NULL)
    return FALSE;
  for (I = 0; I < 32; I++) {
    UINT8 B = Rec->Sha256[I];
    UINT8 Hi = (UINT8)(B >> 4);
    UINT8 Lo = (UINT8)(B & 15);

    if ((UINT8)SetRec[2 * I] != (UINT8)(Hi < 10 ? '0' + Hi : 'a' + Hi - 10) ||
        (UINT8)SetRec[2 * I + 1] != (UINT8)(Lo < 10 ? '0' + Lo : 'a' + Lo - 10))
      return FALSE;
  }
  if (SetRec[64] != 0)
    return FALSE;
  return TRUE;
}

/* SHA-256 (FIPS 180-4). */
STATIC CONST UINT32 K256[64] = {
  0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1,
  0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
  0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786,
  0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
  0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
  0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
  0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
  0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
  0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a,
  0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
  0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};

#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

STATIC VOID
Sha256Block (UINT32 H[8], CONST UINT8 *P)
{
  UINT32 W[64];
  UINT32 A, B, C, D, E, F, G, Hh;
  UINT32 I;

  for (I = 0; I < 16; I++) {
    W[I] = ((UINT32)P[4 * I] << 24) | ((UINT32)P[4 * I + 1] << 16) |
           ((UINT32)P[4 * I + 2] << 8) | (UINT32)P[4 * I + 3];
  }
  for (I = 16; I < 64; I++) {
    UINT32 S0 = ROR (W[I - 15], 7) ^ ROR (W[I - 15], 18) ^ (W[I - 15] >> 3);
    UINT32 S1 = ROR (W[I - 2], 17) ^ ROR (W[I - 2], 19) ^ (W[I - 2] >> 10);
    W[I] = W[I - 16] + S0 + W[I - 7] + S1;
  }
  A = H[0]; B = H[1]; C = H[2]; D = H[3];
  E = H[4]; F = H[5]; G = H[6]; Hh = H[7];
  for (I = 0; I < 64; I++) {
    UINT32 S1 = ROR (E, 6) ^ ROR (E, 11) ^ ROR (E, 25);
    UINT32 Ch = (E & F) ^ (~E & G);
    UINT32 T1 = Hh + S1 + Ch + K256[I] + W[I];
    UINT32 S0 = ROR (A, 2) ^ ROR (A, 13) ^ ROR (A, 22);
    UINT32 Mj = (A & B) ^ (A & C) ^ (B & C);
    UINT32 T2 = S0 + Mj;
    Hh = G; G = F; F = E; E = D + T1;
    D = C; C = B; B = A; A = T1 + T2;
  }
  H[0] += A; H[1] += B; H[2] += C; H[3] += D;
  H[4] += E; H[5] += F; H[6] += G; H[7] += Hh;
}

VOID
BlocklistSha256 (CONST UINT8 *Data, UINT64 Len, UINT8 Out[32])
{
  UINT32 H[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  UINT8 Tail[128];
  UINT64 Full = Len & ~(UINT64)63;
  UINT64 Rest = Len - Full;
  UINT64 Bits = Len << 3;
  UINT64 Off;
  UINTN TailLen;
  UINTN I;

  for (Off = 0; Off < Full; Off += 64)
    Sha256Block (H, Data + Off);
  for (I = 0; I < Rest; I++)
    Tail[I] = Data[Full + I];
  Tail[Rest] = 0x80;
  TailLen = Rest < 56 ? 64 : 128;
  for (I = (UINTN)Rest + 1; I < TailLen - 8; I++)
    Tail[I] = 0;
  for (I = 0; I < 8; I++)
    Tail[TailLen - 1 - I] = (UINT8)(Bits >> (8 * I));
  for (I = 0; I < TailLen; I += 64)
    Sha256Block (H, Tail + I);
  for (I = 0; I < 8; I++) {
    Out[4 * I] = (UINT8)(H[I] >> 24);
    Out[4 * I + 1] = (UINT8)(H[I] >> 16);
    Out[4 * I + 2] = (UINT8)(H[I] >> 8);
    Out[4 * I + 3] = (UINT8)H[I];
  }
}
