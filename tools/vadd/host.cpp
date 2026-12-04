// vadd host (XRT native API): ./vadd_host <xclbin> <bdf> [n]
#include <xrt/xrt_bo.h>
#include <xrt/xrt_device.h>
#include <xrt/xrt_kernel.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
int main(int argc, char **argv) {
  if (argc < 3) { std::fprintf(stderr, "usage: %s <xclbin> <bdf> [n]\n", argv[0]); return 2; }
  int n = argc > 3 ? std::atoi(argv[3]) : 1 << 20;
  xrt::device dev{std::string(argv[2])};
  auto uuid = dev.load_xclbin(argv[1]);
  xrt::kernel k(dev, uuid, "vadd");
  size_t bytes = size_t(n) * sizeof(unsigned);
  xrt::bo a(dev, bytes, k.group_id(0)), b(dev, bytes, k.group_id(1)), c(dev, bytes, k.group_id(2));
  auto pa = a.map<unsigned *>(), pb = b.map<unsigned *>(), pc = c.map<unsigned *>();
  for (int i = 0; i < n; i++) { pa[i] = i * 3u + 1; pb[i] = 0x9e3779b9u ^ i; pc[i] = 0xdeadbeef; }
  a.sync(XCL_BO_SYNC_BO_TO_DEVICE); b.sync(XCL_BO_SYNC_BO_TO_DEVICE); c.sync(XCL_BO_SYNC_BO_TO_DEVICE);
  auto t0 = std::chrono::steady_clock::now();
  auto run = k(a, b, c, n); run.wait();
  double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  c.sync(XCL_BO_SYNC_BO_FROM_DEVICE);
  long bad = 0;
  for (int i = 0; i < n; i++) if (pc[i] != pa[i] + pb[i]) { if (bad < 5) std::printf("mismatch %d: %u != %u\n", i, pc[i], pa[i] + pb[i]); bad++; }
  std::printf("vadd n=%d  kernel %.3f ms  mismatches %ld  -> %s\n", n, s * 1e3, bad, bad ? "FAIL" : "PASS");
  return bad ? 1 : 0;
}
