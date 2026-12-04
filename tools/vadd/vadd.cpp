// Minimal board check: c[i] = a[i] + b[i] over HBM. One CU, HBM[0..2].
extern "C" void vadd(const unsigned *a, const unsigned *b, unsigned *c, int n) {
#pragma HLS INTERFACE m_axi port = a bundle = gmem0 offset = slave
#pragma HLS INTERFACE m_axi port = b bundle = gmem1 offset = slave
#pragma HLS INTERFACE m_axi port = c bundle = gmem2 offset = slave
  for (int i = 0; i < n; i++) {
#pragma HLS PIPELINE II = 1
    c[i] = a[i] + b[i];
  }
}
