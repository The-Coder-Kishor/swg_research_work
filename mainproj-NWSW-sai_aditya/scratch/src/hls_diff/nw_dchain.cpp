#include "nw_dchain.h"

static const int OPEN = 3;
static const int EXT = 1;
static const int MATCH = 2;
static const int MISM = 1;

void nw_dchain(const ch_t qry[NW_P], int n, int rows, bool first, int tbase,
               hls::stream<ch_t> &ref_in, hls::stream<dv_t> &bv_in, hls::stream<dv_t> &bp_in,
               hls::stream<dv_t> &ov, hls::stream<dv_t> &op, tb_t tb[NW_P][NW_MAXN])
{
#pragma HLS ARRAY_PARTITION variable=tb complete dim=1
#pragma HLS ARRAY_PARTITION variable=qry complete dim=1

    static dv_t ureg[NW_P], ereg[NW_P], vout[NW_P], pout[NW_P];
    static ch_t rch[NW_P];
    static bool vreg[NW_P], freg[NW_P];
    static idx_t areg[NW_P];
#pragma HLS ARRAY_PARTITION variable=ureg complete
#pragma HLS ARRAY_PARTITION variable=ereg complete
#pragma HLS ARRAY_PARTITION variable=vout complete
#pragma HLS ARRAY_PARTITION variable=pout complete
#pragma HLS ARRAY_PARTITION variable=rch complete
#pragma HLS ARRAY_PARTITION variable=vreg complete
#pragma HLS ARRAY_PARTITION variable=freg complete
#pragma HLS ARRAY_PARTITION variable=areg complete

    bool en[NW_P];
    dv_t u0[NW_P];
#pragma HLS ARRAY_PARTITION variable=en complete
#pragma HLS ARRAY_PARTITION variable=u0 complete
    for (int k = 0; k < NW_P; k++) {
#pragma HLS UNROLL
        en[k] = (k < rows);
        u0[k] = (k == 0 && first) ? -OPEN : -EXT;
    }

    for (int t = 0; t < n + NW_P; t++) {
#pragma HLS PIPELINE II=1
        ch_t rc = 0;
        dv_t bv = 0, bp = 0;
        if (t < n) {
            rc = ref_in.read();
            bv = bv_in.read();
            bp = bp_in.read();
        }
        dv_t nv_[NW_P], np_[NW_P], nu[NW_P], ne[NW_P];
        ch_t nch[NW_P];
        bool nvl[NW_P], nfs[NW_P];
        idx_t nar[NW_P];
#pragma HLS ARRAY_PARTITION variable=nv_ complete
#pragma HLS ARRAY_PARTITION variable=np_ complete
#pragma HLS ARRAY_PARTITION variable=nu complete
#pragma HLS ARRAY_PARTITION variable=ne complete
#pragma HLS ARRAY_PARTITION variable=nch complete
#pragma HLS ARRAY_PARTITION variable=nvl complete
#pragma HLS ARRAY_PARTITION variable=nfs complete
#pragma HLS ARRAY_PARTITION variable=nar complete

        for (int k = 0; k < NW_P; k++) {
#pragma HLS UNROLL
            dv_t vU, pU;
            ch_t ch;
            bool vl, fs;
            if (k == 0) {
                vU = bv; pU = bp; ch = rc; vl = (t < n); fs = (t == 0);
            } else {
                vU = vout[k - 1]; pU = pout[k - 1]; ch = rch[k - 1]; vl = vreg[k - 1]; fs = freg[k - 1];
            }
            dv_t uL = fs ? u0[k] : ureg[k];
            dv_t eL = fs ? (dv_t)(-OPEN) : ereg[k];
            dw_t xe_ext = eL - EXT;
            bool eb = xe_ext > -OPEN;
            dv_t xe = eb ? (dv_t)xe_ext : (dv_t)(-OPEN);
            dw_t yf_ext = pU - EXT;
            bool fb = yf_ext > -OPEN;
            dv_t yf = fb ? (dv_t)yf_ext : (dv_t)(-OPEN);
            dw_t s = (ch == qry[k]) ? MATCH : -MISM;
            dw_t t1 = xe + uL;
            dw_t t2 = yf + vU;
            bool ge = t1 > s;
            bool fw = (t2 > s) && (t2 > t1);
            dw_t d = fw ? t2 : (ge ? t1 : s);
            dv_t u = d - vU;
            dv_t v = d - uL;
            dv_t eps = xe - v;
            dv_t phi = yf - u;
            ap_uint<2> dir = fw ? 2 : (ge ? 1 : 0);
            tb_t bits = ((tb_t)fb << 3) | ((tb_t)eb << 2) | (tb_t)dir;
            idx_t a = fs ? (idx_t)tbase : areg[k];
            if (vl && en[k]) tb[k][a] = bits;
            nar[k] = a + 1;
            nv_[k] = en[k] ? v : vU;
            np_[k] = en[k] ? phi : pU;
            nu[k] = u; ne[k] = eps; nch[k] = ch; nvl[k] = vl; nfs[k] = fs;
        }

        for (int k = 0; k < NW_P; k++) {
#pragma HLS UNROLL
            vout[k] = nv_[k];
            pout[k] = np_[k];
            ureg[k] = nu[k];
            ereg[k] = ne[k];
            rch[k] = nch[k];
            vreg[k] = nvl[k];
            freg[k] = nfs[k];
            areg[k] = nar[k];
        }
        if (nvl[NW_P - 1]) {
            ov.write(nv_[NW_P - 1]);
            op.write(np_[NW_P - 1]);
        }
    }
}
