#include <stdio.h>
#include "../nw_core.h"

static int code(char c)
{
    return c == 'A' ? 0 : c == 'C' ? 1 : c == 'G' ? 2 : 3;
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "vectors.txt";
    int npairs = 200;
    nw_params p = {2, 1, 3, 1};
    FILE *f = fopen(path, "w");
    if (!f) return 1;
    fprintf(f, "%d\n", npairs);
    for (int k = 0; k < npairs; k++) {
        int m, n;
        char q[128], r[256];
        for (;;) {
            m = 1 + (int)(nw_rng() % 80);
            nw_random_seq(q, m);
            if (k % 2) n = nw_mutate(q, m, r, 10, 6);
            else { n = 1 + (int)(nw_rng() % 60); nw_random_seq(r, n); }
            if (n >= 1 && n <= 60) break;
        }
        uint8_t *tb = malloc((size_t)(m + 1) * (n + 1));
        int want = nw_align(&p, q, m, r, n, tb, NULL, NULL, NULL, NULL);
        fprintf(f, "%d %d\n", m, n);
        for (int i = 0; i < m; i++) fprintf(f, "%d ", code(q[i]));
        fprintf(f, "\n");
        for (int j = 0; j < n; j++) fprintf(f, "%d ", code(r[j]));
        fprintf(f, "\n%d\n", want);
        for (int i = 1; i <= m; i++) {
            for (int j = 1; j <= n; j++) fprintf(f, "%d ", tb[(size_t)i * (n + 1) + j]);
            fprintf(f, "\n");
        }
        free(tb);
    }
    fclose(f);
    return 0;
}
