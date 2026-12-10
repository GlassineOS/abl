/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Host test of BlocklistParse.c: the record (GlassineOS/boot docs/blocklist.md,
 * format 1) and the SHA-256. Run by glassine/test-blocklist.
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "HostTypes.h"
#include "Blocklist.h"

static int Fails;
#define CHECK(c, ...) do { if (!(c)) { Fails++; printf ("FAIL %d: ", __LINE__); printf (__VA_ARGS__); printf ("\n"); } } while (0)

#define USER   (20ULL << 30)   /* userdata: 20 GiB */
#define BOOTP  (64ULL << 20)   /* the boot partition: 64 MiB */

static void Put32 (UINT8 *P, UINT32 V) { for (int I = 0; I < 4; I++) P[I] = (UINT8)(V >> (8 * I)); }
static void Put64 (UINT8 *P, UINT64 V) { for (int I = 0; I < 8; I++) P[I] = (UINT8)(V >> (8 * I)); }

/* A good record: two extents of 3 and 5 blocks (32 KiB). */
static void Good (UINT8 *R)
{
  memset (R, 0, BL_RECORD_SIZE);
  memcpy (R, "GLBLKLST", 8);
  Put32 (R + 8, 1);
  Put32 (R + 12, 2);
  memcpy (R + 16, "0123456789abcdef", 16);
  memcpy (R + 32, "userdata", 8);
  Put64 (R + 64, 8 * 4096);
  for (int I = 0; I < 32; I++) R[72 + I] = (UINT8)(I + 1);
  Put64 (R + 128, 1000); Put64 (R + 136, 3);
  Put64 (R + 144, 9000); Put64 (R + 152, 5);
}

static int Parse (UINT8 *R, BL_RECORD *Out) { return BlocklistParseRecord (R, USER, BOOTP, Out); }

static void Hex (const UINT8 *D, char *O) { for (int I = 0; I < 32; I++) sprintf (O + 2 * I, "%02x", D[I]); }

int main (void)
{
  static UINT8 R[BL_RECORD_SIZE], B[BL_RECORD_SIZE];
  static BL_RECORD Rec;
  UINT8 D[32];
  char H[65];

  /* SHA-256: FIPS 180-4 vectors, every length around the padding edges. */
  BlocklistSha256 ((const UINT8 *)"", 0, D); Hex (D, H);
  CHECK (!strcmp (H, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"), "sha empty %s", H);
  BlocklistSha256 ((const UINT8 *)"abc", 3, D); Hex (D, H);
  CHECK (!strcmp (H, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"), "sha abc %s", H);
  BlocklistSha256 ((const UINT8 *)"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56, D); Hex (D, H);
  CHECK (!strcmp (H, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"), "sha 56 %s", H);
  {
    static UINT8 Mil[1000000];
    memset (Mil, 'a', sizeof Mil);
    BlocklistSha256 (Mil, sizeof Mil, D); Hex (D, H);
    CHECK (!strcmp (H, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"), "sha million a %s", H);
  }
  {
    /* The padding edges, with sha256 of the bytes (i * 7 + 3) & 255 from Python's hashlib. */
    static const struct { int N; const char *H; } V[] = {
      {1, "084fed08b978af4d7d196a7446a86b58009e636b611db16211b65a9aadff29c5"},
      {54, "160bbf14b458c877b7049e7cb5771dd653930f97d20bdd8ee795c16062906233"},
      {55, "e7313d333c272e639f790978283f9eb392e843d0f29b7016828bb1daa4aac70b"},
      {56, "4324d65f3c103567f5589c710bc08f8523f929a9272e3af36fc968e52abc6c27"},
      {57, "35df609437dcfea3279283ab79fd554e2bf78f8f7ae2de532d8ee300b09e8f73"},
      {63, "81c80242132f230c3bd41b3e63bbcff16107339549214a99614ff26664625055"},
      {64, "39e3d7b6b5d075d37d053ad89b24b41bef4f3c29760c84447cab3f3be1882241"},
      {65, "aacca6ff74fdbb296d165a45cecfa04e5127bc008770fbbdd48006f2d2fae95e"},
      {119, "9ce7368e4daf32341631b492e80359dc9f594b48453cd0dd5bf0b19279cc177e"},
      {120, "7836b787757e95e58b3ca5aec90b1b004e8deba1e50e9675af9cabf1a13a04b5"},
      {121, "1189a98a00c71bc1848ea8bdc9700b442bee0be7c3f45172303f1ab0b6f1617e"},
      {127, "a8d23e75d936f303d248888d9b165ee543f4cbafcad3c9dd2a79bd84faa11d07"},
      {128, "d2742f1f4ac6bb7ca2b239ee18402ba8b3f9f8e652d2a72973c2b9ba11c08cf6"},
      {129, "307f8fc2c1622b92762e818d39a185d4d667ad49a4b07ceae1f4afa008a93ec4"},
      {1000, "1e9bc38cbf860b9ec31918b065f9b52476c549a782e0e7990bed8ce3868d2371"},
      {4096, "7486da8f1e13943fae21a0b043f1e99640d7d8ebafb25266478b5cddae1272b5"}
    };
    static UINT8 P[4096];
    for (int I = 0; I < 4096; I++) P[I] = (UINT8)(I * 7 + 3);
    for (unsigned I = 0; I < sizeof V / sizeof *V; I++) {
      BlocklistSha256 (P, (UINT64)V[I].N, D); Hex (D, H);
      CHECK (!strcmp (H, V[I].H), "sha %d bytes: %s", V[I].N, H);
    }
  }

  /* The good record. */
  Good (R);
  CHECK (Parse (R, &Rec), "good record");
  CHECK (Rec.ExtentCount == 2 && Rec.Extent[0].First == 1000 && Rec.Extent[0].Count == 3 &&
         Rec.Extent[1].First == 9000 && Rec.Extent[1].Count == 5 && Rec.ImageSize == 32768 &&
         !strcmp (Rec.Id, "0123456789abcdef") && Rec.Sha256[0] == 1 && Rec.Sha256[31] == 32, "fields");
  {
    /* The record's sha bytes are 01 02 .. 20 (hex). */
    const char *Ok = "0102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20";
    char Bad[65];
    CHECK (BlocklistRecordMatches (&Rec, "0123456789abcdef", Ok), "id and set_rec match");
    CHECK (!BlocklistRecordMatches (&Rec, "0123456789abcdee", Ok), "other id");
    CHECK (!BlocklistRecordMatches (&Rec, "0123456789abcdef", ""), "empty set_rec");
    CHECK (!BlocklistRecordMatches (&Rec, "0123456789abcdef", NULL), "NULL set_rec");
    for (int I = 0; I < 64; I++) {
      strcpy (Bad, Ok); Bad[I] = Bad[I] == '0' ? '1' : '0';
      CHECK (!BlocklistRecordMatches (&Rec, "0123456789abcdef", Bad), "set_rec digit %d differs", I);
    }
    strcpy (Bad, "0A0203040506070809"); strcat (Bad, Ok + 18);
    CHECK (!BlocklistRecordMatches (&Rec, "0123456789abcdef", Bad), "upper-case set_rec");
    strcpy (Bad, Ok); Bad[0] = 'A'; Bad[1] = '1';
    CHECK (!BlocklistRecordMatches (&Rec, "0123456789abcdef", Bad), "upper-case digit");
    strcpy (Bad, "0102030405060708090A0B0C0D0E0F101112131415161718191A1B1C1D1E1F20");
    CHECK (!BlocklistRecordMatches (&Rec, "0123456789abcdef", Bad), "all upper-case");
    CHECK (!BlocklistRecordMatches (&Rec, "0123456789abcdef", "0102"), "short set_rec");
  }

  /* Every byte of the checked area: a flip either keeps the record valid
   * (the id digits, the sha, extent numbers still inside) or is rejected;
   * never a crash (ASan/UBSan run this). The fixed fields must reject. */
  for (int I = 0; I < 16; I++) { Good (R); R[I] ^= 1; CHECK (!Parse (R, &Rec), "magic/format/count byte %d", I); }
  for (int I = 32; I < 64; I++) { Good (R); R[I] ^= 1; CHECK (!Parse (R, &Rec), "name byte %d", I); }
  for (int I = 104; I < 128; I++) { Good (R); R[I] = 1; CHECK (!Parse (R, &Rec), "reserved byte %d", I); }
  Good (R); R[16] = 'G'; CHECK (!Parse (R, &Rec), "id not hex");
  Good (R); R[16] = 'A'; CHECK (!Parse (R, &Rec), "id upper case");
  Good (R); memcpy (R + 32, "userdatb", 8); CHECK (!Parse (R, &Rec), "other partition");
  Good (R); R[36] = 0; CHECK (!Parse (R, &Rec), "name cut");
  memset (R, 0, sizeof R); CHECK (!Parse (R, &Rec), "all zero = no record");

  /* Counts. */
  Good (R); Put32 (R + 12, 0); CHECK (!Parse (R, &Rec), "no extents");
  Good (R); Put32 (R + 12, 249); CHECK (!Parse (R, &Rec), "249 extents");
  Good (R); Put32 (R + 12, 1); CHECK (!Parse (R, &Rec), "count lower than the extents sum");
  Good (R); Put32 (R + 12, 3); CHECK (!Parse (R, &Rec), "a zero extent counted");
  {
    /* 248 extents of one block each: the most. */
    memset (R, 0, sizeof R); Good (R);
    Put32 (R + 12, 248); Put64 (R + 64, 248 * 4096);
    for (int I = 0; I < 248; I++) { Put64 (R + 128 + 16 * I, 100 + 2 * I); Put64 (R + 136 + 16 * I, 1); }
    CHECK (Parse (R, &Rec) && Rec.ExtentCount == 248, "248 extents");
    Put64 (R + 64, 247 * 4096); CHECK (!Parse (R, &Rec), "248 extents, size one block short");
  }

  /* Sizes. */
  Good (R); Put64 (R + 64, 0); CHECK (!Parse (R, &Rec), "size 0");
  Good (R); Put64 (R + 64, 8 * 4096 + 1); CHECK (!Parse (R, &Rec), "size not a block multiple");
  Good (R); Put64 (R + 64, 9 * 4096); CHECK (!Parse (R, &Rec), "size over the extents");
  Good (R); Put64 (R + 64, 7 * 4096); CHECK (!Parse (R, &Rec), "size under the extents");
  Good (R); Put64 (R + 64, ~0ULL & ~4095ULL); CHECK (!Parse (R, &Rec), "huge size");
  {
    /* The size limit: boot partition minus 64 KiB (and BL_IMAGE_ABS_MAX). */
    UINT64 Max = BOOTP - BL_RECORD_BACK, Blocks = Max / 4096;
    Good (R); Put32 (R + 12, 1); Put64 (R + 64, Max); Put64 (R + 128, 0); Put64 (R + 136, Blocks);
    CHECK (Parse (R, &Rec), "the largest image");
    Put64 (R + 64, Max + 4096); Put64 (R + 136, Blocks + 1);
    CHECK (!Parse (R, &Rec), "one block over the limit");
    CHECK (!BlocklistParseRecord (R, USER, BL_RECORD_BACK, &Rec), "boot partition = the back gap");
    CHECK (!BlocklistParseRecord (R, USER, 0, &Rec), "boot partition 0");
  }

  /* Extents against the partition (UserBytes = USER). */
  {
    UINT64 Blocks = USER / 4096;
    Good (R); Put32 (R + 12, 1); Put64 (R + 64, 4096); Put64 (R + 136, 1);
    Put64 (R + 128, Blocks - 1); CHECK (Parse (R, &Rec), "last block");
    Put64 (R + 128, Blocks); CHECK (!Parse (R, &Rec), "first block past the end");
    Put64 (R + 128, ~0ULL); CHECK (!Parse (R, &Rec), "first block 2^64-1");
    Put64 (R + 128, ~0ULL - 5); Put64 (R + 136, 1); CHECK (!Parse (R, &Rec), "first near 2^64");
    Good (R); Put64 (R + 136, ~0ULL); CHECK (!Parse (R, &Rec), "count 2^64-1");
    Good (R); Put64 (R + 128, Blocks - 2); Put64 (R + 136, 3); Put64 (R + 152, 5); CHECK (!Parse (R, &Rec), "runs past the end");
    Good (R); Put64 (R + 136, 0); Put64 (R + 152, 8); CHECK (!Parse (R, &Rec), "zero-length extent");
    /* A wrap: counts that add to ImageSize/4096 modulo 2^64. */
    Good (R); Put64 (R + 136, 0x8000000000000003ULL); Put64 (R + 152, 0x8000000000000005ULL);
    CHECK (!Parse (R, &Rec), "counts that wrap to the size");
    CHECK (!BlocklistParseRecord (R, 4096, BOOTP, &Rec), "tiny userdata");
    CHECK (!BlocklistParseRecord (NULL, USER, BOOTP, &Rec), "NULL");
  }
  (void)B;

  printf ("%s: %d failures\n", Fails ? "FAIL" : "ok", Fails);
  return Fails != 0;
}
