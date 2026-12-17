#include "nw_dchain2.h"

static const int OPEN = 3;
static const int MATCH = 2;
static const int MISM = 1;

void nw_dchain2(const ch_t qry[NW_P], int n, int rows, bool first, int tbase,
                hls::stream<ch_t> &ref_in, hls::stream<uv_t> &bv_in, hls::stream<g_t> &bp_in,
                hls::stream<uv_t> &ov, hls::stream<g_t> &op, tb_t tb[NW_P][NW_MAXN])
{
#pragma HLS ARRAY_PARTITION variable=tb complete dim=1
#pragma HLS ARRAY_PARTITION variable=qry complete dim=1

    static uv_t ureg[NW_P], vout[NW_P];
    static g_t xreg[NW_P], pout[NW_P];
    static ch_t rch[NW_P];
    static bool vreg[NW_P], freg[NW_P];
    static idx_t areg[NW_P];
#pragma HLS ARRAY_PARTITION variable=ureg complete
#pragma HLS ARRAY_PARTITION variable=vout complete
#pragma HLS ARRAY_PARTITION variable=xreg complete
#pragma HLS ARRAY_PARTITION variable=pout complete
#pragma HLS ARRAY_PARTITION variable=rch complete
#pragma HLS ARRAY_PARTITION variable=vreg complete
#pragma HLS ARRAY_PARTITION variable=freg complete
#pragma HLS ARRAY_PARTITION variable=areg complete

    bool en[NW_P];
#pragma HLS ARRAY_PARTITION variable=en complete
    for (int k = 0; k < NW_P; k++) {
#pragma HLS UNROLL
        en[k] = (k < rows);
    }
    uv_t u00 = first ? (uv_t)(-OPEN) : (uv_t)(-1);

    for (int t = 0; t < n + NW_P; t++) {
#pragma HLS PIPELINE II=1
        ch_t rc = 0;
        uv_t bv = 0;
        g_t bp = 0;
        if (t < n) {
            rc = ref_in.read();
            bv = bv_in.read();
            bp = bp_in.read();
        }
        uv_t nv_[NW_P], nu[NW_P];
        g_t np_[NW_P], nx[NW_P];
        ch_t nch[NW_P];
        bool nvl[NW_P], nfs[NW_P];
        idx_t nar[NW_P];
#pragma HLS ARRAY_PARTITION variable=nv_ complete
#pragma HLS ARRAY_PARTITION variable=nu complete
#pragma HLS ARRAY_PARTITION variable=np_ complete
#pragma HLS ARRAY_PARTITION variable=nx complete
#pragma HLS ARRAY_PARTITION variable=nch complete
#pragma HLS ARRAY_PARTITION variable=nvl complete
#pragma HLS ARRAY_PARTITION variable=nfs complete
#pragma HLS ARRAY_PARTITION variable=nar complete

        for (int k = 0; k < NW_P; k++) {
#pragma HLS UNROLL
            uv_t vU;
            g_t pU;
            ch_t ch;
            bool vl, fs;
            if (k == 0) {
                vU = bv; pU = bp; ch = rc; vl = (t < n); fs = (t == 0);
            } else {
                vU = vout[k - 1]; pU = pout[k - 1]; ch = rch[k - 1]; vl = vreg[k - 1]; fs = freg[k - 1];
            }
            uv_t uL;
            g_t xc;
            if (fs) {
                uL = (k == 0) ? u00 : (uv_t)(-1);
                xc = 0;
            } else {
                uL = ureg[k];
                xc = xreg[k];
            }
            bool eb = (xc != 0);
            bool fb = (pU != 0);
            xg_t xe = (xg_t)xc - 3;
            xg_t yf = (xg_t)pU - 3;
            s_t s = (ch == qry[k]) ? (s_t)MATCH : (s_t)(-MISM);
            t_t t1 = xe + uL;
            t_t t2 = yf + vU;
            bool ge = t1 > s;
            bool fw = (t2 > s) && (t2 > t1);
            d_t d = fw ? (d_t)t2 : (ge ? (d_t)t1 : (d_t)s);
            uv_t u = d - vU;
            uv_t v = d - uL;
            w_t xn = (w_t)xe - v - 1;
            w_t yn = (w_t)yf - u - 1;
            g_t xcn = (xn > -OPEN) ? (g_t)(xn + 3) : (g_t)0;
            g_t ycn = (yn > -OPEN) ? (g_t)(yn + 3) : (g_t)0;
            ap_uint<2> dir = fw ? 2 : (ge ? 1 : 0);
            tb_t bits = ((tb_t)fb << 3) | ((tb_t)eb << 2) | (tb_t)dir;
            idx_t a = fs ? (idx_t)tbase : areg[k];
            if (vl && en[k]) tb[k][a] = bits;
            nar[k] = a + 1;
            nv_[k] = en[k] ? v : vU;
            np_[k] = en[k] ? ycn : pU;
            nu[k] = u; nx[k] = xcn; nch[k] = ch; nvl[k] = vl; nfs[k] = fs;
        }

        for (int k = 0; k < NW_P; k++) {
#pragma HLS UNROLL
            vout[k] = nv_[k];
            pout[k] = np_[k];
            ureg[k] = nu[k];
            xreg[k] = nx[k];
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
