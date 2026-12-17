#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../test/nw_core.h"
#include "nw_host.h"

typedef struct {
    int m, n;
    uint8_t *q, *r;
    int ei, ej;
} pair_t;

typedef struct {
    int got, score_bad, path_bad, tag_bad, frame_bad;
} stats_t;

static pair_t *read_pairs(const char *path, int *count)
{
    FILE *f = fopen(path, "r");
    if (!f) { fprintf(stderr, "cannot open %s\n", path); exit(1); }
    int np;
    if (fscanf(f, "%d", &np) != 1) exit(1);
    pair_t *p = calloc((size_t)np, sizeof(pair_t));
    for (int k = 0; k < np; k++) {
        int t;
        if (fscanf(f, "%d %d", &p[k].m, &p[k].n) != 2) exit(1);
        p[k].q = malloc((size_t)p[k].m);
        p[k].r = malloc((size_t)p[k].n);
        for (int i = 0; i < p[k].m; i++) { if (fscanf(f, "%d", &t) != 1) exit(1); p[k].q[i] = (uint8_t)t; }
        for (int j = 0; j < p[k].n; j++) { if (fscanf(f, "%d", &t) != 1) exit(1); p[k].r[j] = (uint8_t)t; }
        int want, len;
        if (fscanf(f, "%d %d", &want, &len) != 2) exit(1);
        for (int i = 0; i < len; i++) if (fscanf(f, "%d", &t) != 1) exit(1);
        if (fscanf(f, "%d %d", &p[k].ei, &p[k].ej) != 2) exit(1);
    }
    fclose(f);
    *count = np;
    return p;
}

static uint8_t *build_all(const nw_hcfg *c, pair_t *p, int np, long *nbeats, int *nvalid)
{
    long total = 0;
    int nv = 0;
    for (int k = 0; k < np; k++)
        if (nw_hfits(c, p[k].m, p[k].n)) {
            nv++;
            total += nw_hrecord_beats(c, p[k].m, p[k].n);
        }
    uint8_t *img = calloc((size_t)(total + 4) * (c->wb / 8), 1);
    size_t off = 0;
    for (int k = 0; k < np; k++) {
        if (!nw_hfits(c, p[k].m, p[k].n)) continue;
        off += nw_hbuild(c, k, p[k].q, p[k].m, p[k].r, p[k].n, img + off);
    }
    *nbeats = total;
    *nvalid = nv;
    return img;
}

static void print_word(FILE *f, const uint8_t *b, int bytes)
{
    for (int k = bytes - 1; k >= 0; k--) fprintf(f, "%02x", b[k]);
}

static int cmd_gen(const nw_hcfg *c, const char *vec, const char *out)
{
    int np, nvalid;
    long nbeats;
    pair_t *p = read_pairs(vec, &np);
    uint8_t *img = build_all(c, p, np, &nbeats, &nvalid);
    FILE *f = fopen(out, "w");
    if (!f) return 1;
    uint8_t w[16];
    memset(w, 0, 16);
    nw_hput(w, 0, 64, (uint64_t)nbeats);
    print_word(f, w, 16);
    fprintf(f, "\n");
    memset(w, 0, 16);
    nw_hput(w, 0, 64, (uint64_t)nvalid);
    print_word(f, w, 16);
    fprintf(f, "\n");
    for (long b = 0; b < nbeats; b++) {
        print_word(f, img + b * (c->wb / 8), c->wb / 8);
        fprintf(f, "\n");
    }
    fclose(f);
    printf("gen: %d of %d pairs fit (P=%d MAXN=%d MAXS=%d), %ld input beats, %d result beats each\n",
           nvalid, np, c->P, c->maxn, c->maxs, nbeats, c->nb);
    return 0;
}

static int cmd_genbin(const nw_hcfg *c, const char *vec, const char *out)
{
    int np, nvalid;
    long nbeats;
    pair_t *p = read_pairs(vec, &np);
    uint8_t *img = build_all(c, p, np, &nbeats, &nvalid);
    long words = (nbeats * (c->wb / 8) + 63) / 64;
    FILE *f = fopen(out, "wb");
    if (!f) return 1;
    uint8_t *pad = calloc((size_t)words * 64, 1);
    memcpy(pad, img, (size_t)nbeats * (c->wb / 8));
    fwrite(pad, 1, (size_t)words * 64, f);
    fclose(f);
    char meta[1024];
    snprintf(meta, sizeof meta, "%s.meta", out);
    f = fopen(meta, "w");
    if (!f) return 1;
    double cells = 0;
    for (int k = 0; k < np; k++)
        if (nw_hfits(c, p[k].m, p[k].n)) cells += (double)p[k].m * p[k].n;
    fprintf(f, "%ld %ld %d %.0f\n", nbeats, (long)nvalid * c->nb, nvalid, cells);
    fclose(f);
    printf("genbin: %d of %d pairs fit, %ld input beats (%ld words of 64 bytes), %ld result beats expected, meta %s\n",
           nvalid, np, nbeats, words, (long)nvalid * c->nb, meta);
    return 0;
}

static int hexval(int ch)
{
    return ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : ch - 'A' + 10;
}

static void verify(const nw_hcfg *c, pair_t *p, int np, const uint8_t *rec, char *seen, stats_t *st)
{
    nw_params prm = {2, 1, 3, 1};
    uint8_t *ops = malloc((size_t)c->opsw);
    nw_hres res;
    st->got++;
    if (nw_hdecode(c, rec, &res, ops) < 0) { st->path_bad++; free(ops); return; }
    if (res.tag < 0 || res.tag >= np || seen[res.tag] || !nw_hfits(c, p[res.tag].m, p[res.tag].n)) {
        if (st->tag_bad++ < 5) printf("bad or repeated tag %d\n", res.tag);
        free(ops);
        return;
    }
    seen[res.tag] = 1;
    pair_t *pp = &p[res.tag];
    char *qs = malloc((size_t)pp->m), *rs = malloc((size_t)pp->n);
    for (int i = 0; i < pp->m; i++) qs[i] = "ACGT"[pp->q[i]];
    for (int j = 0; j < pp->n; j++) rs[j] = "ACGT"[pp->r[j]];
    uint8_t *tb = malloc((size_t)(pp->m + 1) * (pp->n + 1));
    char *eops = malloc((size_t)(pp->m + pp->n + 2));
    int elen = 0;
    int ebi = 0, ebj = 0;
    int want = nw_align(&prm, qs, pp->m, rs, pp->n, tb, eops, &elen, NULL, NULL);
    ebi = pp->m; ebj = pp->n;
    if (res.score != want) {
        if (st->score_bad++ < 5) printf("pair %d: score %d, want %d\n", res.tag, res.score, want);
    }
    int bad = res.nops != elen || res.ei != ebi || res.ej != ebj;
    for (int i = 0; !bad && i < elen; i++)
        if (ops[i] != (eops[i] == 'M' ? 0 : eops[i] == 'E' ? 1 : 2)) bad = 1;
    if (bad && st->path_bad++ < 5) printf("pair %d: path differs\n", res.tag);
    free(qs); free(rs); free(tb); free(eops); free(ops);
}

static int finish(const nw_hcfg *c, pair_t *p, int np, const char *seen, stats_t *st, int partial)
{
    int nvalid = 0, missing = 0;
    for (int k = 0; k < np; k++)
        if (nw_hfits(c, p[k].m, p[k].n)) {
            nvalid++;
            if (!seen[k]) missing++;
        }
    printf("check: %d of %d pairs returned, score mismatches %d, path mismatches %d, tag errors %d, framing errors %d, missing %d, partial beats %d\n",
           st->got, nvalid, st->score_bad, st->path_bad, st->tag_bad, st->frame_bad, missing, partial);
    int ok = st->got == nvalid && nvalid > 0 && !st->score_bad && !st->path_bad && !st->tag_bad && !st->frame_bad && !missing && !partial;
    printf(ok ? "PASS\n" : "FAIL\n");
    return ok ? 0 : 1;
}

static int cmd_check(const nw_hcfg *c, const char *vec, const char *resf)
{
    int np;
    pair_t *p = read_pairs(vec, &np);
    FILE *f = fopen(resf, "r");
    if (!f) { fprintf(stderr, "cannot open %s\n", resf); return 1; }
    int bb = c->ob / 8;
    uint8_t *rec = calloc((size_t)nw_hresult_bytes(c), 1);
    char *seen = calloc((size_t)np, 1);
    char line[4096];
    int beat = 0;
    stats_t st = {0, 0, 0, 0, 0};
    while (fgets(line, sizeof line, f)) {
        int last;
        char hex[2048];
        if (sscanf(line, "%d %2047s", &last, hex) != 2) continue;
        int hl = (int)strlen(hex);
        for (int i = 0; i < bb; i++) {
            int pos = hl - 2 - 2 * i;
            rec[beat * bb + i] = pos >= 0 ? (uint8_t)(hexval(hex[pos]) * 16 + hexval(hex[pos + 1])) : 0;
        }
        if ((beat == c->nb - 1) != (last != 0)) st.frame_bad++;
        if (++beat < c->nb) continue;
        beat = 0;
        verify(c, p, np, rec, seen, &st);
    }
    fclose(f);
    return finish(c, p, np, seen, &st, beat);
}

static int cmd_checkbin(const nw_hcfg *c, const char *vec, const char *resf)
{
    int np;
    pair_t *p = read_pairs(vec, &np);
    FILE *f = fopen(resf, "rb");
    if (!f) { fprintf(stderr, "cannot open %s\n", resf); return 1; }
    int rb = nw_hresult_bytes(c);
    uint8_t *rec = malloc((size_t)rb);
    char *seen = calloc((size_t)np, 1);
    stats_t st = {0, 0, 0, 0, 0};
    int nvalid = 0;
    for (int k = 0; k < np; k++) if (nw_hfits(c, p[k].m, p[k].n)) nvalid++;
    for (int k = 0; k < nvalid; k++) {
        if (fread(rec, 1, (size_t)rb, f) != (size_t)rb) break;
        verify(c, p, np, rec, seen, &st);
    }
    fclose(f);
    return finish(c, p, np, seen, &st, 0);
}

/* checkbinx: results of a batch that repeats the vector set K times (tags repeat).
   Every record is fully verified (score, path, end point); each valid tag must appear exactly K times. */
static int cmd_checkbinx(const nw_hcfg *c, const char *vec, const char *resf)
{
    int np;
    pair_t *p = read_pairs(vec, &np);
    FILE *f = fopen(resf, "rb");
    if (!f) { fprintf(stderr, "cannot open %s\n", resf); return 1; }
    int rb = nw_hresult_bytes(c);
    uint8_t *rec = malloc((size_t)rb);
    char *seen = calloc((size_t)np, 1);
    int *cnt = calloc((size_t)np, sizeof(int));
    stats_t st = {0, 0, 0, 0, 0};
    int nvalid = 0;
    for (int k = 0; k < np; k++) if (nw_hfits(c, p[k].m, p[k].n)) nvalid++;
    while (fread(rec, 1, (size_t)rb, f) == (size_t)rb) {
        int tag = (int)nw_hget(rec, 0, 16);
        if (tag >= 0 && tag < np) { seen[tag] = 0; cnt[tag]++; }
        verify(c, p, np, rec, seen, &st);
    }
    fclose(f);
    int K = nvalid ? st.got / nvalid : 0, badcnt = 0;
    for (int k = 0; k < np; k++)
        if (nw_hfits(c, p[k].m, p[k].n) && cnt[k] != K) { if (badcnt++ < 5) printf("tag %d seen %d times, want %d\n", k, cnt[k], K); }
    printf("checkx: %d records, %d pairs x K=%d, score mismatches %d, path mismatches %d, tag errors %d, tags with wrong count %d\n",
           st.got, nvalid, K, st.score_bad, st.path_bad, st.tag_bad, badcnt);
    int ok = K > 0 && st.got == K * nvalid && !st.score_bad && !st.path_bad && !st.tag_bad && !badcnt;
    printf(ok ? "PASS\n" : "FAIL\n");
    return ok ? 0 : 1;
}

int main(int argc, char **argv)
{
    if (argc < 9) {
        fprintf(stderr, "usage: %s gen|genbin|check|checkbin|checkbinx P MAXN MAXS OB WB vectors.txt file\n", argv[0]);
        return 2;
    }
    nw_hcfg c;
    nw_hcfg_init(&c, atoi(argv[2]), atoi(argv[3]), atoi(argv[4]), atoi(argv[5]), atoi(argv[6]));
    if (!strcmp(argv[1], "gen")) return cmd_gen(&c, argv[7], argv[8]);
    if (!strcmp(argv[1], "genbin")) return cmd_genbin(&c, argv[7], argv[8]);
    if (!strcmp(argv[1], "check")) return cmd_check(&c, argv[7], argv[8]);
    if (!strcmp(argv[1], "checkbin")) return cmd_checkbin(&c, argv[7], argv[8]);
    if (!strcmp(argv[1], "checkbinx")) return cmd_checkbinx(&c, argv[7], argv[8]);
    return 2;
}
