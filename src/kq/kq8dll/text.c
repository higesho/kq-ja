/* KQ8 の文字: GFXFont::getCharInfo（0x4d8580）を横取りし、EUC の 2 バイト文字を自前の字形で返す。
   エンジンは 1 バイトずつ getCharInfo を呼んで幅を測り・描くので、
     1 バイト目 → 幅 1 の透明な字（覚えておく）
     同じ呼び出し元からの 2 バイト目 → 漢字の字形
     漢字の直後の空白（折り返しの目印）→ 幅 1 の透明な字
   字形は Windows の日本語フォントで描き、そのフォントの「H」の行ごとの色と右下の影の色で塗る。
   字形の画像（GFXBitmap 256x256）はフォントごとに最初の 1 回で全部作り、後で書き換えない
   （Glide などが画像を手元に写して使い回すため） */
#include <windows.h>
#include <intrin.h>
#include <string.h>
#include <stdlib.h>

void klog(const char *fmt, ...);
BYTE *hook_install(DWORD addr, void *fn, int n);
int bytes_match(DWORD addr, const char *hex);
void *kq_read_file(const char *path, DWORD *size);
extern char g_dir[MAX_PATH];

#define A_GETCHARINFO 0x4d8580
#define A_BMPCREATE   0x4d24d0

typedef struct { BYTE bitmapNo, x, y, width, height; signed char baseline; BYTE pad[2]; } CharInfo;
typedef struct { int ulx, uly, lrx, lry; } RectI;
typedef struct { int width, height, stride, bitDepth, imageSize; BYTE *pBits; void *pPalette; DWORD attribute; BYTE *pMip[9]; int detailLevels; } Bmp;

typedef void (__fastcall *GciFn)(void *font, int index, Bmp **bmp, RectI *rect, CharInfo **ci);
typedef Bmp *(__fastcall *CreateFn)(int w, int h, int bpp);
static GciFn o_gci;
static CreateFn f_create;

#define FI(f, off) (*(int *)((BYTE *)(f) + (off)))
#define F_FLAGS 0x18
#define F_HEIGHT 0x24
#define F_BASE 0x34
#define F_SCALEX 0x38
#define F_SPACING 0x40

/* 使う字（JIS の区点 0..94*94-1） */
static unsigned short *g_chars;
static int g_nchars;
static short g_slot[94 * 94];     /* 区点 → 字の番号（なければ -1） */

#define MAXF 24
#define MAXSHEETS 160
typedef struct {
    void *font;
    BYTE fi[0x2c];
    DWORD sig;                    /* 「H」の画素の和（色の付け替えを見分ける） */
    int em, gw, gh, cols, rows;
    int nsheets;
    Bmp *sheet[MAXSHEETS];
    CharInfo *ci;                 /* 字ごと（g_nchars 個）＋最後に 1 バイト目用 */
    int ok;
} FontJ;
static FontJ g_f[MAXF];
static int g_nf;

static unsigned g_ra;      /* 直前の 1 バイト目の呼び出し元 */
static void *g_rafont;
static int g_lead;         /* 直前の 1 バイト目（0 なら無し） */
static int g_after;        /* 直前が 2 バイト目 */

static int is_lead(int c) { return c >= 0xA1 && c <= 0xFE; }

/* フォントの「H」から色を取る */
typedef struct { int r0, r1; BYTE row[64]; BYTE shadow, main; int capTop, stem; } Look;

static DWORD h_sig(void *font)
{
    Bmp *b; RectI r; CharInfo *c; DWORD s = 0; int x, y;
    o_gci(font, 'H', &b, &r, &c);
    if (!b || !b->pBits) return 0;
    for (y = r.uly; y <= r.lry; y++)
        for (x = r.ulx; x <= r.lrx; x++) s = s * 31 + b->pBits[y * b->stride + x];
    return s;
}

static void get_look(void *font, Look *L)
{
    Bmp *b; RectI r; CharInfo *c;
    int x, y, cnt[256], best, i, last = -1, h;
    memset(L, 0, sizeof *L);
    o_gci(font, 'H', &b, &r, &c);
    h = r.lry - r.uly + 1;
    /* 一番下の行の多い色を影とみなす */
    for (y = r.lry; y >= r.uly; y--) {
        int any = 0;
        memset(cnt, 0, sizeof cnt);
        for (x = r.ulx; x <= r.lrx; x++) { BYTE p = b->pBits[y * b->stride + x]; if (p) { cnt[p]++; any = 1; } }
        if (any) { best = 0; for (i = 1; i < 256; i++) if (cnt[i] > cnt[best]) best = i; L->shadow = (BYTE)best; last = y; break; }
    }
    /* 全体で一番多い色が影と同じなら影なし */
    memset(cnt, 0, sizeof cnt);
    for (y = r.uly; y <= r.lry; y++) for (x = r.ulx; x <= r.lrx; x++) { BYTE p = b->pBits[y * b->stride + x]; if (p) cnt[p]++; }
    best = 0; for (i = 1; i < 256; i++) if (cnt[i] > cnt[best]) best = i;
    if (best == L->shadow) L->shadow = 0;
    L->main = (BYTE)best;
    L->r0 = -1; L->r1 = -1;
    for (y = r.uly; y <= r.lry; y++) {
        int any = 0;
        memset(cnt, 0, sizeof cnt);
        for (x = r.ulx; x <= r.lrx; x++) { BYTE p = b->pBits[y * b->stride + x]; if (p && p != L->shadow) { cnt[p]++; any = 1; } }
        if (!any) continue;
        if (L->r0 < 0) L->r0 = y - r.uly;
        L->r1 = y - r.uly;
        best = 0; for (i = 1; i < 256; i++) if (cnt[i] > cnt[best]) best = i;
        if (y - r.uly < 64) L->row[y - r.uly] = (BYTE)best;
    }
    if (L->r0 < 0) { L->r0 = 0; L->r1 = h - 1; for (i = 0; i < 64; i++) L->row[i] = (BYTE)(FI(font, 0x2c) & 0xFF); }
    if (L->r1 > 63) L->r1 = 63;
    for (i = L->r0; i <= L->r1; i++) if (!L->row[i]) L->row[i] = L->row[i > L->r0 ? i - 1 : L->r0];
    /* 「H」の縦棒の太さ（左端から続く点の数） */
    {
        int y = r.uly + L->r0 + (L->r1 - L->r0) / 4, x = r.ulx, run = 0;   /* 横棒を避けて上から 1/4 の行 */
        while (x <= r.lrx && !(b->pBits[y * b->stride + x] && b->pBits[y * b->stride + x] != L->shadow)) x++;
        while (x <= r.lrx && b->pBits[y * b->stride + x] && b->pBits[y * b->stride + x] != L->shadow) { x++; run++; }
        L->stem = run;
    }
    /* 「H」の上端の、文字列の原点からの高さ */
    L->capTop = FI(font, F_BASE) + c->baseline - (h - 1) + 1 + L->r0;
    (void)last;
}

/* Windows のフォントで 1 字を描いて形（0/1）を得る */
static HFONT g_hf; static int g_hfem;
static HDC g_dc; static HBITMAP g_dib; static DWORD *g_px; static int g_dw, g_dh;

static int glyph_mask(int jis, int em, BYTE *mask, int mw, int mh)
{
    WCHAR wc[2]; char sj[2]; int row = jis / 94 + 1, col = jis % 94 + 1, x, y, s1, s2;
    if (!g_dc) g_dc = CreateCompatibleDC(NULL);
    if (!g_hf || g_hfem != em) {
        static const WCHAR *faces[] = { L"ＭＳ ゴシック", L"MS Gothic", L"Yu Gothic UI", L"Meiryo UI", NULL };
        int i;
        if (g_hf) DeleteObject(g_hf);
        g_hf = NULL;
        for (i = 0; faces[i] && !g_hf; i++) {
            g_hf = CreateFontW(-em, 0, 0, 0, em >= 26 ? FW_BOLD : FW_NORMAL, 0, 0, 0, SHIFTJIS_CHARSET, OUT_DEFAULT_PRECIS,
                               CLIP_DEFAULT_PRECIS, NONANTIALIASED_QUALITY, FIXED_PITCH | FF_MODERN, faces[i]);
        }
        g_hfem = em;
        SelectObject(g_dc, g_hf);
    }
    if (!g_dib || g_dw < mw || g_dh < mh) {
        BITMAPINFO bi; memset(&bi, 0, sizeof bi);
        bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = mw; bi.bmiHeader.biHeight = -mh;
        bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
        if (g_dib) DeleteObject(g_dib);
        g_dib = CreateDIBSection(g_dc, &bi, DIB_RGB_COLORS, (void **)&g_px, NULL, 0);
        SelectObject(g_dc, g_dib);
        g_dw = mw; g_dh = mh;
    }
    /* 区点 → Shift_JIS → Unicode */
    {
        int j1 = row + 0x20, j2 = col + 0x20;
        s1 = ((j1 + 1) >> 1) + (j1 <= 0x5E ? 0x70 : 0xB0);
        s2 = (j1 & 1) ? j2 + 0x1F + (j2 >= 0x60 ? 1 : 0) : j2 + 0x7E;
    }
    sj[0] = (char)s1; sj[1] = (char)s2;
    if (MultiByteToWideChar(932, 0, sj, 2, wc, 2) != 1) { klog("glyph %d: sjis %02x%02x failed", jis, s1, s2); return 0; }
    memset(g_px, 0, g_dw * g_dh * 4);
    SetBkMode(g_dc, TRANSPARENT);
    SetTextColor(g_dc, RGB(255, 255, 255));
    TextOutW(g_dc, 0, 0, wc, 1);
    GdiFlush();
    for (y = 0; y < mh; y++)
        for (x = 0; x < mw; x++)
            mask[y * mw + x] = (g_px[y * g_dw + x] & 0xFF) > 0x80;
    return 1;
}

static void build_font(FontJ *F, void *font)
{
    Look L;
    int capH, i, sh = 0, slot, n = g_nchars;
    BYTE *mask;
    get_look(font, &L);
    capH = L.r1 - L.r0 + 1;
    F->em = capH * 6 / 5;
    /* 小さい字（ダイアログなど）は漢字が潰れるので 12 ドットまで大きくし、一色で描く */
    if (F->em < 12) F->em = 12;
    if (capH < 12) { for (i = 0; i < 64; i++) L.row[i] = L.main; }
    F->gw = F->em + 2;           /* 影の分 */
    F->gh = F->em + 2;
    F->cols = 256 / F->gw; F->rows = 256 / F->gh;
    F->ci = (CharInfo *)calloc(n + 1, sizeof(CharInfo));
    mask = (BYTE *)malloc(F->gw * F->gh);
    {
        /* 字の上端（文字列の原点から）: H の上下の中央に字の中央を合わせる */
        int top = L.capTop - (F->em - capH) / 2;
        int cb = top - FI(font, F_BASE) + F->gh - 2;
        CharInfo lead = { 0, 0, 0, 1, (BYTE)F->gh, (signed char)cb, {0, 0} };
        F->ci[n] = lead;     /* 1 バイト目・空白: 一枚目の左上の列（透明）を使う */
        for (i = 0; i < n; i++) F->ci[i].baseline = (signed char)cb;
    }
    F->nsheets = 0;
    slot = 1;        /* 0 番の升は透明のまま（1 バイト目用） */
    for (i = 0; i < n; i++, slot++) {
        int per = F->cols * F->rows, s, cx, cy, x, y;
        BYTE *dst;
        Bmp *b;
        s = slot / per;
        if (s >= MAXSHEETS) break;
        while (F->nsheets <= s) {
            b = f_create(256, 256, 8);
            if (!b) goto done;
            memset(b->pBits, 0, b->stride * b->height);
            b->attribute |= 1;
            b->pMip[0] = b->pBits;
            b->detailLevels = 1;
            F->sheet[F->nsheets++] = b;
        }
        b = F->sheet[s];
        cx = (slot % per) % F->cols * F->gw;
        cy = (slot % per) / F->cols * F->gh;
        F->ci[i].bitmapNo = (BYTE)s;
        F->ci[i].x = (BYTE)cx; F->ci[i].y = (BYTE)cy;
        F->ci[i].width = (BYTE)F->gw; F->ci[i].height = (BYTE)F->gh;
        if (!glyph_mask(g_chars[i], F->em, mask, F->gw, F->gh)) continue;
        if (L.stem >= 2 && F->em < 26)      /* 元の字が太いフォントは右に 1 点ずつ太らせる */
            for (y = 0; y < F->gh; y++)
                for (x = F->gw - 1; x > 0; x--)
                    if (mask[y * F->gw + x - 1]) mask[y * F->gw + x] = 1;
        dst = b->pBits;
        for (y = 0; y < F->gh; y++)
            for (x = 0; x < F->gw; x++) {
                BYTE c = 0;
                if (mask[y * F->gw + x]) {
                    int rr = L.r0 + y * capH / F->em;
                    if (rr > L.r1) rr = L.r1;
                    c = L.row[rr];
                } else if (L.shadow && ((x > 0 && mask[y * F->gw + x - 1]) || (y > 0 && mask[(y - 1) * F->gw + x]) ||
                                        (x > 0 && y > 0 && mask[(y - 1) * F->gw + x - 1])))
                    c = L.shadow;
                dst[(cy + y) * b->stride + cx + x] = c;
            }
        sh++;
    }
done:
    free(mask);
    F->ok = F->nsheets > 0;
    klog("font %p: em %d cell %dx%d sheets %d glyphs %d shadow %02x main %02x stem %d", font, F->em, F->gw, F->gh, F->nsheets, sh, L.shadow, L.main, L.stem);
}

static FontJ *font_j(void *font)
{
    int i;
    DWORD sig = h_sig(font);
    for (i = 0; i < g_nf; i++)
        /* 同じ見た目（H の点・高さ・幅・基準線・倍率・字間）なら同じ字形を使う（フォントは読み直されることがある） */
        if (g_f[i].sig == sig && !memcmp(g_f[i].fi + 0x0c, (BYTE *)font + 0x24, 8) && !memcmp(g_f[i].fi + 0x1c, (BYTE *)font + 0x34, 0x10))
            return g_f[i].ok ? &g_f[i] : NULL;
    if (g_nf >= MAXF) return NULL;
    {
        FontJ *F = &g_f[g_nf++];
        memset(F, 0, sizeof *F);
        F->font = font;
        memcpy(F->fi, (BYTE *)font + 0x18, 0x2c);
        F->sig = sig;
        build_font(F, font);
        return F->ok ? F : NULL;
    }
}

static void put(FontJ *F, int k, Bmp **bmp, RectI *rect, CharInfo **ci)
{
    CharInfo *c = &F->ci[k];
    if (bmp) *bmp = F->sheet[c->bitmapNo];
    if (rect) { rect->ulx = c->x; rect->uly = c->y; rect->lrx = c->x + c->width - 1; rect->lry = c->y + c->height - 1; }
    if (ci) *ci = c;
}

static void __fastcall my_gci(void *font, int index, Bmp **bmp, RectI *rect, CharInfo **ci)
{
    unsigned ra = (unsigned)_ReturnAddress();
    int c = index & 0xFF;
    if (g_nchars && FI(font, F_SCALEX) == 0x10000) {
        if (g_lead && ra == g_ra && font == g_rafont && is_lead(c)) {
            int jis = (g_lead - 0xA1) * 94 + (c - 0xA1);
            FontJ *F = font_j(font);
            g_lead = 0;
            if (F) {
                int k = g_slot[jis];
                if (k >= 0) put(F, k, bmp, rect, ci);
                else put(F, g_nchars, bmp, rect, ci);
                g_after = 1;
                return;
            }
        } else if (is_lead(c)) {
            FontJ *F = font_j(font);
            if (F) {
                g_lead = c; g_ra = ra; g_rafont = font; g_after = 0;
                put(F, g_nchars, bmp, rect, ci);
                return;
            }
        } else if (c == ' ' && g_after && ra == g_ra && font == g_rafont) {
            FontJ *F = font_j(font);
            g_after = 0;
            if (F) { put(F, g_nchars, bmp, rect, ci); return; }
        }
    }
    g_lead = 0; g_after = 0;
    o_gci(font, index, bmp, rect, ci);
}

int text_init(void)
{
    char p[MAX_PATH];
    DWORD sz = 0;
    int i;
    memset(g_slot, 0xFF, sizeof g_slot);
    lstrcpyA(p, g_dir); lstrcatA(p, "kq8chars.bin");
    g_chars = (unsigned short *)kq_read_file(p, &sz);
    if (!g_chars) { klog("kq8chars.bin missing"); return 0; }
    g_nchars = sz / 2;
    for (i = 0; i < g_nchars; i++) if (g_chars[i] < 94 * 94) g_slot[g_chars[i]] = (short)i;
    if (!bytes_match(A_GETCHARINFO, "83 ec 10 a0 58 b1 62 00 a8 01") || !bytes_match(A_BMPCREATE, "53 56 57 8b da 8b f9 6a 48")) {
        klog("text: unknown Mask.exe");
        g_nchars = 0;
        return 0;
    }
    f_create = (CreateFn)A_BMPCREATE;
    o_gci = (GciFn)hook_install(A_GETCHARINFO, (void *)my_gci, 8);
    klog("text: %d chars", g_nchars);
    return 1;
}
