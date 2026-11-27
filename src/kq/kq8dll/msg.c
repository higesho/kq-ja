/* 文（MSG）の日本語化: KQJP\kq8.dat の訳と、ゲームの英語の MSG から日本語の MSG を組み立てて
   KQJP\cache\NNNN.MSG（書けなければ %LOCALAPPDATA%\KQ8JP）に書き、ゲームにはそちらを読ませる。
   MSG（SCI の message 版 5）: 型 2 バイト（0f 00）、頭 10 バイト（版 u32、文の終わり-6 u16、後ろの表の数 u16、件数 u16）、
   11 バイトの項目（noun verb cond seq talker、文の位置 u16、残り 4）、文（0 終わり）、後ろの表（そのまま写す）
   kq8.dat: "KQ8J" 件数 u32、各項目 = MSG 番号 u16、noun verb cond seq、長さ u16、文（EUC-JP） */
#include <windows.h>
#include <stdlib.h>
#include <string.h>

void klog(const char *fmt, ...);
void *kq_read_file(const char *path, DWORD *size);
extern char g_dir[MAX_PATH];

typedef struct { unsigned short num; BYTE key[4]; unsigned short len; const BYTE *txt; } Ent;
static Ent *g_ent;
static int g_nent;
#define MAXDONE 64
static unsigned short g_done[MAXDONE];
static int g_ndone;

int msg_init(void)
{
    char p[MAX_PATH];
    DWORD sz = 0, n, i, o;
    BYTE *d;
    lstrcpyA(p, g_dir); lstrcatA(p, "kq8.dat");
    d = (BYTE *)kq_read_file(p, &sz);
    if (!d || sz < 8 || memcmp(d, "KQ8J", 4)) { klog("kq8.dat missing"); return 0; }
    n = *(DWORD *)(d + 4);
    g_ent = (Ent *)calloc(n, sizeof(Ent));
    if (!g_ent) return 0;
    for (i = 0, o = 8; i < n && o + 8 <= sz; i++) {
        Ent *e = &g_ent[i];
        e->num = *(unsigned short *)(d + o);
        memcpy(e->key, d + o + 2, 4);
        e->len = *(unsigned short *)(d + o + 6);
        e->txt = d + o + 8;
        o += 8 + e->len;
        if (o > sz) break;
        g_nent++;
    }
    klog("kq8.dat: %d lines", g_nent);
    return g_nent;
}

static const Ent *find(unsigned num, const BYTE *key)
{
    int i;
    for (i = 0; i < g_nent; i++)
        if (g_ent[i].num == num && !memcmp(g_ent[i].key, key, 4)) return &g_ent[i];
    return NULL;
}

/* 作った文などを置くフォルダ（末尾に \）。KQJP\cache に書けない時（Program Files など）は
   %LOCALAPPDATA%\KQ8JP に置く */
const char *cache_dir(void)
{
    static char dir[MAX_PATH];
    char t[MAX_PATH];
    HANDLE h;
    if (dir[0]) return dir;
    lstrcpyA(dir, g_dir); lstrcatA(dir, "cache");
    CreateDirectoryA(dir, NULL);
    lstrcatA(dir, "\\");
    lstrcpyA(t, dir); lstrcatA(t, "w.tmp");
    h = CreateFileA(t, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (h != INVALID_HANDLE_VALUE) { CloseHandle(h); return dir; }
    if (GetEnvironmentVariableA("LOCALAPPDATA", dir, MAX_PATH - 16) == 0) GetTempPathA(MAX_PATH - 16, dir);
    if (dir[lstrlenA(dir) - 1] != '\\') lstrcatA(dir, "\\");
    lstrcatA(dir, "KQ8JP");
    CreateDirectoryA(dir, NULL);
    lstrcatA(dir, "\\");
    klog("cache dir %s", dir);
    return dir;
}

static int find_any(unsigned num)
{
    int i;
    for (i = 0; i < g_nent; i++) if (g_ent[i].num == num) return 1;
    return 0;
}

/* 頭の演技の指示 "(...)"（続く空白も）の長さ。ゲームが読むので英文のまま残す */
static int prefix_len(const BYTE *s)
{
    int k = 0;
    while (s[k] == '(') {
        int j = k + 1;
        while (s[j] && s[j] != ')') j++;
        if (s[j] != ')') break;
        k = j + 1;
        while (s[k] == ' ') k++;
    }
    return k;
}

static int build(unsigned num, const BYTE *b, DWORD sz, const char *out)
{
    const BYTE *d = b + 2;
    unsigned cnt, end, k, base;
    BYTE *nb, *tab, *body;
    DWORD bl = 0, total;
    HANDLE h;
    DWORD wr;
    int rep = 0;
    if (sz < 12 || b[0] != 0x0f || b[1] != 0) return 0;
    cnt = *(unsigned short *)(d + 8);
    end = *(unsigned short *)(d + 4) + 6;
    base = 10 + cnt * 11;
    if (base > sz - 2 || end > sz - 2) return 0;
    nb = (BYTE *)malloc(sz * 4 + 0x10000);
    if (!nb) return 0;
    nb[0] = 0x0f; nb[1] = 0;
    memcpy(nb + 2, d, 10);
    tab = nb + 2 + 10;
    body = nb + 2 + base;
    for (k = 0; k < cnt; k++) {
        const BYTE *r = d + 10 + k * 11;
        unsigned off = *(unsigned short *)(r + 5);
        const BYTE *txt = d + off;
        int tl = (int)strlen((const char *)txt);
        const Ent *e = find(num, r);
        unsigned o = base + bl;
        if (o >= 0x10000) { free(nb); return 0; }
        memcpy(tab + k * 11, r, 11);
        *(unsigned short *)(tab + k * 11 + 5) = (unsigned short)o;
        if (e && e->len) {
            int pl = prefix_len(txt);
            memcpy(body + bl, txt, pl); bl += pl;
            memcpy(body + bl, e->txt, e->len); bl += e->len;
            rep++;
        } else {
            memcpy(body + bl, txt, tl); bl += tl;
        }
        body[bl++] = 0;
    }
    if (base + bl - 6 >= 0x10000) { free(nb); return 0; }
    *(unsigned short *)(nb + 2 + 4) = (unsigned short)(base + bl - 6);
    total = 2 + base + bl;
    memcpy(nb + total, d + end, sz - 2 - end);       /* 後ろの表 */
    total += sz - 2 - end;
    h = CreateFileA(out, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) { free(nb); return 0; }
    WriteFile(h, nb, total, &wr, NULL);
    CloseHandle(h);
    free(nb);
    klog("MSG %u: %d of %u lines", num, rep, cnt);
    return wr == total;
}

/* path: ゲームが開こうとした ...\English\NNNN.MSG。日本語の MSG を用意できたら out にその場所を入れて 1 */
int msg_make(const char *path, const char *basename, char *out)
{
    unsigned num = (unsigned)atoi(basename);
    int i;
    if (!g_nent || !find_any(num)) return 0;
    lstrcpyA(out, cache_dir()); lstrcatA(out, basename);
    for (i = 0; i < g_ndone; i++) if (g_done[i] == num) return 1;
    {
        DWORD sz;
        BYTE *b = (BYTE *)kq_read_file(path, &sz);
        int ok = b && build(num, b, sz, out);
        free(b);
        if (!ok) return 0;
    }
    if (g_ndone < MAXDONE) g_done[g_ndone++] = (unsigned short)num;
    return 1;
}
