#include "../nw_core.h"

static const nw_params wrap_prm = {2, 1, 3, 1};

int nw_ref_align(const char *q, int m, const char *r, int n, unsigned char *tb)
{
    return nw_align(&wrap_prm, q, m, r, n, tb, NULL, NULL, NULL, NULL);
}

void nw_ref_random(char *s, int len)
{
    nw_random_seq(s, len);
}

int nw_ref_mutate(const char *src, int len, char *dst)
{
    return nw_mutate(src, len, dst, 10, 6);
}

unsigned long long nw_ref_rng(void)
{
    return nw_rng();
}
