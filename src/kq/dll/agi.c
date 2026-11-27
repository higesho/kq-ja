/* AGI（King's Quest 1〜3）: ScummVM 2.0.0（GOG 同梱, md5 c939f50f...）の TextMgr / GfxFont を横取りする
   - stringPrintf: 書式を広げる前の英文を辞書で訳に替える
   - stringWordWrap: 訳（EUC）なら 2 バイトを 1 桁として折り返す（禁則つき）
   - displayText: 辞書で替える（品物名・メニューなど printf を通らない文）、EUC を 0x80〜0xFF の仮の字へ置き換え、
                  その字の場所へ 16x16 の字形を書き込む
   - GfxFont::init: 8x8 の字を 16x16 に広げて高解像度（640x400）の表示にする */
#include "kqjp.h"
#include <string.h>
#include <stdlib.h>

#define BASE      0x400000
#define A_PRINTF  0x549244
#define A_WRAP    0x5490cc
#define A_DISP    0x548948
#define A_FINIT   0x55112c

#define HEIGHT_MAX 20

typedef char *(__fastcall *PrintfFn)(void *, void *, const char *);
typedef char *(__fastcall *WrapFn)(void *, void *, const char *, int, short *, short *);
typedef void (__fastcall *DispFn)(void *, void *, const char *, int);
typedef void (__fastcall *FInitFn)(void *, void *);

static PrintfFn o_printf;
static WrapFn o_wrap;
static DispFn o_disp;
static FInitFn o_finit;

static unsigned char *g_fb;          /* 使用中の字形（256 字 x 32 バイト） */

/* ---- 仮の字の割り当て ---- */
static unsigned short g_slot_code[128];
static unsigned g_slot_stamp[128];
static unsigned g_serial = 1;

static int glyph_index(unsigned char b1, unsigned char b2)
{
    if (b1 < 0xA1 || b1 > 0xFE || b2 < 0xA1 || b2 > 0xFE) return -1;
    return (b1 - 0xA1) * 94 + (b2 - 0xA1);
}

static int slot_for(unsigned char b1, unsigned char b2)
{
    unsigned short code = (unsigned short)((b1 << 8) | b2);
    int i, best = -1;
    unsigned bs = 0xffffffff;
    int gi;
    for (i = 0; i < 128; i++) {
        if (g_slot_code[i] == code) { g_slot_stamp[i] = g_serial; return 0x80 + i; }
    }
    for (i = 0; i < 128; i++) {
        if (g_slot_stamp[i] == g_serial) continue;   /* 同じ文の中で使っている */
        if (!g_slot_code[i]) { best = i; break; }
        if (g_slot_stamp[i] < bs) { bs = g_slot_stamp[i]; best = i; }
    }
    if (best < 0) return '?';
    gi = glyph_index(b1, b2);
    if (gi < 0) return '?';
    g_slot_code[best] = code;
    g_slot_stamp[best] = g_serial;
    memcpy(g_fb + (0x80 + best) * 32, g_font16 + gi * 32, 32);
    return 0x80 + best;
}

static int has_euc(const unsigned char *s)
{
    for (; *s; s++) if (IS_EUC1(s[0]) && IS_EUC1(s[1])) return 1;
    return 0;
}

/* 表示上の桁数 */
static int cells(const unsigned char *s, int len)
{
    int n = 0, i = 0;
    while (i < len) {
        if (IS_EUC1(s[i]) && i + 1 < len && IS_EUC1(s[i + 1])) i += 2; else i++;
        n++;
    }
    return n;
}

/* ---- stringPrintf ---- */
static char *__fastcall hk_printf(void *self, void *edx, const char *t)
{
    if (t && *t) {
        const DictEnt *e;
        menu_seen(t);
        e = dict_find((const unsigned char *)t, (int)strlen(t));
        if (e) t = (const char *)e->ja;
    }
    return o_printf(self, edx, t);
}

/* ---- stringWordWrap ---- */
static const char KIN_HEAD[] =
    "\xA1\xA2\xA1\xA3\xA1\xA4\xA1\xA5\xA1\xA6\xA1\xA7\xA1\xA8\xA1\xA9\xA1\xAA\xA1\xBC\xA1\xD7\xA1\xD9\xA1\xCB\xA1\xDB"
    "\xA1\xCD\xA1\xC4\xA1\xC5\xA4\xA1\xA4\xA3\xA4\xA5\xA4\xA7\xA4\xA9\xA4\xC3\xA4\xE3\xA4\xE5\xA4\xE7\xA4\xEE\xA5\xA1"
    "\xA5\xA3\xA5\xA5\xA5\xA7\xA5\xA9\xA5\xC3\xA5\xE3\xA5\xE5\xA5\xE7\xA5\xEE\xA5\xF5\xA5\xF6\xA1\xB9\xA1\xC1\xA1\xC7"
    "\xA1\xC9";
static const char KIN_TAIL[] = "\xA1\xD6\xA1\xD8\xA1\xCA\xA1\xDA\xA1\xCC\xA1\xC6\xA1\xC8";

static int in_list(const char *list, const unsigned char *a)
{
    const unsigned char *p = (const unsigned char *)list;
    for (; *p; p += 2) if (p[0] == a[0] && p[1] == a[1]) return 1;
    return 0;
}

typedef struct { int pos, len, w, type; } Atom;   /* type: 0=空白 1=全角 2=半角の語 */

static int atom_head_ng(const unsigned char *t, const Atom *a)
{
    if (a->type == 1) return in_list(KIN_HEAD, t + a->pos);
    if (a->type == 2) { unsigned char c = t[a->pos]; return c == '.' || c == ',' || c == '!' || c == '?' || c == ')' || c == ':' || c == ';'; }
    return 0;
}
static int atom_tail_ng(const unsigned char *t, const Atom *a)
{
    if (a->type == 1) return in_list(KIN_TAIL, t + a->pos);
    if (a->type == 2 && a->len == 1) return t[a->pos] == '(' || t[a->pos] == '"';
    return 0;
}

static char g_wrapbuf[2000];

static char *__fastcall hk_wrap(void *self, void *edx, const char *text, int maxw_i, short *pw, short *ph)
{
    const unsigned char *t = (const unsigned char *)text;
    short maxw = (short)maxw_i;
    static Atom line[400], carry[400];
    int nl = 0, nc = 0, lw = 0;
    int out = 0, boxw = 0, boxh = 0, i = 0, auto_break = 0, done = 0;
    int any = 0;

    if (!text || !has_euc(t) || maxw <= 0) return o_wrap(self, edx, text, maxw_i, pw, ph);

#define EMIT_LINE() do { \
        int k_, e_ = nl; \
        while (e_ > 0 && line[e_ - 1].type == 0) e_--; \
        { int w_ = 0; for (k_ = 0; k_ < e_; k_++) { \
            if (out + line[k_].len < (int)sizeof g_wrapbuf - 2) { memcpy(g_wrapbuf + out, t + line[k_].pos, line[k_].len); out += line[k_].len; } \
            w_ += line[k_].w; } \
          if (w_ > boxw) boxw = w_; } \
        boxh++; nl = 0; lw = 0; \
    } while (0)

    while (t[i] && !done) {
        Atom a;
        any = 1;
        if (t[i] == '\n') {
            EMIT_LINE();
            if (boxh >= HEIGHT_MAX) { done = 1; break; }
            g_wrapbuf[out++] = '\n';
            auto_break = 0;
            i++;
            continue;
        }
        a.pos = i;
        if (t[i] == ' ') { a.type = 0; a.len = 1; a.w = 1; i++; }
        else if (IS_EUC1(t[i]) && IS_EUC1(t[i + 1])) { a.type = 1; a.len = 2; a.w = 1; i += 2; }
        else {
            a.type = 2;
            while (t[i] && t[i] != ' ' && t[i] != '\n' && !(IS_EUC1(t[i]) && IS_EUC1(t[i + 1]))) i++;
            a.len = i - a.pos; a.w = a.len;
        }
        if (nl == 0 && auto_break && a.type == 0) continue;   /* 折り返した行の頭の空白は捨てる */

        /* 長すぎる半角の語は切る */
        while (a.type == 2 && a.w > maxw) {
            Atom b = a;
            int room = maxw - lw;
            if (room <= 0) {
                EMIT_LINE(); if (boxh >= HEIGHT_MAX) { done = 1; break; }
                g_wrapbuf[out++] = '\n'; auto_break = 1; room = maxw;
            }
            b.len = b.w = room;
            line[nl++] = b; lw += b.w;
            a.pos += room; a.len -= room; a.w -= room;
            EMIT_LINE(); if (boxh >= HEIGHT_MAX) { done = 1; break; }
            g_wrapbuf[out++] = '\n'; auto_break = 1;
        }
        if (done) break;
        if (a.len == 0) continue;

        if (lw + a.w > maxw) {
            if (a.type == 0) {   /* 空白で行が満ちた */
                EMIT_LINE(); if (boxh >= HEIGHT_MAX) { done = 1; break; }
                g_wrapbuf[out++] = '\n'; auto_break = 1;
                continue;
            }
            nc = 0;
            if (nl >= 2 && atom_head_ng(t, &a) && line[nl - 1].type != 0) {
                carry[nc++] = line[--nl];      /* 追い出し */
            } else if (nl >= 2 && atom_tail_ng(t, &line[nl - 1])) {
                carry[nc++] = line[--nl];
            }
            EMIT_LINE(); if (boxh >= HEIGHT_MAX) { done = 1; break; }
            g_wrapbuf[out++] = '\n'; auto_break = 1;
            { int k; for (k = 0; k < nc; k++) { line[nl++] = carry[k]; lw += carry[k].w; } }
        }
        if (nl < 400) { line[nl++] = a; lw += a.w; }
    }
    if (!done && any) EMIT_LINE();
    g_wrapbuf[out] = 0;
#undef EMIT_LINE
    if (pw) *pw = (short)boxw;
    if (ph) *ph = (short)boxh;
    return g_wrapbuf;
}

/* ---- displayText ---- */
static void conv(const unsigned char *s, unsigned char *o, int cap)
{
    int n = 0;
    g_serial++;
    while (*s && n < cap - 1) {
        if (IS_EUC1(s[0]) && IS_EUC1(s[1])) {
            o[n++] = (unsigned char)(g_fb ? slot_for(s[0], s[1]) : '?');
            s += 2;
        } else if (*s >= 0x80) {
            o[n++] = ' ';        /* 0xFF など（原文の空白代わり）。0x80〜0xFF は仮の字に使うので空白で描く */
            s++;
        } else {
            o[n++] = *s++;
        }
    }
    o[n] = 0;
}

static int has_high(const unsigned char *s)
{
    for (; *s; s++) if (*s >= 0x80) return 1;
    return 0;
}

static void __fastcall hk_disp(void *self, void *edx, const char *text, int dis)
{
    static unsigned char pad[1024], buf[1024];
    const unsigned char *s = (const unsigned char *)text;
    if (s && *s) {
        int len = (int)strlen(text);
        if (!has_euc(s) && len < 1000) {
            const DictEnt *e;
            menu_seen(text);
            e = dict_find(s, len);
            if (e) {
                if (!strchr(text, '\n')) {
                    /* 英文と同じ桁数にそろえる（メニューや品物の並びを崩さない） */
                    int i = 0, n = 0, c = 0;
                    while (i < e->jalen && c < len) {
                        int l = (IS_EUC1(e->ja[i]) && i + 1 < e->jalen) ? 2 : 1;
                        memcpy(pad + n, e->ja + i, l); n += l; i += l; c++;
                    }
                    while (c < len) { pad[n++] = ' '; c++; }
                    pad[n] = 0;
                    s = pad;
                } else {
                    s = e->ja;
                }
            }
        }
        if (g_fb && has_high(s)) {
            conv(s, buf, sizeof buf);
            s = buf;
        }
    }
    o_disp(self, edx, (const char *)s, dis);
}

/* ---- GfxFont::init ---- */
typedef void *(__cdecl *CallocFn)(size_t, size_t);
typedef void (__cdecl *FreeFn)(void *);

static void __fastcall hk_finit(void *self, void *edx)
{
    unsigned char *f = (unsigned char *)self;
    const unsigned char *old;
    unsigned char *nb;
    HMODULE crt = GetModuleHandleA("msvcrt.dll");
    CallocFn ccalloc = crt ? (CallocFn)GetProcAddress(crt, "calloc") : NULL;
    FreeFn cfree = crt ? (FreeFn)GetProcAddress(crt, "free") : NULL;
    int c, y, x;

    o_finit(self, edx);
    old = *(const unsigned char **)(f + 4);
    if (!old || !ccalloc) return;
    nb = (unsigned char *)ccalloc(256, 32);
    if (!nb) return;
    if (f[0x0c]) {
        memcpy(nb, old, 128 * 32);          /* 既に高解像度の字（hgc_font） */
    } else {
        for (c = 0; c < 128; c++) {
            for (y = 0; y < 8; y++) {
                unsigned b = old[c * 8 + y], w = 0;
                for (x = 0; x < 8; x++) if (b & (0x80 >> x)) w |= 0xC000 >> (x * 2);
                nb[c * 32 + y * 4 + 0] = nb[c * 32 + y * 4 + 2] = (unsigned char)(w >> 8);
                nb[c * 32 + y * 4 + 1] = nb[c * 32 + y * 4 + 3] = (unsigned char)w;
            }
        }
    }
    if (*(void **)(f + 8) && cfree) cfree(*(void **)(f + 8));
    *(unsigned char **)(f + 4) = nb;
    *(unsigned char **)(f + 8) = nb;
    f[0x0c] = 1;
    g_fb = nb;
    memset(g_slot_code, 0, sizeof g_slot_code);
    memset(g_slot_stamp, 0, sizeof g_slot_stamp);
    klog("font: hires %p", nb);
}

int agi_init(void)
{
    DWORD d = (DWORD)GetModuleHandleA(NULL) - BASE;
    if (!bytes_match(A_PRINTF + d, "55 89 e5 57 56 53 8d 55 d0 89 ce 8d 7d b8 83 ec 6c") ||
        !bytes_match(A_WRAP + d,   "55 89 e5 57 56 53 31 db 83 ec 0c 8b 45 0c") ||
        !bytes_match(A_DISP + d,   "55 89 e5 57 56 53 89 ce 83 ec 1c 0f b6 7d 0c") ||
        !bytes_match(A_FINIT + d,  "55 89 e5 57 56 53 8d 7d a8 8d 45 d0 89 cb")) {
        klog("AGI: unknown scummvm.exe");
        return 0;
    }
    o_printf = (PrintfFn)hook_install(A_PRINTF + d, (void *)hk_printf, 5);
    o_wrap = (WrapFn)hook_install(A_WRAP + d, (void *)hk_wrap, 5);
    o_disp = (DispFn)hook_install(A_DISP + d, (void *)hk_disp, 5);
    o_finit = (FInitFn)hook_install(A_FINIT + d, (void *)hk_finit, 5);
    menu_agi_init(d);
    return o_printf && o_wrap && o_disp && o_finit;
}
