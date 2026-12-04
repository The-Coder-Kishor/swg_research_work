// dphls_wf4: wavefronts per store word (WF_C) and the strip stride, shared by dp_hls_common.h and utils.h (utils.h
// is included before dp_hls_common.h by some sources; csim builds with -w, so two diverging definitions would be
// silent: both now come from here). notes/wf4/NOTES.md.
//   FAST_WF2            two wavefronts per fill iteration and per store word (C = 2)
//   FAST_WF4            four wavefronts per fill iteration and per store word (C = 4); needs -DFAST_WF2 too (FAST_WF2's code paths
//                       (store of multi-wavefront words, FAST_TBWIN); supported with FAST_DIFF + FAST_COLSEL only
//   TB_TRIM=1           strip tail wavefronts w >= L fold onto head words (w mod L); store = CK_NUM * L wavefronts;
//                       the column coordinate becomes stride-L (TB_CK_STRIDE = L)
#ifndef DP_HLS_WFC_H
#define DP_HLS_WFC_H

#if defined(FAST_WF4) && !defined(FAST_WF2)
#error "pass -DFAST_WF2 together with -DFAST_WF4 (FAST_WF2 is tested before this header in some sources)"
#endif

// WF4_FIX: shorthand for the placement / fanout fixes (keeps csim result-directory names under 255 chars)
#ifdef WF4_FIX
#define WF4_HEADREG
#define TBWIN_PEOH
#define TBWIN_FRP
#define TBWIN_SRL
#endif

// WF4_SHRINK: smaller block (notes/wf4 "Block shrink"): head buffer in BRAM (registered write), compact decider, SRL FIFO
#ifdef WF4_SHRINK
#define WF4_HEADREG
#define WF4_HEADBRAM
#define TBWIN_DEC2
#ifndef WF4_SHRINK_NOSRL
#define TBWIN_SRL
#endif
#endif

// WF4_C2 (dphls_chase3_p256, notes/chase3_p256): the FAST_WF4 code paths (TB_TRIM, FAST_CHASE, TBWIN) with TWO
// wavefronts per fill iteration and store word (C = 2), meant for PE_NUM 256 (PE256 x C2 instead of PE128 x C4).
#if defined(FAST_WF4) && defined(WF4_C2)
#define WF_C 2
#define WF_SH 1
#elif defined(FAST_WF4)
#define WF_C 4
#define WF_SH 2
#elif defined(FAST_WF2)
#define WF_C 2
#define WF_SH 1
#else
#define WF_C 1
#define WF_SH 0
#endif

#if defined(TB_TRIM) && TB_TRIM
#if TB_TRIM != 1
#error "dphls_wf4 implements TB_TRIM=1 only (TB_TRIM=2 reads the store on the write path)"
#endif
#if !defined(FAST_WF4) || !defined(FAST_TBWIN)
#error "dphls_wf4: TB_TRIM needs FAST_WF4 and FAST_TBWIN"
#endif
// stride-L column coordinate: chunk c's wavefront w is logical column c*L + w (w up to L+PE-1); physical store word
// c*(L/C) + ((w/C) mod (L/C)) (TB_PADDR in tb_mem.h)
#define TB_CK_STRIDE (MAX_REFERENCE_LENGTH)
#define TB_STORE_COLS (MAX_REFERENCE_LENGTH)
#else
// store columns per strip, rounded up to a multiple of WF_C (a store word never straddles a strip)
#define TB_CK_STRIDE (((MAX_REFERENCE_LENGTH + PE_NUM - 1) + WF_C - 1) / WF_C * WF_C)
#define TB_STORE_COLS TB_CK_STRIDE
#endif

#endif
