#include <ap_int.h>
#include <hls_stream.h>
#include <ap_axi_sdata.h>

typedef ap_axiu<128, 0, 0, 0> beat128;
typedef ap_axiu<512, 0, 0, 0> beat512;

extern "C" void nw_mm2s(const ap_uint<512> *in, int nbeats, hls::stream<beat128> &out)
{
#pragma HLS INTERFACE m_axi port=in offset=slave bundle=gmem0 depth=1024 max_read_burst_length=64 num_read_outstanding=16
#pragma HLS INTERFACE axis port=out
#pragma HLS INTERFACE s_axilite port=in
#pragma HLS INTERFACE s_axilite port=nbeats
#pragma HLS INTERFACE s_axilite port=return

    int nwords = (nbeats + 3) >> 2;
    for (int w = 0; w < nwords; w++) {
#pragma HLS PIPELINE II=4
        ap_uint<512> d = in[w];
        for (int k = 0; k < 4; k++) {
#pragma HLS UNROLL
            int b = (w << 2) + k;
            if (b < nbeats) {
                beat128 t;
                t.data = ap_uint<128>(d >> (128 * k));
                t.keep = -1;
                t.strb = -1;
                t.last = (b == nbeats - 1);
                out.write(t);
            }
        }
    }
}

extern "C" void nw_s2mm(ap_uint<512> *out, int nbeats, hls::stream<beat512> &in)
{
#pragma HLS INTERFACE m_axi port=out offset=slave bundle=gmem0 depth=1024 max_write_burst_length=64 num_write_outstanding=16
#pragma HLS INTERFACE axis port=in
#pragma HLS INTERFACE s_axilite port=out
#pragma HLS INTERFACE s_axilite port=nbeats
#pragma HLS INTERFACE s_axilite port=return

    for (int i = 0; i < nbeats; i++) {
#pragma HLS PIPELINE II=1
        beat512 t = in.read();
        out[i] = t.data;
    }
}
