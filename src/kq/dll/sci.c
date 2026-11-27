/* SCI16（King's Quest 4〜6）: ScummVM 2.0.0 の GfxFontFromResource の仮想関数表と GfxText16 を横取りする
   - 訳は Shift_JIS。ScummVM が PC-98 日本語版のために持っている 2 バイト文字の処理（折り返し・禁則・幅）をそのまま使う
   - isDoubleByte / getCharWidth / draw を差し替え、漢字は 640x400（など）の表示面へ 16x16 で直接描く
   - 画面初期化の「日本語版なら 640x400」の分岐を常に通す（KQ6 は元から 640x440 なのでそのまま）
   - Size / Box: 英文を辞書で訳に替える（%d %s を含む文は型で照合） */
#include "kqjp.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#define BASE        0x400000
#define A_VTABLE    0x1ad7fa4     /* GfxFontFromResource の仮想関数表 */
#define A_ISDBL     0x145d314     /* GfxFont::isDoubleByte（常に false） */
#define A_CHARW     0xc578ac
#define A_DRAW      0xc57cd6
#define A_SCRJP     0xc64985      /* cmp eax,0Fh ; jne（JA_JPN でなければ飛ぶ） */
#define A_SIZE      0xc66f04
#define A_BOX       0xc67404
#define A_STATUS    0xc596a6      /* GfxMenu::kernelDrawStatus(const char *, int16, int16) */
#define A_SPLIT     0xc4ca52      /* SciEngine::strSplitLanguage */
#define A_INVERT    0xc5b85e      /* GfxPaint16::invertRect */
#define A_LONGEST_OVF 0xc66c64    /* GfxText16::GetLongest: 枠を越える最後の漢字を足す分岐（cmp edx,eax; jle） */

typedef unsigned char (__fastcall *CharWFn)(void *, void *, unsigned);
typedef void (__fastcall *DrawFn)(void *, void *, unsigned, int, int, int, int);
typedef short (__fastcall *SizeFn)(void *, void *, void *, const char *, int, int, int);
typedef void (__fastcall *BoxFn)(void *, void *, const char *, int, int, void *, int, int);

static CharWFn o_charw;
static DrawFn o_draw;
static SizeFn o_size;
static BoxFn o_box;

unsigned char *g_scr;   /* GfxScreen（字を描いた時に覚える） */
#define IS_SJIS1(c) (((c) >= 0x81 && (c) <= 0x9F) || ((c) >= 0xE0 && (c) <= 0xEF))

int sjis_index(unsigned s1, unsigned s2)
{
    int j1, j2;
    if (!IS_SJIS1(s1) || s2 < 0x40 || s2 == 0x7F || s2 > 0xFC) return -1;
    j1 = (s1 <= 0x9F ? s1 - 0x70 : s1 - 0xB0) << 1;
    if (s2 >= 0x9F) { j2 = s2 - 0x7E; }
    else { j1 -= 1; j2 = s2 - (s2 >= 0x80 ? 0x20 : 0x1F); }
    if (j1 < 0x21 || j1 > 0x7E || j2 < 0x21 || j2 > 0x7E) return -1;
    return (j1 - 0x21) * 94 + (j2 - 0x21);
}

/* ---- フォントの仮想関数 ----
   状態行（GfxText16::DrawStatus）は 1 バイトずつ getCharWidth → draw を呼ぶので、
   先頭バイトを覚えておき、次のバイトで 2 バイト文字として描く */
static int g_st;          /* 0: 通常 1: 先頭の幅を返した 2: 先頭を描いた（次は 2 バイト目） 3: 2 バイト目の幅を返した */
static unsigned g_lead;

static int __fastcall hk_isdbl(void *self, void *edx, unsigned chr)
{
    (void)self; (void)edx;
    return IS_SJIS1(chr & 0xFF);
}

static unsigned char __fastcall hk_charw(void *self, void *edx, unsigned chr)
{
    g_scr = *(unsigned char **)((unsigned char *)self + 8);
    chr &= 0xFFFF;
    if (chr > 0xFF) { g_st = 0; return 8; }
    if (g_st == 2) { g_st = 3; return 8; }
    if (IS_SJIS1(chr)) { g_st = 1; g_lead = chr; return 0; }
    g_st = 0;
    return o_charw(self, edx, chr);
}

static void draw_kanji(void *self, unsigned chr, int top, int left, int color);

static void __fastcall hk_draw(void *self, void *edx, unsigned chr, int top, int left, int color, int greyed)
{
    chr &= 0xFFFF;
    if (chr <= 0xFF) {
        if (g_st == 1 && chr == g_lead) { g_st = 2; return; }
        if (g_st == 3) { g_st = 0; draw_kanji(self, g_lead | (chr << 8), top, left, color); return; }
        g_st = 0;
        o_draw(self, edx, chr, top, left, color, greyed);
        return;
    }
    g_st = 0;
    draw_kanji(self, chr, top, left, color);
}

static void draw_kanji(void *self, unsigned chr, int top, int left, int color)
{
    unsigned char *scr;
    unsigned char *disp, *vis;
    int mode, dw, dh, w, h, gi, y, x, hy0, hx0;
    const unsigned char *g;
    top = (short)top; left = (short)left;
    gi = sjis_index(chr & 0xFF, chr >> 8);
    if (gi < 0) return;
    g = g_font16 + gi * 32;
    scr = *(unsigned char **)((unsigned char *)self + 8);
    g_scr = scr;
    mode = *(int *)(scr + 0x238);
    dw = *(unsigned short *)(scr + 0x14);
    dh = *(unsigned short *)(scr + 0x16);
    w = *(unsigned short *)(scr + 0x08);
    h = *(unsigned short *)(scr + 0x0a);
    disp = *(unsigned char **)(scr + 0x22c);
    vis = *(unsigned char **)(scr + 0x220);
    if (mode == 0) {
        /* 高解像度でない時: 2x2 を 1 点にまとめて 8x8 で描く */
        for (y = 0; y < 8; y++) for (x = 0; x < 8; x++) {
            int yy = top + y, xx = left + x, b = 0, a, c;
            for (a = 0; a < 2; a++) for (c = 0; c < 2; c++) {
                int gy = y * 2 + a, gx = x * 2 + c;
                if (g[gy * 2 + (gx >> 3)] & (0x80 >> (gx & 7))) b = 1;
            }
            if (b && yy >= 0 && yy < h && xx >= 0 && xx < w) {
                vis[yy * w + xx] = (unsigned char)color;
                disp[yy * dw + xx] = (unsigned char)color;
            }
        }
        return;
    }
    switch (mode) {
    case 3: hy0 = top * 11 / 5; break;   /* 640x440 */
    case 4: hy0 = top * 12 / 5; break;   /* 640x480 */
    case 1: hy0 = top * 3 / 2; break;    /* 480x300 */
    default: hy0 = top * 2; break;       /* 640x400 */
    }
    hx0 = (mode == 1) ? left * 3 / 2 : left * 2;
    for (y = 0; y < 16; y++) {
        int yy = hy0 + y;
        if (yy < 0 || yy >= dh) continue;
        for (x = 0; x < 16; x++) {
            int xx = hx0 + x;
            if (xx < 0 || xx >= dw) continue;
            if (g[y * 2 + (x >> 3)] & (0x80 >> (x & 7))) disp[yy * dw + xx] = (unsigned char)color;
        }
    }
}

/* ---- 文の差し替え ---- */
typedef struct { const DictEnt *e; } Pat;
static Pat *g_pat;
static int g_npat;

static void collect_patterns(void);

/* fmt（英文の書式）が s に合えば、引数を args に取り出す */
static int match_fmt(const unsigned char *f, int flen, const char *s, char args[][128], int *nargs)
{
    int i = 0, n = 0;
    while (i < flen) {
        if (f[i] == '%' && i + 1 < flen && f[i + 1] != '%') {
            int j = i + 1;
            const char *st = s;
            while (j < flen && (f[j] == '-' || (f[j] >= '0' && f[j] <= '9'))) j++;
            if (j >= flen) return 0;
            if (f[j] == 'd' || f[j] == 'u') {
                if (*s == '-') s++;
                while (*s == ' ') s++;
                if (!(*s >= '0' && *s <= '9')) return 0;
                while (*s >= '0' && *s <= '9') s++;
            } else if (f[j] == 's') {
                /* 次の書式外の文字まで（なければ最後まで） */
                const unsigned char *lit = f + j + 1;
                int ll = 0;
                while (j + 1 + ll < flen && lit[ll] != '%') ll++;
                if (ll == 0) s += strlen(s);
                else {
                    const char *p, *best = NULL;
                    for (p = s; *p; p++)
                        if (!strncmp(p, (const char *)lit, ll)) { best = p; break; }
                    if (!best) return 0;
                    s = best;
                }
            } else if (f[j] == 'c') {
                if (!*s) return 0;
                s++;
            } else return 0;
            if (n < 8) {
                int l = (int)(s - st); if (l > 127) l = 127;
                memcpy(args[n], st, l); args[n][l] = 0; n++;
            }
            i = j + 1;
        } else {
            if (f[i] == '%') i++;   /* %% */
            if (*s != (char)f[i]) return 0;
            s++; i++;
        }
    }
    *nargs = n;
    return *s == 0;
}

static const char *subst(const char *t, char *buf, int cap)
{
    const DictEnt *e;
    int i;
    if (!t || !*t) return t;
    e = dict_find((const unsigned char *)t, (int)strlen(t));
    if (e) return (const char *)e->ja;
    if (!g_pat) collect_patterns();
    for (i = 0; i < g_npat; i++) {
        char args[8][128];
        int na = 0;
        const DictEnt *p = g_pat[i].e;
        if (match_fmt(p->en, p->enlen, t, args, &na)) {
            /* 訳の書式に引数を順に入れる */
            const unsigned char *j = p->ja;
            int o = 0, k = 0, q = 0;
            while (q < p->jalen && o < cap - 1) {
                if (j[q] == '%' && q + 1 < p->jalen && j[q + 1] != '%') {
                    int r = q + 1;
                    while (r < p->jalen && (j[r] == '-' || (j[r] >= '0' && j[r] <= '9'))) r++;
                    if (k < na) {
                        /* 差し込む文字列も訳があれば訳で */
                        const char *a = args[k];
                        int l = (int)strlen(a);
                        const DictEnt *ae = (j[r] == 's' && l) ? dict_find((const unsigned char *)a, l) : NULL;
                        if (ae) { a = (const char *)ae->ja; l = ae->jalen; }
                        if (o + l < cap - 1) { memcpy(buf + o, a, l); o += l; }
                    }
                    k++; q = r + 1;
                } else {
                    if (j[q] == '%') q++;
                    buf[o++] = j[q++];
                }
            }
            buf[o] = 0;
            return buf;
        }
    }
    return t;
}

int dict_index(int i, const DictEnt **e);

static void collect_patterns(void)
{
    int n = dict_count(), i;
    g_pat = (Pat *)calloc(n + 1, sizeof(Pat));
    for (i = 0; i < n; i++) {
        const DictEnt *e;
        dict_index(i, &e);
        if (memchr(e->en, '%', e->enlen)) g_pat[g_npat++].e = e;
    }
}

static short __fastcall hk_size(void *self, void *edx, void *rect, const char *text, int split, int font, int maxw)
{
    static char buf[2048];
#ifdef KQJP_TEST
    {
        static char last[128];
        if (text && *text && strncmp(last, text, 120)) {
            strncpy(last, text, 120); last[120] = 0;
            klog("size [%.100s]", text);
        }
    }
#endif
    return o_size(self, edx, rect, subst(text, buf, sizeof buf), split, font, maxw);
}

static void __fastcall hk_box(void *self, void *edx, const char *text, int split, int show, void *rect, int align, int font)
{
    static char buf[2048];
    menu_seen(text);
    o_box(self, edx, subst(text, buf, sizeof buf), split, show, rect, align, font);
}

typedef void (__fastcall *StatusFn)(void *, void *, const char *, int, int);
static StatusFn o_status;

static void __fastcall hk_status(void *self, void *edx, const char *text, int pen, int back)
{
    static char buf[512];
#ifdef KQJP_TEST
    {
        static char last[256];
        if (text && strncmp(last, text, 255)) {
            char hx[800]; int i, o = 0;
            strncpy(last, text, 255);
            for (i = 0; text[i] && o < 790; i++) o += sprintf(hx + o, "%02x", (unsigned char)text[i]);
            klog("status [%s] %s", text, hx);
        }
    }
#endif
    g_st = 0;
    o_status(self, edx, subst(text, buf, sizeof buf), pen, back);
    g_st = 0;
}

/* SciEngine::strSplitLanguage(const char *str, uint16 *splitter, const char *sep)
   入口で [esp+4]=this, [esp+8]=str（戻り値の置き場は ecx）。str を訳に差し替えて元へ */
static void *o_split;
static const char *__cdecl split_subst(const char *s)
{
    sub_vt();
    static char bufs[4][1024];
    static int k;
    char *b = bufs[k++ & 3];
    const char *r;
    menu_seen(s);
    r = subst(s, b, sizeof bufs[0]);
#ifdef KQJP_TEST
    if (r == s && s && *s) {
        static char last[128];
        if (strncmp(last, s, 120)) {
            strncpy(last, s, 120); last[120] = 0;
            klog("miss [%.160s]", s);
        }
    }
#endif
    return r;
}

__declspec(naked) static void hk_split(void)
{
    __asm {
        pushad
        mov eax, [esp + 40]
        push eax
        call split_subst
        add esp, 4
        mov [esp + 40], eax
        popad
        jmp dword ptr [o_split]
    }
}

/* GfxPaint16::invertRect(const Rect &) — 反転は低解像度の面から表示面を描き直すので、
   表示面にだけある漢字が消える。前後を比べ、変わった点の表示面を 1 点ずつ反転し直す */
typedef void (__fastcall *InvFn)(void *, void *, void *);
static InvFn o_invert;

static int map_y(int mode, int y)
{
    switch (mode) {
    case 3: return y * 11 / 5;
    case 4: return y * 12 / 5;
    case 1: return y * 3 / 2;
    default: return y * 2;
    }
}

static void __fastcall hk_invert(void *self, void *edx, void *rect)
{
    static unsigned char *sv, *sd;
    static int svn, sdn;
    unsigned char *scr = g_scr, *port, *vis, *disp;
    int mode, w, h, dw, dh, x, y, pen, back;
    if (!scr || (mode = *(int *)(scr + 0x238)) == 0) { o_invert(self, edx, rect); return; }
    w = *(unsigned short *)(scr + 0x08);
    h = *(unsigned short *)(scr + 0x0a);
    dw = *(unsigned short *)(scr + 0x14);
    dh = *(unsigned short *)(scr + 0x16);
    vis = *(unsigned char **)(scr + 0x220);
    disp = *(unsigned char **)(scr + 0x22c);
    port = *(unsigned char **)(*(unsigned char **)((unsigned char *)self + 0x14) + 0x28);
    pen = port[0x1a]; back = port[0x1c];
    if (svn < w * h) { free(sv); sv = (unsigned char *)malloc(w * h); svn = w * h; }
    if (sdn < dw * dh) { free(sd); sd = (unsigned char *)malloc(dw * dh); sdn = dw * dh; }
    if (!sv || !sd) { svn = sdn = 0; o_invert(self, edx, rect); return; }
    memcpy(sv, vis, w * h);
    memcpy(sd, disp, dw * dh);
    o_invert(self, edx, rect);
    for (y = 0; y < h; y++) {
        int y0 = map_y(mode, y), y1 = map_y(mode, y + 1);
        for (x = 0; x < w; x++) {
            int x0, x1, yy, xx;
            if (vis[y * w + x] == sv[y * w + x]) continue;
            x0 = (mode == 1) ? x * 3 / 2 : x * 2;
            x1 = (mode == 1) ? (x + 1) * 3 / 2 : x * 2 + 2;
            for (yy = y0; yy < y1 && yy < dh; yy++)
                for (xx = x0; xx < x1 && xx < dw; xx++) {
                    int o = sd[yy * dw + xx];
                    disp[yy * dw + xx] = (unsigned char)(o == pen ? back : o == back ? pen : o);
                }
        }
    }
}

/* ScriptPatcher::processScript(uint16 nr, SciSpan<byte> &data)（スクリプトを読み込んだ直後）
   KQ6 の語り（スクリプト 104・909）は、文の頭が A〜Z なら頭文字を飾り絵にして文の 1 字目をタブに替える。
   訳との照合は後（strSplit）なので英文が崩れて訳が当たらない。「'Z' >= 字」の 'Z' を 0 にして飾り絵を出さない */
#define A_PROCSCRIPT 0xc47330
#define A_SUBON      0xc20343
typedef void (__fastcall *ProcFn)(void *, void *, unsigned, void *);
static ProcFn o_proc;

static void __fastcall hk_proc(void *self, void *edx, unsigned nr, void *span)
{
    static const unsigned char sig[] = { 0x76, 0x43, 0x62, 0x04, 0xa5, 0x00, 0x39, 0x5a, 0x20, 0x30, 0x00, 0x00, 0x60, 0x35, 0x41, 0x20 };
    unsigned char *p;
    unsigned n, i, k;
    o_proc(self, edx, nr, span);
    p = *(unsigned char **)span;
    n = *(unsigned *)((unsigned char *)span + 4);
    if (!p || n < sizeof sig) return;
    for (i = 0; i + sizeof sig <= n; i++) {
        for (k = 0; k < sizeof sig; k++)
            if (k != 5 && k != 10 && p[i + k] != sig[k]) break;
        if (k == sizeof sig) {
            p[i + 7] = 0x00;
            klog("script %u: drop cap off at %u", nr & 0xFFFF, i);
        }
    }
}

static void patch_ptr(DWORD addr, void *v)
{
    DWORD old;
    VirtualProtect((void *)addr, 4, PAGE_READWRITE, &old);
    *(void **)addr = v;
    VirtualProtect((void *)addr, 4, old, &old);
}

int sci_init(const char *target)
{
    DWORD d = (DWORD)GetModuleHandleA(NULL) - BASE;
    DWORD *vt = (DWORD *)(A_VTABLE + d);
    if (_stricmp(target, "kq7") == 0) return sci32_init(d);   /* SCI32 は声の字幕だけ */
    if (vt[4] != A_ISDBL + d || vt[5] != A_CHARW + d || vt[6] != A_DRAW + d ||
        !bytes_match(A_SCRJP + d, "83 f8 0f 75 0e e8") ||
        !bytes_match(A_SIZE + d, "55 89 e5 57 56 53 89 ce 83 ec 7c") ||
        !bytes_match(A_BOX + d, "55 89 e5 57 56 53 89 cb 83 ec 6c")) {
        klog("SCI: unknown scummvm.exe");
        return 0;
    }
    o_charw = (CharWFn)(A_CHARW + d);
    o_draw = (DrawFn)(A_DRAW + d);
    patch_ptr((DWORD)&vt[4], (void *)hk_isdbl);
    patch_ptr((DWORD)&vt[5], (void *)hk_charw);
    patch_ptr((DWORD)&vt[6], (void *)hk_draw);
    if (_stricmp(target, "kq6") != 0) {
        DWORD old;
        BYTE *p = (BYTE *)(A_SCRJP + d);
        VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old);
        p[3] = 0x90; p[4] = 0x90;   /* jne を消す: 常に 640x400 へ */
        VirtualProtect(p, 5, old, &old);
        FlushInstructionCache(GetCurrentProcess(), p, 5);
    }
    o_size = (SizeFn)hook_install(A_SIZE + d, (void *)hk_size, 5);
    o_box = (BoxFn)hook_install(A_BOX + d, (void *)hk_box, 5);
    if (bytes_match(A_STATUS + d, "55 89 e5 57 56 53 89 cb 83 ec 5c 8b 49 08"))
        o_status = (StatusFn)hook_install(A_STATUS + d, (void *)hk_status, 5);
    if (bytes_match(A_SPLIT + d, "55 89 e5 57 56 53 81 ec 8c 00 00 00 8b 75 08"))
        o_split = hook_install(A_SPLIT + d, (void *)hk_split, 5);
    sub_init(d);
    if (menu_sci_init(d)) klog("menu: SCI ready");
    if (_stricmp(target, "kq6") == 0 && bytes_match(A_PROCSCRIPT + d, "55 89 e5 57 56 53 83 ec 7c 8b 45 08"))
        o_proc = (ProcFn)hook_install(A_PROCSCRIPT + d, (void *)hk_proc, 5);
    /* KQ6 CD: 設定の subtitles が無い（GOG の ini）と声だけになり訳が出ない。
       GuestAdditions::syncMessageTypeFromScummVMUsingDefaultStrategy の getBool("subtitles") の結果を常に真に（声と文字の両方） */
    if (_stricmp(target, "kq6") == 0 && bytes_match(A_SUBON + d, "52 52 89 f1 88 c3 e8")) {
        DWORD old;
        BYTE *q = (BYTE *)(A_SUBON + d + 4);
        VirtualProtect(q, 2, PAGE_EXECUTE_READWRITE, &old);
        q[0] = 0xB3; q[1] = 0x01;   /* mov bl, al → mov bl, 1 */
        VirtualProtect(q, 2, old, &old);
        FlushInstructionCache(GetCurrentProcess(), q, 2);
        klog("kq6: subtitles forced on");
    }
    /* PC-98 の決まりで、行の幅を越える漢字を 1 字だけ足す所を飛ばす（枠からはみ出して欠けるため） */
    if (bytes_match(A_LONGEST_OVF + d, "39 c2 7e 2c 8b 06")) {
        DWORD old;
        BYTE *q = (BYTE *)(A_LONGEST_OVF + d + 2);
        VirtualProtect(q, 1, PAGE_EXECUTE_READWRITE, &old);
        *q = 0xEB;
        VirtualProtect(q, 1, old, &old);
    }
    if (bytes_match(A_INVERT + d, "55 89 e5 56 53 89 cb 83 ec 20 8b 41 14 8b 40 28"))
        o_invert = (InvFn)hook_install(A_INVERT + d, (void *)hk_invert, 5);
    return o_size && o_box;
}
