#include "nw_chain.h"

static const int OPEN = 3;
static const int EXT = 1;
static const int MATCH = 2;
static const int MISM = 1;
static const int NEG = NW_NEG;

void nw_chain(const ch_t qry[NW_P], int n, int base, int tbase,
              hls::stream<ch_t> &ref_in, hls::stream<sc_t> &bh_in, hls::stream<sc_t> &bf_in,
              hls::stream<sc_t> &oh, hls::stream<sc_t> &of, tb_t tb[NW_P][NW_MAXN])
{
#pragma HLS ARRAY_PARTITION variable=tb complete dim=1
#pragma HLS ARRAY_PARTITION variable=qry complete dim=1

    static sc_t hreg[NW_P], ereg[NW_P], hout[NW_P], fout[NW_P], upprev[NW_P];
    static ch_t rch[NW_P];
    static bool vreg[NW_P], freg[NW_P];
    static idx_t areg[NW_P];
#pragma HLS ARRAY_PARTITION variable=hreg complete
#pragma HLS ARRAY_PARTITION variable=ereg complete
#pragma HLS ARRAY_PARTITION variable=hout complete
#pragma HLS ARRAY_PARTITION variable=fout complete
#pragma HLS ARRAY_PARTITION variable=upprev complete
#pragma HLS ARRAY_PARTITION variable=rch complete
#pragma HLS ARRAY_PARTITION variable=vreg complete
#pragma HLS ARRAY_PARTITION variable=freg complete
#pragma HLS ARRAY_PARTITION variable=areg complete

    sc_t hl0[NW_P], dg0[NW_P];
#pragma HLS ARRAY_PARTITION variable=hl0 complete
#pragma HLS ARRAY_PARTITION variable=dg0 complete
    for (int k = 0; k < NW_P; k++) {
#pragma HLS UNROLL
        hl0[k] = -(OPEN + base + k);
        dg0[k] = (base + k == 0) ? 0 : -(OPEN + base + k - 1);
    }

    for (int t = 0; t < n + NW_P; t++) {
#pragma HLS PIPELINE II=1
        ch_t rc = 0;
        sc_t bh = 0, bf = 0;
        if (t < n) {
            rc = ref_in.read();
            bh = bh_in.read();
            bf = bf_in.read();
        }
        sc_t nh[NW_P], nf[NW_P], ner[NW_P], nup[NW_P];
        ch_t nch[NW_P];
        bool nv[NW_P], nfs[NW_P];
        idx_t nar[NW_P];
#pragma HLS ARRAY_PARTITION variable=nh complete
#pragma HLS ARRAY_PARTITION variable=nf complete
#pragma HLS ARRAY_PARTITION variable=ner complete
#pragma HLS ARRAY_PARTITION variable=nup complete
#pragma HLS ARRAY_PARTITION variable=nch complete
#pragma HLS ARRAY_PARTITION variable=nv complete
#pragma HLS ARRAY_PARTITION variable=nfs complete
#pragma HLS ARRAY_PARTITION variable=nar complete

        for (int k = 0; k < NW_P; k++) {
#pragma HLS UNROLL
            sc_t uh, uf;
            ch_t ch;
            bool v, fs;
            if (k == 0) {
                uh = bh; uf = bf; ch = rc; v = (t < n); fs = (t == 0);
            } else {
                uh = hout[k - 1]; uf = fout[k - 1]; ch = rch[k - 1]; v = vreg[k - 1]; fs = freg[k - 1];
            }
            sc_t hl, e0, dg;
            if (fs) {
                hl = hl0[k]; e0 = NEG; dg = dg0[k];
            } else {
                hl = hreg[k]; e0 = ereg[k]; dg = upprev[k];
            }
            sc_t eo = hl - OPEN, ee = e0 - EXT;
            bool eb = ee > eo;
            sc_t e = eb ? ee : eo;
            sc_t fo = uh - OPEN, fe = uf - EXT;
            bool fb = fe > fo;
            sc_t f = fb ? fe : fo;
            sc_t h0 = dg + ((ch == qry[k]) ? MATCH : -MISM);
            bool ge = e > h0;
            bool fw = (f > h0) && (f > e);
            sc_t h = fw ? f : (ge ? e : h0);
            ap_uint<2> dir = fw ? 2 : (ge ? 1 : 0);
            tb_t bits = ((tb_t)fb << 3) | ((tb_t)eb << 2) | (tb_t)dir;
            idx_t a = fs ? (idx_t)tbase : areg[k];
            if (v) tb[k][a] = bits;
            nar[k] = a + 1;
            nh[k] = h; nf[k] = f; ner[k] = e; nup[k] = uh; nch[k] = ch; nv[k] = v; nfs[k] = fs;
        }

        for (int k = 0; k < NW_P; k++) {
#pragma HLS UNROLL
            hout[k] = nh[k];
            hreg[k] = nh[k];
            fout[k] = nf[k];
            ereg[k] = ner[k];
            upprev[k] = nup[k];
            rch[k] = nch[k];
            vreg[k] = nv[k];
            freg[k] = nfs[k];
            areg[k] = nar[k];
        }
        if (nv[NW_P - 1]) {
            oh.write(nh[NW_P - 1]);
            of.write(nf[NW_P - 1]);
        }
    }
}
