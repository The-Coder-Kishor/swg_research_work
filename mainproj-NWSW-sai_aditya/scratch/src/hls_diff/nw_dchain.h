#ifndef NW_DCHAIN_H
#define NW_DCHAIN_H

#include <ap_int.h>
#include <hls_stream.h>

#ifndef NW_P
#define NW_P 25
#endif
#ifndef NW_DW
#define NW_DW 6
#endif
#ifndef NW_MAXN
#define NW_MAXN 512
#endif

typedef ap_int<NW_DW> dv_t;
typedef ap_int<NW_DW + 1> dw_t;
typedef ap_uint<2> ch_t;
typedef ap_uint<4> tb_t;
typedef ap_uint<12> idx_t;

void nw_dchain(const ch_t qry[NW_P], int n, int rows, bool first, int tbase,
               hls::stream<ch_t> &ref_in, hls::stream<dv_t> &bv_in, hls::stream<dv_t> &bp_in,
               hls::stream<dv_t> &ov, hls::stream<dv_t> &op, tb_t tb[NW_P][NW_MAXN]);

#endif
