// [dphls_swg_ms_clk] SWG-long clock round on the merged-strips chip (notes/swg_lclk/NOTES.md). Every fix is behind a
// define that defaults to 1; with all of them = 0 the preprocessed source is dphls_swg_ms's.
//   LCLK_SPT  fill s' take: per-PE registered s_next / -s_next (match lookahead from the previous iteration) and a
//             signed h < -s_next compare (no broadcast ns_match / ns_mismatch, no eq select, no hsmall logic in the cone)
//   LCLK_RED  reduction compare on the previous iteration's tracker read (registered), last compare after the loop
//   LCLK_TRST tracker reset from a registered first-iteration flag (not t == 0)
//   LCLK_CTL  query-word load enable / last flag / address registered one iteration ahead
//   LCLK_DEC  decider: registered pe - 1, pe == 0 and row / column edge flags
#ifndef DP_HLS_LCLK_H
#define DP_HLS_LCLK_H
#ifndef LCLK_SPT
#define LCLK_SPT 1
#endif
#ifndef LCLK_RED
#define LCLK_RED 1
#endif
#ifndef LCLK_TRST
#define LCLK_TRST 1
#endif
#ifndef LCLK_CTL
#define LCLK_CTL 1
#endif
#ifndef LCLK_DEC
#define LCLK_DEC 1
#endif
#endif
