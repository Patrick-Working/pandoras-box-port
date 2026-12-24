/*
 * jidctflt_x87.c -- PORT replacement for libjpeg 6a jidctflt.c (jpeg_idct_float, exe 0x4befe0, 1107 bytes).
 *
 * PORT: the game's copy of jpeg_idct_float was compiled by Visual C++ to x87 code. The x87 unit runs at 53-bit
 * precision (Windows' default control word 0x027F), keeps some temporaries in registers (double precision) and
 * stores others to float stack slots (single precision). Compiled for SSE or ARM, the stock C source rounds every
 * step to float instead and gives different pixels in rare cases. This file evaluates the same expressions in the
 * same order with the same rounding points as the exe's instruction stream: `double` = an x87 register (53-bit
 * rounding of each operation is exactly IEEE double), `(float)` = an fst/fstp dword. The instruction addresses of the
 * exe are given in the comments. Same algorithm and results as IJG's code otherwise (AA&N float IDCT).
 * Build with -ffp-contract=off (no fused multiply-add) so that every operation rounds on its own.
 */
#define JPEG_INTERNALS
#include "jinclude.h"
#include "jpeglib.h"
#include "jdct.h"

#ifdef DCT_FLOAT_SUPPORTED

#if DCTSIZE != 8
  Sorry, this code only copes with 8x8 DCTs.
#endif

/* the float constants of the exe (0x58a678..0x58a684); the literals of jidctflt.c rounded to float */
#define K_1_414 ((double) (float) 1.414213562)   /* 0x58a684 */
#define K_1_847 ((double) (float) 1.847759065)   /* 0x58a680 */
#define K_1_082 ((double) (float) 1.082392200)   /* 0x58a678 */
#define K_2_613 ((double) (float) 2.613125930)   /* 0x58a67c: the compiler made `-2.61 * z10 + z5` into `z5 - 2.61 * z10` */

/* fild (int) * fmul dword (float): exact in double */
#define DEQ(coef, q) ((double) (coef) * (double) (q))

GLOBAL(void)
jpeg_idct_float (j_decompress_ptr cinfo, jpeg_component_info * compptr,
		 JCOEFPTR coef_block,
		 JSAMPARRAY output_buf, JDIMENSION output_col)
{
  JCOEFPTR inptr = coef_block;
  FLOAT_MULT_TYPE * quantptr = (FLOAT_MULT_TYPE *) compptr->dct_table;
  JSAMPLE *range_limit = IDCT_range_limit(cinfo);
  float workspace[DCTSIZE2];
  float * wsptr = workspace;
  int ctr;

  /* Pass 1: columns from input into the work array (0x4bf01a..0x4bf249). */
  for (ctr = DCTSIZE; ctr > 0; ctr--) {
    if ((inptr[DCTSIZE*1] | inptr[DCTSIZE*2] | inptr[DCTSIZE*3] | inptr[DCTSIZE*4] |
	 inptr[DCTSIZE*5] | inptr[DCTSIZE*6] | inptr[DCTSIZE*7]) == 0) {
      float dcval = (float) DEQ(inptr[DCTSIZE*0], quantptr[DCTSIZE*0]);   /* 0x4bf04e..0x4bf071 */
      wsptr[DCTSIZE*0] = dcval;
      wsptr[DCTSIZE*1] = dcval;
      wsptr[DCTSIZE*2] = dcval;
      wsptr[DCTSIZE*3] = dcval;
      wsptr[DCTSIZE*4] = dcval;
      wsptr[DCTSIZE*5] = dcval;
      wsptr[DCTSIZE*6] = dcval;
      wsptr[DCTSIZE*7] = dcval;
    } else {
      /* even part */
      double a = DEQ(inptr[DCTSIZE*0], quantptr[DCTSIZE*0]);            /* tmp0 (register) */
      float b = (float) DEQ(inptr[DCTSIZE*2], quantptr[DCTSIZE*2]);     /* tmp1, 0x4bf0a5 */
      double c = DEQ(inptr[DCTSIZE*4], quantptr[DCTSIZE*4]);            /* tmp2 (register) */
      float d = (float) DEQ(inptr[DCTSIZE*6], quantptr[DCTSIZE*6]);     /* tmp3, 0x4bf0c9 */
      float tmp10 = (float) (c + a);                                     /* 0x4bf0d9 */
      double tmp11 = a - c;                                              /* register */
      double tmp13 = (double) d + (double) b;
      float tmp12 = (float) (((double) b - (double) d) * K_1_414 - tmp13);   /* 0x4bf0fd */
      float tmp0 = (float) (tmp13 + (double) tmp10);                     /* 0x4bf107 */
      float tmp3 = (float) ((double) tmp10 - tmp13);                     /* 0x4bf111 */
      float tmp1 = (float) ((double) tmp12 + tmp11);                     /* 0x4bf11d */
      double tmp2 = tmp11 - (double) tmp12;                              /* register */
      /* odd part */
      double e4 = DEQ(inptr[DCTSIZE*1], quantptr[DCTSIZE*1]);
      double e5 = DEQ(inptr[DCTSIZE*3], quantptr[DCTSIZE*3]);
      double e6 = DEQ(inptr[DCTSIZE*5], quantptr[DCTSIZE*5]);
      float e7 = (float) DEQ(inptr[DCTSIZE*7], quantptr[DCTSIZE*7]);    /* 0x4bf162 */
      float z13 = (float) (e6 + e5);                                     /* 0x4bf16a */
      float z10 = (float) (e6 - e5);                                     /* 0x4bf170 */
      float z11 = (float) ((double) e7 + e4);                            /* 0x4bf17c */
      double z12 = e4 - (double) e7;                                     /* register */
      float tmp7 = (float) ((double) z11 + (double) z13);                /* 0x4bf18c */
      double z5 = (z12 + (double) z10) * K_1_847;                        /* register */
      float tmp6 = (float) ((z5 - (double) z10 * K_2_613) - (double) tmp7);   /* 0x4bf1ac */
      float tmp5 = (float) ((((double) z11 - (double) z13) * K_1_414) - (double) tmp6);   /* 0x4bf1c2 */
      float tmp4 = (float) ((z12 * K_1_082 - z5) + (double) tmp5);      /* 0x4bf1d4 */

      wsptr[DCTSIZE*0] = (float) ((double) tmp7 + (double) tmp0);        /* 0x4bf1e2 */
      wsptr[DCTSIZE*7] = (float) ((double) tmp0 - (double) tmp7);
      wsptr[DCTSIZE*1] = (float) ((double) tmp6 + (double) tmp1);
      wsptr[DCTSIZE*6] = (float) ((double) tmp1 - (double) tmp6);
      wsptr[DCTSIZE*2] = (float) ((double) tmp5 + tmp2);
      wsptr[DCTSIZE*5] = (float) (tmp2 - (double) tmp5);
      wsptr[DCTSIZE*4] = (float) ((double) tmp4 + (double) tmp3);
      wsptr[DCTSIZE*3] = (float) ((double) tmp3 - (double) tmp4);
    }
    inptr++;
    quantptr++;
    wsptr++;
  }

  /* Pass 2: rows from the work array to the output (0x4bf262..0x4bf422). Truncation to int as _ftol does. */
  wsptr = workspace;
  for (ctr = 0; ctr < DCTSIZE; ctr++) {
    JSAMPROW outptr = output_buf[ctr] + output_col;
    double t10 = (double) wsptr[4] + (double) wsptr[0];
    float tmp11 = (float) ((double) wsptr[0] - (double) wsptr[4]);    /* 0x4bf27a */
    double t13 = (double) wsptr[6] + (double) wsptr[2];
    float tmp12 = (float) ((((double) wsptr[2] - (double) wsptr[6]) * K_1_414) - t13);   /* 0x4bf290 */
    float tmp0 = (float) (t13 + t10);                                  /* 0x4bf298 */
    double tmp3 = t10 - t13;                                           /* register */
    double tmp1 = (double) tmp12 + (double) tmp11;                     /* register */
    float tmp2 = (float) ((double) tmp11 - (double) tmp12);            /* 0x4bf2b4 */
    double z13 = (double) wsptr[5] + (double) wsptr[3];
    double z10 = (double) wsptr[5] - (double) wsptr[3];
    float z11 = (float) ((double) wsptr[7] + (double) wsptr[1]);      /* 0x4bf2ca */
    float z12 = (float) ((double) wsptr[1] - (double) wsptr[7]);      /* 0x4bf2d4 */
    float tmp7 = (float) ((double) z11 + z13);                         /* 0x4bf2de */
    float z5 = (float) (((double) z12 + z10) * K_1_847);               /* 0x4bf2ee */
    float tmp6 = (float) (((double) z5 - z10 * K_2_613) - (double) tmp7);   /* 0x4bf300 */
    float tmp5 = (float) ((((double) z11 - z13) * K_1_414) - (double) tmp6);  /* 0x4bf314 */
    float tmp4 = (float) (((double) z12 * K_1_082 - (double) z5) + (double) tmp5);   /* 0x4bf32c */

    outptr[0] = range_limit[(int) DESCALE((INT32) ((double) tmp7 + (double) tmp0), 3) & RANGE_MASK];
    outptr[7] = range_limit[(int) DESCALE((INT32) ((double) tmp0 - (double) tmp7), 3) & RANGE_MASK];
    outptr[1] = range_limit[(int) DESCALE((INT32) ((double) tmp6 + tmp1), 3) & RANGE_MASK];
    outptr[6] = range_limit[(int) DESCALE((INT32) (tmp1 - (double) tmp6), 3) & RANGE_MASK];
    outptr[2] = range_limit[(int) DESCALE((INT32) ((double) tmp5 + (double) tmp2), 3) & RANGE_MASK];
    outptr[5] = range_limit[(int) DESCALE((INT32) ((double) tmp2 - (double) tmp5), 3) & RANGE_MASK];
    outptr[4] = range_limit[(int) DESCALE((INT32) ((double) tmp4 + tmp3), 3) & RANGE_MASK];
    outptr[3] = range_limit[(int) DESCALE((INT32) (tmp3 - (double) tmp4), 3) & RANGE_MASK];

    wsptr += DCTSIZE;
  }
}

#endif /* DCT_FLOAT_SUPPORTED */
