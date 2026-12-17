#include <stdio.h>
#include "../nw_core.h"

static int code(char c)
{
    return c == 'A' ? 0 : c == 'C' ? 1 : c == 'G' ? 2 : 3;
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "vectors2.txt";
    int npairs = argc > 2 ? atoi(argv[2]) : 200;
    int mlo = argc > 3 ? atoi(argv[3]) : 1;
    int mhi = argc > 4 ? atoi(argv[4]) : 80;
    int similar_only = argc > 5 ? atoi(argv[5]) : 0;
    int nmax = argc > 6 ? atoi(argv[6]) : 60;
    int fixed_n = argc > 7 ? atoi(argv[7]) : 0;
    nw_params p = {2, 1, 3, 1};
    FILE *f = fopen(path, "w");
    if (!f) return 1;
    fprintf(f, "%d\n", npairs);
    for (int k = 0; k < npairs; k++) {
        int m, n;
        char q[1024], r[2048];
        for (;;) {
            m = mlo + (int)(nw_rng() % (mhi - mlo + 1));
            nw_random_seq(q, m);
            int mode = similar_only == 3 ? 0 : similar_only ? 1 : k % 3;
            if (mode == 1) n = nw_mutate(q, m, r, 10, 6);
            else if (mode == 2) n = nw_mutate(q, m, r, 40, 25);
            else { n = fixed_n > 0 ? fixed_n : 1 + (int)(nw_rng() % nmax); nw_random_seq(r, n); }
            if (n >= 1 && n <= nmax) break;
        }
        uint8_t *tb = malloc((size_t)(m + 1) * (n + 1));
        char *ops = malloc(m + n + 2);
        int len = 0;
        int want = nw_align(&p, q, m, r, n, tb, ops, &len, NULL, NULL);
        fprintf(f, "%d %d\n", m, n);
        for (int i = 0; i < m; i++) fprintf(f, "%d ", code(q[i]));
        fprintf(f, "\n");
        for (int j = 0; j < n; j++) fprintf(f, "%d ", code(r[j]));
        fprintf(f, "\n%d\n%d\n", want, len);
        for (int i = 0; i < len; i++) fprintf(f, "%d ", ops[i] == 'M' ? 0 : ops[i] == 'E' ? 1 : 2);
        fprintf(f, "\n");
        free(tb);
        free(ops);
    }
    fclose(f);
    return 0;
}
