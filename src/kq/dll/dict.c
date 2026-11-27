/* 英文 → 日本語（EUC-JP）の辞書。KQJP\*.dat をすべて読む
   形式: "KQJD" u32 件数, 件数 x { u16 英文長, u16 訳長, 英文, 0, 訳, 0 } */
#include "kqjp.h"
#include <stdlib.h>
#include <string.h>

void *kq_read_file(const char *path, DWORD *size);

static DictEnt *g_ent;
static int g_n, g_cap;
static int *g_tab;
static unsigned g_tabsize;

static unsigned hash(const unsigned char *s, int len)
{
    unsigned h = 2166136261u;
    int i;
    for (i = 0; i < len; i++) { h ^= s[i]; h *= 16777619u; }
    return h;
}

static void add(const unsigned char *en, int enlen, const unsigned char *ja, int jalen)
{
    if (g_n == g_cap) {
        g_cap = g_cap ? g_cap * 2 : 4096;
        g_ent = (DictEnt *)realloc(g_ent, g_cap * sizeof(DictEnt));
    }
    g_ent[g_n].en = en; g_ent[g_n].enlen = enlen;
    g_ent[g_n].ja = ja; g_ent[g_n].jalen = jalen;
    g_n++;
}

static int load(const char *path)
{
    DWORD sz;
    unsigned char *d = (unsigned char *)kq_read_file(path, &sz);
    unsigned n, i, p = 8;
    if (!d) return 0;
    if (sz < 8 || memcmp(d, "KQJD", 4)) { free(d); return 0; }
    n = *(unsigned *)(d + 4);
    for (i = 0; i < n && p + 4 <= sz; i++) {
        int el = d[p] | (d[p + 1] << 8), jl = d[p + 2] | (d[p + 3] << 8);
        p += 4;
        if (p + el + jl + 2 > sz) break;
        add(d + p, el, d + p + el + 1, jl);
        p += el + 1 + jl + 1;
    }
    return 1;
}

int dict_load_dir(const char *dir)
{
    char pat[MAX_PATH], p[MAX_PATH];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    int i;
    lstrcpyA(pat, dir); lstrcatA(pat, "*.dat");
    h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        lstrcpyA(p, dir); lstrcatA(p, fd.cFileName);
        load(p);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    if (!g_n) return 0;
    g_tabsize = 1;
    while (g_tabsize < (unsigned)g_n * 2) g_tabsize <<= 1;
    g_tab = (int *)malloc(g_tabsize * sizeof(int));
    memset(g_tab, 0xff, g_tabsize * sizeof(int));
    for (i = 0; i < g_n; i++) {
        unsigned k = hash(g_ent[i].en, g_ent[i].enlen) & (g_tabsize - 1);
        int dup = 0;
        while (g_tab[k] >= 0) {
            DictEnt *e = &g_ent[g_tab[k]];
            if (e->enlen == g_ent[i].enlen && !memcmp(e->en, g_ent[i].en, e->enlen)) { dup = 1; break; }
            k = (k + 1) & (g_tabsize - 1);
        }
        if (!dup) g_tab[k] = i;   /* 先に読んだものを優先 */
    }
    return g_n;
}

const DictEnt *dict_find(const unsigned char *s, int len)
{
    unsigned k;
    if (!g_tab) return NULL;
    k = hash(s, len) & (g_tabsize - 1);
    while (g_tab[k] >= 0) {
        DictEnt *e = &g_ent[g_tab[k]];
        if (e->enlen == len && !memcmp(e->en, s, len)) return e;
        k = (k + 1) & (g_tabsize - 1);
    }
    return NULL;
}

int dict_count(void) { return g_n; }

int dict_index(int i, const DictEnt **e)
{
    if (i < 0 || i >= g_n) return 0;
    *e = &g_ent[i];
    return 1;
}
