/* 声の字幕（KQ5 CD など、文字の出ない声だけの台詞）
   AudioPlayer::startAudio で鳴らす声の番号を知り、辞書の「\x01A<番号>」の訳を
   画面の下に出す。描くのは OSystem::updateScreen の直前（lockScreen した面）。
   消す時は SCI の表示面（GfxScreen の _displayScreen）から元の絵を写し戻す。

   辞書の訳の形: 頁を \x1e で区切り、各頁は「開始の tick（1/60 秒、10 進）\x1f 文」。
   文の改行は \n。字は Shift_JIS（半角は 8 ドット幅の空白として扱う） */
#include "kqjp.h"
#include <stdio.h>
#include <string.h>

#define A_GSYSTEM   0x1cbdf20     /* OSystem *g_system */
#define A_STARTAUD  0xc70dc0      /* int AudioPlayer::startAudio(uint16 module, uint32 number) */
#define A_AUDPOS    0xc7025c      /* int AudioPlayer::getAudioPosition() */
#define VT_COPYRECT (0x68 / 4)
#define VT_LOCK     (0x6c / 4)
#define VT_UNLOCK   (0x70 / 4)
#define VT_UPDATE   (0x78 / 4)

#define COL_BG   0
#define COL_FG   255

typedef int (__fastcall *StartFn)(void *, void *, unsigned, unsigned);
typedef int (__fastcall *PosFn)(void *, void *);
typedef void (__fastcall *UpdFn)(void *, void *);
typedef unsigned char *(__fastcall *LockFn)(void *, void *);
typedef void (__fastcall *UnlockFn)(void *, void *);

static StartFn o_start;
static PosFn o_pos;
static UpdFn o_update;
static DWORD g_d;
static int g_vt_done;

/* 今の声 */
static const unsigned char *g_cur;   /* 訳（頁の並び） */
static int g_curlen;
static DWORD g_t0;
static int g_len;                    /* 声の長さ（tick） */
static int g_off = 1;                /* ini で字幕を切る時用（今は常に有効） */

/* 画面に出している頁 */
static const unsigned char *g_shown;
static int g_bx, g_by, g_bw, g_bh;   /* 出している箱 */

/* SCI32（KQ7）: 箱の下の絵を写しておき、消す時に戻す。
   ゲームが箱の所を描き直したら（copyRectToScreen）、写しもその絵に替える */
int g_sub_sci32;
int (*g_sub_alive)(void);            /* 声がまだ鳴っているか（なければ長さで判断） */
static unsigned char g_bk[640 * 120];

static int page_tick(const unsigned char *p, const unsigned char *end, const unsigned char **text, int *tlen)
{
    int t = 0;
    const unsigned char *q;
    while (p < end && *p >= '0' && *p <= '9') t = t * 10 + (*p++ - '0');
    if (p < end && *p == 0x1f) p++;
    q = p;
    while (q < end && *q != 0x1e) q++;
    *text = p; *tlen = (int)(q - p);
    return t;
}

/* 経過 tick に当たる頁（なければ NULL） */
static const unsigned char *cur_page(int *tlen)
{
    const unsigned char *p = g_cur, *end = g_cur + g_curlen, *best = NULL, *txt;
    int el, bl = 0, l;
    if (!g_cur) return NULL;
    el = (int)((GetTickCount() - g_t0) * 60 / 1000);
    if (el > g_len + 20 || (g_sub_alive && el > 6 && !g_sub_alive())) { klog("sub: end at %d/%d", el, g_len); g_cur = NULL; return NULL; }
    while (p < end) {
        int t = page_tick(p, end, &txt, &l);
        if (t <= el) { best = txt; bl = l; }
        p = txt + l;
        if (p < end) p++;
    }
    *tlen = bl;
    return best;
}

static void glyph(unsigned char *pix, int pitch, int W, int H, int x, int y, unsigned s1, unsigned s2)
{
    int gi = sjis_index(s1, s2), yy, xx;
    const unsigned char *g;
    if (gi < 0) return;
    g = g_font16 + gi * 32;
    for (yy = 0; yy < 16; yy++) {
        if (y + yy < 0 || y + yy >= H) continue;
        for (xx = 0; xx < 16; xx++) {
            if (x + xx < 0 || x + xx >= W) continue;
            if (g[yy * 2 + (xx >> 3)] & (0x80 >> (xx & 7))) pix[(y + yy) * pitch + x + xx] = COL_FG;
        }
    }
}

static int line_w(const unsigned char *s, int n)
{
    int i = 0, w = 0;
    while (i < n) {
        if ((s[i] >= 0x81 && s[i] <= 0x9F) || (s[i] >= 0xE0 && s[i] <= 0xEF)) { w += 16; i += 2; }
        else { w += 8; i++; }
    }
    return w;
}

static void draw_page(unsigned char *pix, int pitch, int W, int H, const unsigned char *t, int n)
{
    const unsigned char *ls[4];
    int ll[4], nl = 0, i, maxw = 0, y;
    const unsigned char *p = t, *e = t + n;
    while (p < e && nl < 4) {
        const unsigned char *q = p;
        while (q < e && *q != '\n') q++;
        ls[nl] = p; ll[nl] = (int)(q - p); nl++;
        p = q + 1;
    }
    for (i = 0; i < nl; i++) { int w = line_w(ls[i], ll[i]); if (w > maxw) maxw = w; }
    if (!g_bw) {
        g_bw = maxw + 16; if (g_bw > W) g_bw = W;
        g_bh = nl * 18 + 8;
        g_bx = (W - g_bw) / 2;
        g_by = (g_sub_sci32 && H == 480) ? 326 - g_bh : H - g_bh - 6;   /* KQ7 は下の操作板の上 */
        if (g_sub_sci32 && g_bw * g_bh <= (int)sizeof g_bk)
            for (y = 0; y < g_bh; y++) memcpy(g_bk + y * g_bw, pix + (g_by + y) * pitch + g_bx, g_bw);
    }
    for (y = 0; y < g_bh; y++) memset(pix + (g_by + y) * pitch + g_bx, COL_BG, g_bw);
    for (i = 0; i < nl; i++) {
        int x = (W - line_w(ls[i], ll[i])) / 2, k = 0;
        int yy = g_by + 5 + i * 18;
        while (k < ll[i]) {
            unsigned c = ls[i][k];
            if (((c >= 0x81 && c <= 0x9F) || (c >= 0xE0 && c <= 0xEF)) && k + 1 < ll[i]) {
                glyph(pix, pitch, W, H, x, yy, c, ls[i][k + 1]);
                x += 16; k += 2;
            } else { x += 8; k++; }
        }
    }
}

/* 箱の所を SCI の表示面から写し戻す */
static void restore_box(unsigned char *pix, int pitch, int W, int H)
{
    unsigned char *scr = g_scr, *disp;
    int dw, dh, y;
    if (!g_bw) return;
    if (g_sub_sci32) {
        if (g_bw * g_bh <= (int)sizeof g_bk)
            for (y = 0; y < g_bh; y++) memcpy(pix + (g_by + y) * pitch + g_bx, g_bk + y * g_bw, g_bw);
        g_bw = 0;
        return;
    }
    if (scr) {
        dw = *(unsigned short *)(scr + 0x14);
        dh = *(unsigned short *)(scr + 0x16);
        disp = *(unsigned char **)(scr + 0x22c);
        if (disp && dw == W && dh == H) {
            for (y = 0; y < g_bh; y++)
                memcpy(pix + (g_by + y) * pitch + g_bx, disp + (g_by + y) * dw + g_bx, g_bw);
            g_bw = 0;
            return;
        }
    }
    for (y = 0; y < g_bh; y++) memset(pix + (g_by + y) * pitch + g_bx, COL_BG, g_bw);
    g_bw = 0;
}

#ifdef KQJP_TEST
/* 試験用: KQJP\cmd.txt の「click x y」「move x y」で SDL にマウスの操作を送る */
typedef struct { unsigned type, ts, win, which; unsigned char button, state, clicks, pad; int x, y; } SdlBtn;
typedef struct { unsigned type, ts, win, which, state; int x, y, xr, yr; } SdlMot;
static void test_cmd(void)
{
    static DWORD last;
    static HMODULE sdl;
    static int (*push)(void *);
    static void *(*focus)(void);
    static void (*warp)(void *, int, int);
    static unsigned (*winid)(void *);
    char p[MAX_PATH], buf[256];
    FILE *f;
    if (GetTickCount() - last < 100) return;
    last = GetTickCount();
    lstrcpyA(p, g_dir); lstrcatA(p, "cmd.txt");
    if (GetFileAttributesA(p) == INVALID_FILE_ATTRIBUTES) return;
    if (!sdl) {
        sdl = GetModuleHandleA("SDL2.dll");
        if (!sdl) return;
        push = (int (*)(void *))GetProcAddress(sdl, "SDL_PushEvent");
        focus = (void *(*)(void))GetProcAddress(sdl, "SDL_GetMouseFocus");
        warp = (void (*)(void *, int, int))GetProcAddress(sdl, "SDL_WarpMouseInWindow");
        winid = (unsigned (*)(void *))GetProcAddress(sdl, "SDL_GetWindowID");
    }
    f = fopen(p, "r");
    if (!f) return;
    while (fgets(buf, sizeof buf, f)) {
        int x, y;
        void *w = focus ? focus() : NULL;
        if (!w) {
            HMODULE h = sdl;
            void *(*kf)(void) = (void *(*)(void))GetProcAddress(h, "SDL_GetKeyboardFocus");
            w = kf ? kf() : NULL;
        }
        if (!strncmp(buf, "key ", 4) || !strncmp(buf, "type ", 5)) {
            /* key <sym> <mod> … 1 つのキー（mod は SDL の KMOD、例 0x41=左 Ctrl＋左 Shift）
               type <文字列> … 文字を順に打つ（\ は Enter） */
            static void (*setmod)(int);
            static int (*sc)(int);
            unsigned char ev[64];
            char *s = buf + 5;
            int mod = 0, one[2] = { 0, 0 }, n = 0, i;
            int *list;
            if (!setmod) {
                setmod = (void (*)(int))GetProcAddress(sdl, "SDL_SetModState");
                sc = (int (*)(int))GetProcAddress(sdl, "SDL_GetScancodeFromKey");
            }
            if (buf[0] == 'k') { sscanf(buf + 4, "%i %i", &one[0], &mod); list = one; n = 1; }
            else {
                static int keys[200];
                for (i = 0; s[i] && s[i] != '\r' && s[i] != '\n' && n < 200; i++)
                    keys[n++] = s[i] == '\\' ? 13 : (unsigned char)s[i];
                list = keys;
            }
            if (setmod) setmod(mod);
            for (i = 0; i < n; i++) {
                int k = list[i];
                unsigned win = w && winid ? winid(w) : 0;
                memset(ev, 0, sizeof ev);
                *(unsigned *)(ev + 0) = 0x300; *(unsigned *)(ev + 8) = win; ev[12] = 1;
                *(int *)(ev + 16) = sc ? sc(k >= 'A' && k <= 'Z' ? k + 32 : k) : 0;
                *(int *)(ev + 20) = k >= 'A' && k <= 'Z' ? k + 32 : k;
                *(unsigned short *)(ev + 24) = (unsigned short)mod;
                push(ev);
                if (k >= 0x20 && k < 0x7f && !(mod & 0xC0)) {
                    unsigned char te[64];
                    memset(te, 0, sizeof te);
                    *(unsigned *)(te + 0) = 0x303; *(unsigned *)(te + 8) = win; te[12] = (unsigned char)k;
                    push(te);
                }
                Sleep(60);
                *(unsigned *)(ev + 0) = 0x301; ev[12] = 0;
                push(ev);
                Sleep(60);
            }
            Sleep(150);
            if (setmod) setmod(0);
            klog("test %s", buf);
        } else if (sscanf(buf, "click %d %d", &x, &y) == 2 || sscanf(buf, "move %d %d", &x, &y) == 2 || sscanf(buf, "rclick %d %d", &x, &y) == 2) {
            unsigned char ev[64];
            SdlMot *m = (SdlMot *)ev;
            SdlBtn *b = (SdlBtn *)ev;
            if (w && warp) warp(w, x, y);
            memset(ev, 0, sizeof ev);
            m->type = 0x400; m->win = w && winid ? winid(w) : 0; m->x = x; m->y = y;
            push(ev);
            Sleep(60);
            if (buf[0] == 'c' || buf[0] == 'r') {
                memset(ev, 0, sizeof ev);
                b->type = 0x401; b->win = w && winid ? winid(w) : 0; b->button = buf[0] == 'r' ? 3 : 1; b->state = 1; b->clicks = 1; b->x = x; b->y = y;
                push(ev);
                Sleep(120);     /* 押してから離すまで間を置く（同じ回に読むと押した事にならない作りがある） */
                b->type = 0x402; b->state = 0;
                push(ev);
            }
            klog("test %s", buf);
        }
    }
    fclose(f);
    DeleteFileA(p);
}

/* 画面が止まっていて updateScreen が呼ばれない時もあるので、別スレッドで見張る */
static DWORD WINAPI test_thread(LPVOID arg)
{
    (void)arg;
    for (;;) { Sleep(100); test_cmd(); }
    return 0;
}
#endif

static void __fastcall hk_update(void *self, void *edx)
{
    int tl = 0;
    const unsigned char *pg = cur_page(&tl);
    if (pg && tl == 0) pg = NULL;   /* 空の頁は字幕を消す */
    if (pg || g_shown) {
        DWORD *vt = *(DWORD **)self;
        unsigned char *surf = ((LockFn)vt[VT_LOCK])(self, NULL);
        if (surf) {
            int W = *(unsigned short *)(surf + 0), H = *(unsigned short *)(surf + 2);
            int pitch = *(unsigned short *)(surf + 4);
            unsigned char *pix = *(unsigned char **)(surf + 8);
            int bpp = surf[12];
#ifdef KQJP_TEST
            { static int lb = -1; if (bpp != lb) { lb = bpp; klog("sub: screen %dx%d bpp %d", W, H, bpp); } }
#endif
            if (bpp != 1) { g_bw = 0; pg = NULL; }   /* 動画の間（色の深い画面）は出さない */
            else {
                if (g_shown && g_shown != pg) restore_box(pix, pitch, W, H);
                if (pg && W >= 320 && H >= 200) draw_page(pix, pitch, W, H, pg, tl);
            }
            g_shown = pg;
            ((UnlockFn)vt[VT_UNLOCK])(self, NULL);
        }
    }
    o_update(self, edx);
}

/* OSystem::copyRectToScreen: 箱の所が描き直されたら写しを新しい絵に替える */
typedef void (__fastcall *CopyFn)(void *, void *, const void *, int, int, int, int, int);
static CopyFn o_copy;
static void __fastcall hk_copy(void *self, void *edx, const void *buf, int pitch, int x, int y, int w, int h)
{
    o_copy(self, edx, buf, pitch, x, y, w, h);
    if (g_bw && g_bw * g_bh <= (int)sizeof g_bk) {
        int x0 = x > g_bx ? x : g_bx, x1 = (x + w < g_bx + g_bw) ? x + w : g_bx + g_bw;
        int y0 = y > g_by ? y : g_by, y1 = (y + h < g_by + g_bh) ? y + h : g_by + g_bh, yy;
        if (x0 < x1 && y0 < y1)
            for (yy = y0; yy < y1; yy++)
                memcpy(g_bk + (yy - g_by) * g_bw + (x0 - g_bx), (const unsigned char *)buf + (yy - y) * pitch + (x0 - x), x1 - x0);
    }
}

/* 字幕を始める（key は辞書の鍵、len は声の長さ tick） */
int sub_begin(const char *key, int len)
{
    const DictEnt *e = dict_find((const unsigned char *)key, (int)strlen(key));
    sub_vt();
    if (!e || !g_off) return 0;
    g_cur = e->ja; g_curlen = e->jalen;
    g_t0 = GetTickCount();
    g_len = len > 0 ? len : 600;
    return 1;
}

void sub_end(void) { g_cur = NULL; }

void sub_vt(void)
{
    void *sys = *(void **)(A_GSYSTEM + g_d);
    DWORD *vt, old;
    if (g_vt_done || !sys) return;
    vt = *(DWORD **)sys;
    o_update = (UpdFn)vt[VT_UPDATE];
    VirtualProtect(&vt[VT_UPDATE], 4, PAGE_READWRITE, &old);
    vt[VT_UPDATE] = (DWORD)hk_update;
    if (g_sub_sci32) {
        o_copy = (CopyFn)vt[VT_COPYRECT];
        vt[VT_COPYRECT] = (DWORD)hk_copy;
    }
    VirtualProtect(&vt[VT_UPDATE], 4, old, &old);
    g_vt_done = 1;
    klog("sub: updateScreen hooked");
}

static int __fastcall hk_start(void *self, void *edx, unsigned module, unsigned number)
{
    int r = o_start(self, edx, module, number);
    char key[16];
    const DictEnt *e;
    sub_vt();
    sprintf(key, "\x01" "A%05u", number);
    e = dict_find((const unsigned char *)key, (int)strlen(key));
    klog("audio %u %u len %d %s", module & 0xFFFF, number, r, e ? "sub" : "-");
    if (e && g_off) {
        g_cur = e->ja; g_curlen = e->jalen;
        g_t0 = GetTickCount();
        g_len = r > 0 ? r : 600;
    } else
        g_cur = NULL;
    return r;
}

/* AudioPlayer::getAudioStream(uint32 number, uint32 volume, int *sampleLen)
   KQ6 CD のオープニングの台詞は「サンプル」（kDoSound で鳴らす RESOURCE.SFX の音）。
   用意（init）の時にここを通るので、辞書の「\x01S<番号>」があれば字幕を始める */
#define A_GETSTREAM 0xc7036e
typedef void *(__fastcall *StreamFn)(void *, void *, unsigned, unsigned, int *);
static StreamFn o_stream;

static void *__fastcall hk_stream(void *self, void *edx, unsigned number, unsigned volume, int *len)
{
    void *r = o_stream(self, edx, number, volume, len);
    if (volume == 0xFFFF && r && g_off) {
        char key[16];
        const DictEnt *e;
        sub_vt();
        sprintf(key, "\x01" "S%05u", number);
        e = dict_find((const unsigned char *)key, (int)strlen(key));
        if (e) {
            klog("sample %u len %d sub", number, len ? *len : -1);
            g_cur = e->ja; g_curlen = e->jalen;
            g_t0 = GetTickCount();
            g_len = (len && *len > 0) ? *len : 600;
        }
    }
    return r;
}

static int __fastcall hk_pos(void *self, void *edx)
{
    int r = o_pos(self, edx);
    if (r < 0) g_cur = NULL;
    return r;
}

void sub_init(DWORD d)
{
    g_d = d;
#ifdef KQJP_TEST
    CreateThread(NULL, 0, test_thread, NULL, 0, NULL);
#endif
    if (bytes_match(A_STARTAUD + d, "55 89 e5 56 53 8d 45 f4 89 cb 83 ec 40 8b 75 08") &&
        bytes_match(A_AUDPOS + d, "55 89 e5 53 89 cb 83 ec 14 8b 49 0c 8b 53 08")) {
        o_start = (StartFn)hook_install(A_STARTAUD + d, (void *)hk_start, 5);
        o_pos = (PosFn)hook_install(A_AUDPOS + d, (void *)hk_pos, 6);
        klog("sub: audio hooks installed");
    }
    if (bytes_match(A_GETSTREAM + d, "55 89 e5 57 56 53 81 ec ec 00 00 00 81 7d 0c ff ff 00 00"))
        o_stream = (StreamFn)hook_install(A_GETSTREAM + d, (void *)hk_stream, 5);
}
