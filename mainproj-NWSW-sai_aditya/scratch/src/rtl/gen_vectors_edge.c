#include <stdio.h>
#include "../nw_core.h"

enum { RANDOM, IDENT, COMPL, HOMO, PERIOD, LEADGAP, TRAILGAP, LEFTGAP, RIGHTGAP };

static FILE *out;
static int count = 0;
static nw_params prm = {2, 1, 3, 1};
static char qbuf[1024], rbuf[1024];

static int code(char c)
{
    return c == 'A' ? 0 : c == 'C' ? 1 : c == 'G' ? 2 : 3;
}

static char comp(char c)
{
    return c == 'A' ? 'T' : c == 'C' ? 'G' : c == 'G' ? 'C' : 'A';
}

static void emit(const char *q, int m, const char *r, int n)
{
    uint8_t *tb = malloc((size_t)(m + 1) * (n + 1));
    char *ops = malloc((size_t)(m + n + 2));
    int len = 0;
    int want = nw_align(&prm, q, m, r, n, tb, ops, &len, NULL, NULL);
    int back = nw_rescore(&prm, q, m, r, n, ops, len);
    if (back != want) {
        fprintf(stderr, "rescore invariant failed m=%d n=%d\n", m, n);
        exit(1);
    }
    fprintf(out, "%d %d\n", m, n);
    for (int i = 0; i < m; i++) fprintf(out, "%d ", code(q[i]));
    fprintf(out, "\n");
    for (int j = 0; j < n; j++) fprintf(out, "%d ", code(r[j]));
    fprintf(out, "\n%d\n%d\n", want, len);
    for (int i = 0; i < len; i++) fprintf(out, "%d ", ops[i] == 'M' ? 0 : ops[i] == 'E' ? 1 : 2);
    fprintf(out, "\n");
    free(tb);
    free(ops);
    count++;
}

static void make(int kind, int m, int n)
{
    switch (kind) {
    case RANDOM:
        nw_random_seq(qbuf, m);
        nw_random_seq(rbuf, n);
        break;
    case IDENT:
        nw_random_seq(qbuf, m);
        for (int j = 0; j < n; j++) rbuf[j] = qbuf[j % m];
        break;
    case COMPL:
        nw_random_seq(qbuf, m);
        for (int j = 0; j < n; j++) rbuf[j] = comp(qbuf[j % m]);
        break;
    case HOMO:
        for (int i = 0; i < m; i++) qbuf[i] = 'A';
        for (int j = 0; j < n; j++) rbuf[j] = 'A';
        break;
    case PERIOD:
        for (int i = 0; i < m; i++) qbuf[i] = (i & 1) ? 'C' : 'A';
        for (int j = 0; j < n; j++) rbuf[j] = (j & 1) ? 'A' : 'C';
        break;
    case LEADGAP:
        nw_random_seq(qbuf, m);
        nw_random_seq(rbuf, n - m);
        memcpy(rbuf + (n - m), qbuf, (size_t)m);
        break;
    case TRAILGAP:
        nw_random_seq(qbuf, m);
        memcpy(rbuf, qbuf, (size_t)m);
        nw_random_seq(rbuf + m, n - m);
        break;
    case LEFTGAP:
        nw_random_seq(rbuf, n);
        nw_random_seq(qbuf, m - n);
        memcpy(qbuf + (m - n), rbuf, (size_t)n);
        break;
    case RIGHTGAP:
        nw_random_seq(rbuf, n);
        memcpy(qbuf, rbuf, (size_t)n);
        nw_random_seq(qbuf + n, m - n);
        break;
    }
    emit(qbuf, m, rbuf, n);
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "vectors_edge.txt";
    out = fopen(path, "w");
    if (!out) return 1;
    fprintf(out, "%10d\n", 0);

    static const int ms[] = {1, 2, 24, 25, 26, 49, 50, 51, 100, 199, 200};
    static const int ns[] = {1, 2, 3, 26, 27, 63, 64, 65, 127, 128, 129, 200, 255, 256};
    int nm = (int)(sizeof ms / sizeof ms[0]), nn = (int)(sizeof ns / sizeof ns[0]);

    for (int a = 0; a < nm; a++)
        for (int b = 0; b < nn; b++) make(RANDOM, ms[a], ns[b]);
    for (int a = 0; a < nm; a++) {
        make(IDENT, ms[a], ms[a]);
        make(COMPL, ms[a], ms[a]);
    }
    static const int hp[][2] = {{100, 100}, {50, 200}, {200, 50}, {1, 200}, {200, 1}, {25, 25}, {26, 26}, {200, 256}, {64, 64}};
    for (int k = 0; k < 9; k++) make(HOMO, hp[k][0], hp[k][1]);
    static const int pp[][2] = {{100, 100}, {99, 101}, {200, 256}, {25, 26}};
    for (int k = 0; k < 4; k++) make(PERIOD, pp[k][0], pp[k][1]);
    static const int lg[][2] = {{50, 100}, {100, 200}, {25, 256}, {1, 64}};
    for (int k = 0; k < 4; k++) {
        make(LEADGAP, lg[k][0], lg[k][1]);
        make(TRAILGAP, lg[k][0], lg[k][1]);
    }
    static const int rg[][2] = {{100, 50}, {200, 100}, {200, 25}, {64, 1}};
    for (int k = 0; k < 4; k++) {
        make(LEFTGAP, rg[k][0], rg[k][1]);
        make(RIGHTGAP, rg[k][0], rg[k][1]);
    }
    for (int k = 0; k < 3; k++) make(RANDOM, 200, 256);

    rewind(out);
    fprintf(out, "%10d\n", count);
    fclose(out);
    printf("wrote %d pairs to %s\n", count, path);
    return 0;
}
