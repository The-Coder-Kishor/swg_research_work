#ifndef NW_DCHAIN2_H
#define NW_DCHAIN2_H

#include <ap_int.h>
#include <hls_stream.h>

#ifndef NW_P
#define NW_P 25
#endif
#ifndef NW_MAXN
#define NW_MAXN 512
#endif
#ifndef NW_AW
#define NW_AW 9
#endif

typedef ap_int<4> uv_t;
typedef ap_uint<2> g_t;
typedef ap_int<3> xg_t;
typedef ap_int<3> s_t;
typedef ap_int<4> d_t;
typedef ap_int<4> t_t;
typedef ap_int<5> w_t;
typedef ap_uint<2> ch_t;
typedef ap_uint<4> tb_t;
typedef ap_uint<NW_AW> idx_t;

void nw_dchain2(const ch_t qry[NW_P], int n, int rows, bool first, int tbase,
                hls::stream<ch_t> &ref_in, hls::stream<uv_t> &bv_in, hls::stream<g_t> &bp_in,
                hls::stream<uv_t> &ov, hls::stream<g_t> &op, tb_t tb[NW_P][NW_MAXN]);

#endif
