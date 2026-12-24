/*
 * jpeg6a_glue.c -- the two symbols the game's modified jdapimin.c (src/third_party/jpeg6a/jdapimin.c) refers to.
 *
 * jpeg_CreateDecompress (exe 0x4b8f20) runs a one-time hook: `if (flag == 2) flag = detect();` with the flag at exe
 * 0x5af40c (initial value 2) and detect = 0x4254b0, which returns 0. Nothing else reads the flag.
 * PORT: kept as data so that the matched jdapimin.c compiles unchanged.
 */
#include "jinclude.h"
#include "jpeglib.h"

unsigned char jpeg_ms_flag = 2;   /* exe 0x5af40c */

boolean jpeg_ms_detect(void)      /* exe 0x4254b0: xor eax, eax; ret */
{
  return 0;
}
