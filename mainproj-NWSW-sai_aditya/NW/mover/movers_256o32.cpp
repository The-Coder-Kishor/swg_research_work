#include <ap_int.h>
#include <hls_stream.h>
#include <ap_axi_sdata.h>

typedef ap_axiu<256, 0, 0, 0> beat256;

// Input mover with a 256-bit stream (two beats per 512-bit memory word).
// nbeats counts 256-bit beats.
extern "C" void nw_mm2s(const ap_uint<512> *in, int nbeats, hls::stream<beat256> &out)
{
#pragma HLS INTERFACE m_axi port=in offset=slave bundle=gmem0 depth=1024 max_read_burst_length=64 num_read_outstanding=32
#pragma HLS INTERFACE axis port=out
#pragma HLS INTERFACE s_axilite port=in
#pragma HLS INTERFACE s_axilite port=nbeats
#pragma HLS INTERFACE s_axilite port=return

    int nwords = (nbeats + 1) >> 1;
    for (int w = 0; w < nwords; w++) {
#pragma HLS PIPELINE II=2
        ap_uint<512> d = in[w];
        for (int k = 0; k < 2; k++) {
#pragma HLS UNROLL
            int b = (w << 1) + k;
            if (b < nbeats) {
                beat256 t;
                t.data = ap_uint<256>(d >> (256 * k));
                t.keep = -1;
                t.strb = -1;
                t.last = (b == nbeats - 1);
                out.write(t);
            }
        }
    }
}
