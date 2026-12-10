/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Host test of HandbackParse.c: the loader image header and the answer, the
 * cases of GlassineOS/boot docs/handback.md ("What the parent does with it").
 * Run by glassine/test-handback.
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <wchar.h>
#include "HostTypes.h"
#include "Handback.h"

static UINT32 Crc32 (CONST UINT8 *P, UINTN N)
{
  UINT32 C = 0xFFFFFFFFu;
  for (UINTN I = 0; I < N; I++) {
    C ^= P[I];
    for (int K = 0; K < 8; K++)
      C = (C >> 1) ^ (0xEDB88320u & (0u - (C & 1)));
  }
  return ~C;
}

static int Fails;
#define CHECK(c, ...) do { if (!(c)) { Fails++; printf ("FAIL %d: ", __LINE__); printf (__VA_ARGS__); printf ("\n"); } } while (0)

/* The exit data: the UCS-2 prefix, then Text. */
static UINTN Data (UINT8 *Out, CONST char *Text)
{
  CONST char *P = "GLASSINE-HANDBACK";
  UINTN N = 0;
  for (; *P; P++) { Out[N++] = (UINT8)*P; Out[N++] = 0; }
  Out[N++] = 0; Out[N++] = 0;
  memcpy (Out + N, Text, strlen (Text));
  return N + strlen (Text);
}

/* Text with its crc32 line. */
static char *WithCrc (CONST char *Body)
{
  static char B[8192];
  snprintf (B, sizeof B, "%scrc32=%08x\n", Body, Crc32 ((CONST UINT8 *)Body, strlen (Body)));
  return B;
}

static char Rec[65];
static HB_BOOT Parse (CONST char *Text, char Id[17])
{
  static UINT8 D[16384];
  UINTN N = Data (D, Text);
  return HandbackParse (D, N, Crc32, Id, Rec);
}

/* A region table as the installer writes it; Regions: Count of {name, offset, size}. */
static void Table (UINT8 *T, UINT64 Part, CONST void *Regions, UINT32 Count)
{
  CONST struct { CONST char *Name; UINT64 Off, Size; } *R = Regions;
  memset (T, 0, 4096);
  memcpy (T, "GLREGION", 8);
  T[8] = 1;
  for (int I = 0; I < 4; I++) T[12 + I] = (UINT8)(Count >> (8 * I));
  for (int I = 0; I < 8; I++) T[16 + I] = (UINT8)(Part >> (8 * I));
  for (UINT32 N = 0; N < Count; N++) {
    UINT8 *E = T + 64 + 64 * N;
    memcpy (E, R[N].Name, strlen (R[N].Name));
    for (int I = 0; I < 8; I++) E[32 + I] = (UINT8)(R[N].Off >> (8 * I));
    for (int I = 0; I < 8; I++) E[40 + I] = (UINT8)(R[N].Size >> (8 * I));
    UINT32 C = Crc32 (E, 52);
    for (int I = 0; I < 4; I++) E[52 + I] = (UINT8)(C >> (8 * I));
  }
  UINT32 C = Crc32 (T, 4092);
  for (int I = 0; I < 4; I++) T[4092 + I] = (UINT8)(C >> (8 * I));
}

int main (void)
{
  char Id[17];
  UINT8 D[16384];
  UINTN N;

  CHECK (Crc32 ((CONST UINT8 *)"123456789", 9) == 0xcbf43926u, "crc32 is not zlib's");

  /* The bytes GlassineOS/loader core/src/answer.rs checks too (tests::SHARED):
   * what its Answer::text writes for a limit, for a requested set and for the
   * Android pick. */
  {
    static CONST char *Shared[] = {
      "format=1\nboot=recovery\nwhy=limit\ncrc32=a84aa7ed\n",
      "format=1\nboot=set:0123456789abcdef\nset_rec=\nwhy=request\ncrc32=1fee18ad\n",
      "format=1\nboot=other:android\nwhy=choice\ncrc32=62dcfe05\n",
    };
    CHECK (Parse (Shared[0], Id) == HB_RECOVERY, "shared 0");
    CHECK (Parse (Shared[1], Id) == HB_SET && strcmp (Id, "0123456789abcdef") == 0, "shared 1");
    CHECK (Parse (Shared[2], Id) == HB_ANDROID, "shared 2");
  }
  /* A key other than boot= twice: the contract lets a parent not check keys it
   * doesn't use; this one doesn't. */
  CHECK (Parse (WithCrc ("format=1\nwhy=a\nwhy=b\nboot=recovery\n"), Id) == HB_RECOVERY, "why twice");

  /* Answers the loader writes (core/src/answer.rs, Answer::text). */
  CHECK (Parse (WithCrc ("format=1\nboot=baseline\nwhy=default\n"), Id) == HB_BASELINE, "baseline");
  CHECK (Parse (WithCrc ("format=1\nboot=recovery\nwhy=limit\n"), Id) == HB_RECOVERY, "recovery");
  CHECK (Parse (WithCrc ("format=1\nboot=set:0123456789abcdef\nset_rec=\nwhy=request\n"), Id) == HB_SET &&
         strcmp (Id, "0123456789abcdef") == 0, "set");
  /* set_rec: empty, or 64 lower-case hex digits, once. */
  {
    static CONST char H64[] = "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff";
    char B[512];
    snprintf (B, sizeof B, "format=1\nboot=set:0123456789abcdef\nset_rec=%s\nwhy=request\n", H64);
    CHECK (Parse (WithCrc (B), Id) == HB_SET && strcmp (Rec, H64) == 0, "set_rec");
    CHECK (Parse (WithCrc ("format=1\nboot=set:0123456789abcdef\nwhy=request\n"), Id) == HB_SET && Rec[0] == 0,
           "no set_rec key");
    snprintf (B, sizeof B, "format=1\nboot=set:0123456789abcdef\nset_rec=%s\nset_rec=%s\n", H64, H64);
    CHECK (Parse (WithCrc (B), Id) == HB_FLOOR, "set_rec twice");
    snprintf (B, sizeof B, "format=1\nboot=set:0123456789abcdef\nset_rec=%.63s\n", H64);
    CHECK (Parse (WithCrc (B), Id) == HB_FLOOR, "set_rec 63 digits");
    snprintf (B, sizeof B, "format=1\nboot=set:0123456789abcdef\nset_rec=%.63sG\n", H64);
    CHECK (Parse (WithCrc (B), Id) == HB_FLOOR, "set_rec not hex");
    snprintf (B, sizeof B, "format=1\nboot=recovery\nset_rec=zz\n");
    CHECK (Parse (WithCrc (B), Id) == HB_RECOVERY, "set_rec is only read for set:");
    CHECK (Parse (WithCrc ("format=1\nboot=set:0123456789abcdeF\n"), Id) == HB_FLOOR, "upper-case id");
    CHECK (Parse (WithCrc ("format=1\nboot=set:0123456789abcde\n"), Id) == HB_FLOOR, "short id");
  }
  CHECK (Parse (WithCrc ("format=1\nfuture=1\nboot=recovery\ncmdline_add=glassine.deploy.once=x\n"), Id) == HB_RECOVERY,
         "unknown keys are ignored");

  /* Everything else is the floor. */
  CHECK (HandbackParse (NULL, 0, Crc32, Id, Rec) == HB_FLOOR, "no data");
  N = Data (D, WithCrc ("format=1\nboot=recovery\n"));
  CHECK (HandbackParse (D, 20, Crc32, Id, Rec) == HB_FLOOR, "short");
  CHECK (HandbackParse (D, 35, Crc32, Id, Rec) == HB_FLOOR, "prefix only, cut");
  D[0] = 'X';
  CHECK (HandbackParse (D, N, Crc32, Id, Rec) == HB_FLOOR, "prefix");
  N = Data (D, WithCrc ("format=1\nboot=recovery\n"));
  D[2 * 17] = 1;
  CHECK (HandbackParse (D, N, Crc32, Id, Rec) == HB_FLOOR, "prefix zero");
  N = Data (D, WithCrc ("format=1\nboot=recovery\n"));
  D[36 + 14] ^= 1;
  CHECK (HandbackParse (D, N, Crc32, Id, Rec) == HB_FLOOR, "a flipped byte");
  {
    static UINT8 Big[36 + 4097 + 64];
    UINTN M = Data (Big, WithCrc ("format=1\nboot=recovery\n"));
    memset (Big + M, '\n', sizeof Big - M);
    CHECK (HandbackParse (Big, 36 + 4097, Crc32, Id, Rec) == HB_FLOOR, "too long");
  }
  CHECK (Parse ("format=1\nboot=recovery\n", Id) == HB_FLOOR, "no crc line");
  CHECK (Parse ("format=1\nboot=recovery\ncrc32=00000000\n", Id) == HB_FLOOR, "wrong crc");
  {
    char B[256];
    snprintf (B, sizeof B, "format=1\nboot=recovery\ncrc32=%08X\n", Crc32 ((CONST UINT8 *)"format=1\nboot=recovery\n", 23));
    CHECK (Parse (B, Id) == HB_FLOOR || strspn (B + 30, "0123456789") == 8, "upper-case crc");
  }
  CHECK (Parse (WithCrc ("format=2\nboot=recovery\n"), Id) == HB_FLOOR, "format 2");
  CHECK (Parse (WithCrc ("boot=recovery\nformat=1\n"), Id) == HB_FLOOR, "format not first");
  CHECK (Parse (WithCrc ("format=1\nboot=recovery\nboot=recovery\n"), Id) == HB_FLOOR, "boot twice");
  CHECK (Parse (WithCrc ("format=1\nwhy=x\n"), Id) == HB_FLOOR, "no boot");
  CHECK (Parse (WithCrc ("format=1\n"), Id) == HB_FLOOR, "only format");
  {
    CONST char *Bad[] = {"reboot", "set:", "set:0123", "set:0123456789ABCDEF", "set:0123456789abcdefg",
                         "set:0123456789abcde", "Baseline", "", "recovery ", "baseline\t",
                         /* other: names only what HB_LOAD_OPTIONS announces */
                         "other:", "other", "android", "other:Android", "other:android ", "other:androidx",
                         "other:windows", "other:android,other:android"};
    for (UINTN I = 0; I < sizeof Bad / sizeof *Bad; I++) {
      char B[128];
      snprintf (B, sizeof B, "format=1\nboot=%s\n", Bad[I]);
      CHECK (Parse (WithCrc (B), Id) == HB_FLOOR, "boot=%s", Bad[I]);
    }
  }
  CHECK (Parse (WithCrc ("format=1\nboot=recovery\r\n"), Id) == HB_FLOOR, "carriage return");
  N = Data (D, WithCrc ("format=1\nboot=recovery\n"));
  D[N++] = 0;
  CHECK (HandbackParse (D, N, Crc32, Id, Rec) == HB_FLOOR, "a zero after the answer");
  N = Data (D, WithCrc ("format=1\nboot=recovery\n"));
  CHECK (HandbackParse (D, N - 1, Crc32, Id, Rec) == HB_FLOOR, "no final newline");
  /* Every cut of a good answer is the floor. */
  N = Data (D, WithCrc ("format=1\nboot=recovery\nwhy=limit\n"));
  for (UINTN Cut = 0; Cut < N; Cut++)
    CHECK (HandbackParse (D, Cut, Crc32, Id, Rec) == HB_FLOOR, "cut at %zu", Cut);
  /* Random bytes never ask for the recovery. */
  srand (1);
  for (int R = 0; R < 200000; R++) {
    UINTN M = 36 + (UINTN)(rand () % 200);
    Data (D, "");
    for (UINTN I = 36; I < M; I++)
      D[I] = (UINT8)(rand () % 3 == 0 ? '\n' : rand ());
    CHECK (HandbackParse (D, M, Crc32, Id, Rec) == HB_FLOOR, "random %d", R);
  }

  /* The loader image header (core/src/raw.rs, loader_header). */
  {
    UINT8 H[4096] = {0};
    UINT64 Size;
    UINT32 Crc;
    UINT64 Part = 3ull << 20; /* the loader region's size */
    UINT32 Img = 0x12345678u;
    memcpy (H, "GLLOADER", 8);
    H[8] = 1;
    UINT64 S = 365568;
    for (int I = 0; I < 8; I++) H[16 + I] = (UINT8)(S >> (8 * I));
    for (int I = 0; I < 4; I++) H[24 + I] = (UINT8)(Img >> (8 * I));
    UINT32 Hc = Crc32 (H, 28);
    for (int I = 0; I < 4; I++) H[28 + I] = (UINT8)(Hc >> (8 * I));
    CHECK (HandbackCheckHeader (H, Part, Crc32, &Size, &Crc) && Size == S && Crc == Img, "good header");
    for (int I = 0; I < 32; I++) {
      UINT8 B[4096];
      memcpy (B, H, sizeof B);
      B[I] ^= 0x10;
      CHECK (!HandbackCheckHeader (B, Part, Crc32, &Size, &Crc), "header byte %d", I);
    }
    CHECK (!HandbackCheckHeader (H, 4096 + S - 1, Crc32, &Size, &Crc), "past the region");
    CHECK (!HandbackCheckHeader (H, 1000, Crc32, &Size, &Crc), "a region smaller than the header");
    UINT8 Z[4096] = {0};
    CHECK (!HandbackCheckHeader (Z, Part, Crc32, &Size, &Crc), "zeros");
    /* Too large, with a good CRC. */
    S = (3ull << 20) - 4096 + 1;
    for (int I = 0; I < 8; I++) H[16 + I] = (UINT8)(S >> (8 * I));
    Hc = Crc32 (H, 28);
    for (int I = 0; I < 4; I++) H[28 + I] = (UINT8)(Hc >> (8 * I));
    CHECK (!HandbackCheckHeader (H, 64ull << 20, Crc32, &Size, &Crc), "too large");
  }

  /* The region table (docs/boot-partition.md, "The region table"). */
  {
    static UINT8 T[4096], B[4096];
    UINT64 Off, Sz, Part = 16ull << 20;
    struct { CONST char *Name; UINT64 Off, Size; } L[] = {
      {"record", 64 << 10, 32 << 10}, {"probe", 128 << 10, 64 << 10}, {"loader", 1 << 20, 3 << 20},
      {"splash-default", 4 << 20, 3 << 20}, {"splash", 7 << 20, 3 << 20}, {"override", 10 << 20, 3 << 20},
    };
    Table (T, Part, (CONST void *)L, 6);
    /* The table GlassineOS/loader core/src/raw/tests.rs checks too
     * (SHARED_TABLE_CRC): the CRC of the 16 MiB layout's 4096 bytes. */
    CHECK (Crc32 (T, 4096) == 0x2144df1cu, "shared table: crc %08x", Crc32 (T, 4096));
    CHECK (HandbackFindLoader (T, Part, Crc32, &Off, &Sz) && Off == (1 << 20) && Sz == (3 << 20), "the loader region");
    CHECK (!HandbackFindLoader (T, Part - 4096, Crc32, &Off, &Sz), "another partition's size");
    for (int I = 0; I < 4096; I++) {
      memcpy (B, T, 4096);
      B[I] ^= 0x01;
      CHECK (!HandbackFindLoader (B, Part, Crc32, &Off, &Sz), "table byte %d", I);
    }
    struct { CONST char *Name; UINT64 Off, Size; } Bad[][2] = {
      {{"loader", 1 << 20, 3 << 20}, {"record", (2 << 20), 4096}},   /* overlap */
      {{"loader", 1 << 20, 3 << 20}, {"loader", 8 << 20, 4096}},     /* twice */
      {{"Loader", 1 << 20, 3 << 20}, {"record", 64 << 10, 4096}},    /* capital */
      {{"loader", (1 << 20) + 512, 3 << 20}, {"record", 64 << 10, 4096}},
      {{"loader", 1 << 20, (3 << 20) + 512}, {"record", 64 << 10, 4096}},
      {{"loader", 1 << 20, 0}, {"record", 64 << 10, 4096}},
      {{"loader", 0, 3 << 20}, {"record", 8 << 20, 4096}},           /* over the primary */
      {{"loader", (16 << 20) - (1 << 20), 1 << 20}, {"record", 64 << 10, 4096}}, /* into the backup */
    };
    for (UINTN I = 0; I < sizeof Bad / sizeof *Bad; I++) {
      Table (T, Part, (CONST void *)Bad[I], 2);
      CHECK (!HandbackFindLoader (T, Part, Crc32, &Off, &Sz), "bad table %zu", I);
    }
    struct { CONST char *Name; UINT64 Off, Size; } NoLoader[] = {{"record", 64 << 10, 32 << 10}};
    Table (T, Part, (CONST void *)NoLoader, 1);
    CHECK (!HandbackFindLoader (T, Part, Crc32, &Off, &Sz), "no loader region");
  }

  /* The slot decision (HandbackOnce): the loader on every start, whichever
   * slot the GPT names active ('a', 'b', 0 = none). GlassineOS is _b, Android
   * once is _a; HB_ONCE_NONE = FindBootableSlot on the GPT's slot, the boot
   * of a start without the loader. */
  {
    static CONST struct { HB_BOOT Answer; CHAR8 Active; HB_ONCE Once; CONST char *Why; } T[] = {
      /* slot _b active: exactly v3.5 (the loader then ran on _b only) */
      {HB_FLOOR,    'b', HB_ONCE_NONE, "b: no answer = boot_b via the GPT"},
      {HB_BASELINE, 'b', HB_ONCE_NONE, "b: baseline = boot_b via the GPT"},
      {HB_SET,      'b', HB_ONCE_NONE, "b: set = boot_b's slot via the GPT"},
      {HB_RECOVERY, 'b', HB_ONCE_NONE, "b: recovery"},
      {HB_ANDROID,  'b', HB_ONCE_A,    "b: Android once"},
      /* slot _a active (a stray permanent switch): the loader decides */
      {HB_FLOOR,    'a', HB_ONCE_NONE, "a: no answer = boot_a via the GPT, as before the loader"},
      {HB_BASELINE, 'a', HB_ONCE_B,    "a: baseline = GlassineOS once, no write"},
      {HB_SET,      'a', HB_ONCE_B,    "a: set = GlassineOS's slot once, no write"},
      {HB_RECOVERY, 'a', HB_ONCE_NONE, "a: recovery"},
      {HB_ANDROID,  'a', HB_ONCE_A,    "a: Android once, no FindBootableSlot"},
      /* no active slot (the GPT names none): no answer = as before (no
       * bootable slot: fastboot); GlassineOS boots */
      {HB_FLOOR,    0,   HB_ONCE_NONE, "none: no answer"},
      {HB_BASELINE, 0,   HB_ONCE_B,    "none: baseline"},
      {HB_SET,      0,   HB_ONCE_B,    "none: set"},
      {HB_RECOVERY, 0,   HB_ONCE_NONE, "none: recovery"},
      {HB_ANDROID,  0,   HB_ONCE_A,    "none: Android once"},
      /* anything else the caller might pass is not slot _b */
      {HB_BASELINE, 'c', HB_ONCE_B,    "garbage active letter"},
      {(HB_BOOT)99, 'a', HB_ONCE_NONE, "unknown answer"},
    };
    for (UINTN I = 0; I < sizeof T / sizeof *T; I++)
      CHECK (HandbackOnce (T[I].Answer, T[I].Active) == T[I].Once, "once: %s", T[I].Why);
    /* Only a whole, checked baseline is HB_BASELINE (it now differs from the
     * floor when _a is active): every damaged copy of it is the floor. */
    N = Data (D, WithCrc ("format=1\nboot=baseline\nwhy=default\n"));
    CHECK (HandbackParse (D, N, Crc32, Id, Rec) == HB_BASELINE, "baseline whole");
    for (UINTN Cut = 0; Cut < N; Cut++)
      CHECK (HandbackParse (D, Cut, Crc32, Id, Rec) == HB_FLOOR, "baseline cut at %zu", Cut);
    for (UINTN I = 36; I < N; I++) {
      for (int Bit = 0; Bit < 8; Bit++) {
        D[I] ^= (UINT8)(1u << Bit);
        HB_BOOT A = HandbackParse (D, N, Crc32, Id, Rec);
        CHECK (A == HB_FLOOR, "baseline byte %zu bit %d: %d", I, Bit, (int)A);
        D[I] ^= (UINT8)(1u << Bit);
      }
    }
  }

  /* The load options end with the active-slot word, its value last (Handback.c
   * patches that character). */
  {
    static CONST char Want[] =
      "glassine.handback=1 glassine.answers=recovery,set,other:android glassine.active_slot=-";
    /* L"" is wchar_t here (UCS-2 in the firmware, -fshort-wchar): compare
     * characters, not bytes. */
    static CONST wchar_t Opts[] = HB_LOAD_OPTIONS HB_ACTIVE_WORD;
    UINTN L = sizeof Opts / sizeof *Opts;
    int Same = L == sizeof Want;
    for (UINTN I = 0; Same && I < L; I++)
      Same = Opts[I] == (wchar_t)(unsigned char)Want[I];
    CHECK (Same, "load options");
    CHECK (L >= 2 && Opts[L - 2] == '-' && Opts[L - 3] == '=', "active slot is the last character");
  }

  printf ("%s: %d failures\n", Fails ? "FAIL" : "ok", Fails);
  return Fails != 0;
}
