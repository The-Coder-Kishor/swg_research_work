#ifndef NW_CHAIN_H
#define NW_CHAIN_H

#include <ap_int.h>
#include <hls_stream.h>

#ifndef NW_P
#define NW_P 25
#endif
#ifndef NW_W
#define NW_W 16
#endif
#ifndef NW_MAXN
#define NW_MAXN 512
#endif

#define NW_NEG (-(1 << (NW_W - 2)))

typedef ap_int<NW_W> sc_t;
typedef ap_uint<2> ch_t;
typedef ap_uint<4> tb_t;
typedef ap_uint<12> idx_t;

void nw_chain(const ch_t qry[NW_P], int n, int base, int tbase,
              hls::stream<ch_t> &ref_in, hls::stream<sc_t> &bh_in, hls::stream<sc_t> &bf_in,
              hls::stream<sc_t> &oh, hls::stream<sc_t> &of, tb_t tb[NW_P][NW_MAXN]);

#endif
