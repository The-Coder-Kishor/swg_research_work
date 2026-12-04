// Software oracle for DP-HLS Kernel #1 (Global Linear), bit-exact w.r.t. the kernel's
// traceback stream.
//
// Semantics replicated from DP-HLS (third_party/DP-HLS):
//  * init (GlobalLinear::InitializeScores / Utils::Init::Linspace): H[-1][-1]=0,
//    H[i][-1] = gap*(i+1), H[-1][j] = gap*(j+1).
//  * cell (GlobalLinear::PE::Compute): ins=left+gap, del=up+gap, mm=diag+(q==r?match:mismatch);
//    max=ins,ptr=LEFT; if (max<mm) {max=mm,ptr=DIAG}; if (max<del) {max=del,ptr=UP}.
//    Each candidate is stored to type_t => wraps to a signed integer of INT_BITS bits
//    (ap_fixed<W,I> with integer penalties; fraction bits stay zero).
//  * traceback (Traceback::TracebackFixedSize + NextAddressFixedSize): start (Q-1,R-1);
//    loop { emit nav(ptr(v_row,v_col)); if (v_row<=0||v_col<=0) stop; else move }; then AL_END.
//    nav codes (tbr_t): END=0, INS=1 (left), MMI=2 (diag), DEL=3 (up).
//
// Input  (stdin): first line "match mismatch gap int_bits"; then one pair per line "QUERY REFERENCE"
//                 over ACGT (encoding A=0,C=1,G=2,T=3 like the DP-HLS hosts).
// Output (stdout): one line per pair: "<id> <score> <tb_i> <tb_j> <wrapped> <stream>"
//                  where stream is the nav digits up to and including the terminating 0,
//                  wrapped=1 if any candidate overflowed the fixed-point range (true score unreliable).
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

static int INT_BITS = 12;
static bool g_wrapped = false;

static inline long wrap(long v) {
    const long span = 1L << INT_BITS, half = span >> 1;
    long w = ((v + half) % span + span) % span - half;
    if (w != v) g_wrapped = true;
    return w;
}

enum { PTR_LEFT = 1, PTR_DIAG = 2, PTR_UP = 3 };

int main(int argc, char **argv) {
    std::ios::sync_with_stdio(false);
    long match, mismatch, gap;
    if (!(std::cin >> match >> mismatch >> gap >> INT_BITS)) {
        std::fprintf(stderr, "header: match mismatch gap int_bits\n");
        return 2;
    }
    std::string q, r;
    std::vector<long> prev, cur;
    std::vector<unsigned char> ptr;
    long id = 0;
    while (std::cin >> q >> r) {
        const int Q = q.size(), R = r.size();
        g_wrapped = false;
        ptr.assign((size_t)Q * R, 0);
        prev.assign(R + 1, 0);  // prev[j+1] = H[i-1][j]; prev[0] = H[i-1][-1]
        cur.assign(R + 1, 0);
        prev[0] = 0;
        for (int j = 0; j < R; j++) prev[j + 1] = wrap(prev[j] + gap);
        long colinit = 0;
        for (int i = 0; i < Q; i++) {
            colinit = wrap(colinit + gap);
            cur[0] = colinit;
            for (int j = 0; j < R; j++) {
                const long ins = wrap(cur[j] + gap);
                const long del = wrap(prev[j + 1] + gap);
                const long mm = wrap(prev[j] + (q[i] == r[j] ? match : mismatch));
                long mx = ins;
                unsigned char p = PTR_LEFT;
                if (mx < mm) { mx = mm; p = PTR_DIAG; }
                if (mx < del) { mx = del; p = PTR_UP; }
                cur[j + 1] = mx;
                ptr[(size_t)i * R + j] = p;
            }
            std::swap(prev, cur);
        }
        const long score = (Q > 0 && R > 0) ? prev[R] : 0;
        // traceback
        std::string stream;
        int vr = Q - 1, vc = R - 1;
        while (true) {
            const unsigned char p = ptr[(size_t)vr * R + vc];
            const char nav = p == PTR_LEFT ? '1' : p == PTR_DIAG ? '2' : p == PTR_UP ? '3' : '0';
            stream.push_back(nav);
            if (nav == '0' || vr <= 0 || vc <= 0) break;
            if (nav == '1') vc--;
            else if (nav == '3') vr--;
            else { vr--; vc--; }
        }
        stream.push_back('0');
        std::cout << id++ << ' ' << score << ' ' << Q - 1 << ' ' << R - 1 << ' ' << (g_wrapped ? 1 : 0)
                  << ' ' << stream << '\n';
    }
    return 0;
}
