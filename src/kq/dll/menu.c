/* 命令の選択式（AGI: KQ1〜3）
   - AgiEngine::testSaid(uint8 nwords, uint8 *cc) を横取りし、ゲームが今の状態で確かめている
     said() の語の並びを集める（直近 1.5 秒・今の部屋）。AgiEngine の vars は +0xB8（vars[0] が部屋）
   - 右クリックか F12 で窓を出す。EventManager::pollEvent（vtable の 3 番）を横取りし、窓を出している間は
     その中で入力を待つ（ゲームは止まる）。選んだ命令は英語の打鍵としてゲームへ渡す
   - 表は KQJP\<作品>_cmd.txt（EUC-JP）
       P<TAB>語番号 語番号…<TAB>動詞<TAB>物（空なら動詞だけ）<TAB>打つ英語
       Q<TAB>語番号…<TAB>動詞<TAB>物<TAB>選択肢1|選択肢2|…   … 答えを選ばせる問い（選んだ英語をそのまま打つ） */
#include "kqjp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#define A_TESTSAID 0x556f0c
#define A_GSYSTEM  0x1cbdf20
#define OFF_VARS   0xB8
#define VT_LOCK    (0x6c / 4)
#define VT_UNLOCK  (0x70 / 4)
#define VT_UPDATE  (0x78 / 4)
#define VT_POLL    3

/* Common::Event */
#define EV_TYPE(e)  (*(int *)((char *)(e) + 0))
#define EV_KEY(e)   (*(int *)((char *)(e) + 8))
#define EV_ASCII(e) (*(unsigned short *)((char *)(e) + 12))
#define EV_FLAGS(e) (*(unsigned char *)((char *)(e) + 14))
#define EV_MX(e)    (*(short *)((char *)(e) + 16))
#define EV_MY(e)    (*(short *)((char *)(e) + 18))
enum { E_KEYDOWN = 1, E_KEYUP = 2, E_MOVE = 3, E_LDOWN = 4, E_LUP = 5, E_RDOWN = 6, E_RUP = 7,
       E_WUP = 8, E_WDOWN = 9, E_QUIT = 10, E_RTL = 16 };
enum { K_BS = 8, K_RET = 13, K_ESC = 27, K_UP = 273, K_DOWN = 274, K_RIGHT = 275, K_LEFT = 276,
       K_KPENTER = 271, K_PGUP = 280, K_PGDN = 281, K_F3 = 284, K_F12 = 293 };

typedef int (__fastcall *SaidFn)(void *, void *, unsigned, const unsigned short *);
typedef int (__fastcall *PollFn)(void *, void *, void *);
typedef unsigned char *(__fastcall *LockFn)(void *, void *);
typedef void (__fastcall *VoidFn)(void *, void *);

static SaidFn o_said;
static PollFn o_poll;
static VoidFn o_upd;
static void *g_em;
static int g_want;
static int g_want_src;     /* 1: 右クリック・F12 2: 空の Enter */
static DWORD g_d;
static void *g_vm;
static int g_poll_done;

/* ---- 表 ---- */
typedef struct {
    unsigned char n, kind;          /* kind: 'P' 'Q' */
    unsigned short w[8];
    char *verb, *obj, *eng;
    int need;                       /* 見た後だけ出す（K 行の番号、なければ -1） */
} Cmd;
static Cmd *g_cmd;
static int g_ncmd;

/* K 行: この英文を一度見たら出す */
#define MAXK 128
static char *g_ktext[MAXK];
static int g_known[MAXK], g_nk;

/* R 行: この部屋ではこの語の呼び方を替える */
#define MAXR 64
typedef struct { unsigned char rooms[32]; unsigned short group; char *def, *ja, *eng; } RoomName;
static RoomName g_rn[MAXR];
static int g_nrn;

/* SCI（KQ4）: 始めの問い（C 行）。今出ている問いの番号 */
#define MAXC 96
static char *g_cq_text[MAXC];
static int g_cq_cmd[MAXC], g_ncq, g_cq_cur = -1;
static int g_sci;                   /* SCI の作品なら 1（S 行: スクリプトが読み込まれていれば出す） */
static int g_cq_script;             /* 問いを出すスクリプト */
static int g_rswallow;              /* 右ボタンを放したのも飲み込む */
static int g_direct;                /* 選択肢を一段目に出している（始めの問い。窓は画面の下に） */
static int g_save_open;            /* 保存・読み込みの窓（文の窓が全部閉じたら 0） */
static int sci_ready(void);
static int edit_active(void);
static int script_loaded(int nr);
static void *g_s;
static DWORD g_edit_t;
static int g_nwin;

static void known_path(char *path) { sprintf(path, "%s%s_known.txt", g_dir, g_target); }

/* SCI の K 行は持ち物の語。大文字小文字を問わず、語として出てきたら覚える */
static int has_word(const char *t, const char *w)
{
    int n = (int)strlen(w);
    const char *p;
    for (p = t; *p; p++) {
        if (_strnicmp(p, w, n) == 0) {
            int a = (p == t) || !isalpha((unsigned char)p[-1]);
            int b = !isalpha((unsigned char)p[n]) || ((p[n] == 's' || p[n] == 'S') && !isalpha((unsigned char)p[n + 1]));
            if (a && b) return 1;
        }
    }
    return 0;
}

/* 画面に出る英文（訳す前）を見て、K 行の英文があれば覚える */
void menu_seen(const char *t)
{
    int i;
    if (!t) return;
    if (g_sci && (strstr(t, "description of this saved game") || strstr(t, "would like to restore") ||
                  strstr(t, "can hold no more saved games")))
        g_save_open = 1;
    for (i = 0; i < g_ncq; i++)
        if (strstr(t, g_cq_text[i])) { if (g_cq_cur != i) klog("menu: question %d", i); g_cq_cur = i; }
    for (i = 0; i < g_nk; i++) {
        if (!g_known[i] && (g_sci ? has_word(t, g_ktext[i]) : strstr(t, g_ktext[i]) != NULL)) {
            char path[MAX_PATH]; FILE *f;
            g_known[i] = 1;
            known_path(path);
            f = fopen(path, "a");
            if (f) { fprintf(f, "%d\n", i); fclose(f); }
            klog("menu: known %d", i);
        }
    }
}

static char *dupn(const char *s, int n)
{
    char *p = (char *)malloc(n + 1);
    memcpy(p, s, n); p[n] = 0;
    return p;
}

static void load_table(void)
{
    char path[MAX_PATH], line[2048];
    FILE *f;
    int cap = 0;
    static int loaded;
    if (loaded++) return;          /* AGI と SCI の両方の初期化から呼ばれる */
    sprintf(path, "%s%s_cmd.txt", g_dir, g_target);
    f = fopen(path, "rb");
    if (!f) { klog("menu: no %s", path); return; }
    while (fgets(line, sizeof line, f)) {
        char *col[6], *p = line;
        int nc = 0, k;
        Cmd c;
        line[strcspn(line, "\r\n")] = 0;
        if (line[0] == 'K' && line[1] == '\t' && g_nk < MAXK) {
            g_ktext[g_nk++] = dupn(line + 2, (int)strlen(line + 2));
            continue;
        }
        if (line[0] == 'R' && line[1] == '\t' && g_nrn < MAXR) {
            /* R<TAB>部屋,部屋…<TAB>語番号<TAB>元の呼び方<TAB>この部屋の呼び方<TAB>打つ英語 */
            char *c2[6], *q = line;
            int m = 0;
            RoomName *r = &g_rn[g_nrn];
            while (m < 6) { c2[m++] = q; q = strchr(q, '\t'); if (!q) break; *q++ = 0; }
            if (m < 6) continue;
            memset(r, 0, sizeof *r);
            q = c2[1];
            while (*q) {
                unsigned v = strtoul(q, &q, 10);
                if (v < 256) r->rooms[v >> 3] |= (unsigned char)(1 << (v & 7));
                while (*q == ',' || *q == ' ') q++;
                if (*q && (*q < '0' || *q > '9')) break;
            }
            r->group = (unsigned short)atoi(c2[2]);
            r->def = dupn(c2[3], (int)strlen(c2[3]));
            r->ja = dupn(c2[4], (int)strlen(c2[4]));
            r->eng = dupn(c2[5], (int)strlen(c2[5]));
            g_nrn++;
            continue;
        }
        if (line[0] == 'C' && line[1] == '\t' && g_ncq < MAXC) {
            /* C<TAB>スクリプト<TAB>問いの英文<TAB>選択肢|…（SCI の始めの問い） */
            char *t = strchr(line + 2, '\t'), *q;
            if (!t) continue;
            g_cq_script = atoi(line + 2);
            t++;
            q = strchr(t, '\t');
            if (!q) continue;
            *q++ = 0;
            memset(&c, 0, sizeof c);
            c.kind = 'Q'; c.n = 0;
            c.verb = "\xC5\xFA\xA4\xA8\xA4\xEB";                       /* 答える */
            c.obj = "\xC0\xE2\xCC\xC0\xBD\xF1\xA4\xCE\xB8\xEC";        /* 説明書の語 */
            c.eng = dupn(q, (int)strlen(q));
            c.need = -1;
            g_cq_text[g_ncq] = dupn(t, (int)strlen(t));
            if (g_ncmd == cap) { cap = cap ? cap * 2 : 256; g_cmd = (Cmd *)realloc(g_cmd, cap * sizeof(Cmd)); }
            g_cq_cmd[g_ncq++] = g_ncmd;
            g_cmd[g_ncmd++] = c;
            continue;
        }
        if (line[0] != 'P' && line[0] != 'Q' && line[0] != 'S' && line[0] != 'T') continue;
        while (nc < 6) {
            col[nc++] = p;
            p = strchr(p, '\t');
            if (!p) break;
            *p++ = 0;
        }
        if (nc < 5) continue;
        memset(&c, 0, sizeof c);
        c.kind = line[0] == 'T' ? 'Q' : (unsigned char)line[0];   /* T: SCI の問い（語番号の欄はスクリプト） */
        p = col[1];
        while (*p && c.n < 8) {
            c.w[c.n++] = (unsigned short)strtoul(p, &p, 10);
            while (*p == ' ') p++;
        }
        c.verb = dupn(col[2], (int)strlen(col[2]));
        c.obj = dupn(col[3], (int)strlen(col[3]));
        c.eng = dupn(col[4], (int)strlen(col[4]));
        c.need = nc >= 6 && col[5][0] ? atoi(col[5]) : -1;
        if (g_ncmd == cap) { cap = cap ? cap * 2 : 256; g_cmd = (Cmd *)realloc(g_cmd, cap * sizeof(Cmd)); }
        g_cmd[g_ncmd++] = c;
        (void)k;
    }
    fclose(f);
    known_path(path);
    f = fopen(path, "r");
    if (f) {
        while (fgets(line, sizeof line, f)) { int v = atoi(line); if (v >= 0 && v < MAXK) g_known[v] = 1; }
        fclose(f);
    }
    klog("menu: %d commands, %d known-texts, %d room names", g_ncmd, g_nk, g_nrn);
}

/* ---- 集める ---- */
#define RING 512
typedef struct { DWORD t; unsigned char room, n; unsigned short w[8]; } Seen;
static Seen g_ring[RING];
static int g_rpos;
static DWORD g_last_said;    /* 最後に said を確かめた時刻（命令を待っている間は毎回まわる） */
static DWORD g_enter_t;      /* 預かっている Enter の時刻（0 なら無し） */
static char g_q[256];
static int g_qn, g_qpos, g_qup;
static DWORD g_qlast;
static DWORD g_qstart;     /* 命令を打ち始めた時刻 */
static int g_qcmd;         /* 打っているのが窓で選んだ命令なら 1 */

static int __fastcall hk_said(void *self, void *edx, unsigned nwords, const unsigned short *cc)
{
    unsigned char n = (unsigned char)nwords;
    unsigned room;
    Seen *s;
    int i;
    void menu_find_events(void);
    g_vm = self;
    if (!g_poll_done) menu_find_events();
    room = *((unsigned char *)self + OFF_VARS);
    if (n > 8) n = 8;
    /* 同じ並びが続くので、近い所にあれば時刻だけ更新 */
    for (i = 1; i <= 64; i++) {
        Seen *q = &g_ring[(g_rpos - i + RING) % RING];
        if (q->n == n && q->room == room && !memcmp(q->w, cc, n * 2)) { q->t = GetTickCount(); goto done; }
    }
    s = &g_ring[g_rpos];
    g_rpos = (g_rpos + 1) % RING;
    s->t = GetTickCount(); s->room = (unsigned char)room; s->n = n;
    memcpy(s->w, cc, n * 2);
done:
    g_last_said = GetTickCount();
    if (g_enter_t && g_last_said - g_enter_t > 20) { g_enter_t = 0; g_want = 2; }   /* 預かった Enter の後も命令を待っている */
    return o_said(self, edx, nwords, cc);
}

/* ---- 窓 ---- */
#define MAXI 256
typedef struct { const char *label; int cmd; int sub; } Item;   /* sub: 1 なら次の段がある */
static Item g_lv[3][MAXI];
static int g_ln[3], g_sel[3], g_top[3], g_stage;
static int g_bx[3], g_by[3], g_bw[3], g_bh[3], g_rows[3];
static const char *g_title[3];
static const char *g_choices[16];
static int g_nchoice;

static unsigned char *g_backup;
static int g_W, g_H, g_pitch;

#define C_BG 15
#define C_FG 0
#define C_EDGE 4
#define C_SELBG 1
#define C_SELFG 15
#define ROWH 18

/* 半角を全角の区点へ */
static int ascii_kuten(int c)
{
    if (c >= 'A' && c <= 'Z') return (3 - 1) * 94 + (0x41 - 0x21) + (c - 'A');
    if (c >= 'a' && c <= 'z') return (3 - 1) * 94 + (0x61 - 0x21) + (c - 'a');
    if (c >= '0' && c <= '9') return (3 - 1) * 94 + (0x30 - 0x21) + (c - '0');
    switch (c) {
    case ' ': return 0;
    case '-': return 0x3d - 0x21 + 0;  /* ー の代わりに − */
    case '.': return 0x25 - 0x21;
    case ',': return 0x24 - 0x21;
    case '?': return 0x29 - 0x21;
    case '!': return 0x2a - 0x21;
    case '\'': return 0x47 - 0x21;
    }
    return 0;
}

static void put_glyph(unsigned char *pix, int idx, int x, int y, int col)
{
    const unsigned char *g = g_font16 + idx * 32;
    int yy, xx;
    for (yy = 0; yy < 16; yy++) {
        if (y + yy < 0 || y + yy >= g_H) continue;
        for (xx = 0; xx < 16; xx++) {
            if (x + xx < 0 || x + xx >= g_W) continue;
            if (g[yy * 2 + (xx >> 3)] & (0x80 >> (xx & 7))) pix[(y + yy) * g_pitch + x + xx] = (unsigned char)col;
        }
    }
}

static int text_w(const char *s)
{
    const unsigned char *p = (const unsigned char *)s;
    int w = 0;
    while (*p) {
        if (IS_EUC1(p[0]) && IS_EUC1(p[1])) p += 2; else p++;
        w += 16;
    }
    return w;
}

static void draw_text(unsigned char *pix, const char *s, int x, int y, int col)
{
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        if (IS_EUC1(p[0]) && IS_EUC1(p[1])) {
            put_glyph(pix, (p[0] - 0xA1) * 94 + (p[1] - 0xA1), x, y, col);
            p += 2;
        } else {
            int k = ascii_kuten(*p);
            if (k) put_glyph(pix, k, x, y, col);
            p++;
        }
        x += 16;
    }
}

static void fill(unsigned char *pix, int x, int y, int w, int h, int col)
{
    int yy;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > g_W) w = g_W - x;
    if (y + h > g_H) h = g_H - y;
    if (w <= 0 || h <= 0) return;
    for (yy = 0; yy < h; yy++) memset(pix + (y + yy) * g_pitch + x, col, w);
}

static void layout(int st)
{
    int i, w = text_w(g_title[st]), maxrows = (g_H - 24) / ROWH - 2;
    for (i = 0; i < g_ln[st]; i++) {
        int tw = text_w(g_lv[st][i].label) + (g_lv[st][i].sub ? 16 : 0);
        if (tw > w) w = tw;
    }
    g_rows[st] = g_ln[st] < maxrows ? g_ln[st] : maxrows;
    g_bw[st] = w + 24;
    g_bh[st] = (g_rows[st] + 1) * ROWH + 14;
    if (st == 0) { g_bx[0] = 12; g_by[0] = g_direct ? g_H - g_bh[0] - 16 : 24; }
    else {
        int prev = st - 1;
        g_bx[st] = g_bx[prev] + g_bw[prev] + 6;
        g_by[st] = g_by[prev] + 7 + (1 + g_sel[prev] - g_top[prev]) * ROWH - ROWH;
        if (g_bx[st] + g_bw[st] > g_W - 4) g_bx[st] = g_W - 4 - g_bw[st];
        if (g_by[st] + g_bh[st] > g_H - 4) g_by[st] = g_H - 4 - g_bh[st];
        if (g_by[st] < 4) g_by[st] = 4;
    }
}

static void draw_box(unsigned char *pix, int st)
{
    int x = g_bx[st], y = g_by[st], w = g_bw[st], h = g_bh[st], i;
    fill(pix, x, y, w, h, C_EDGE);
    fill(pix, x + 2, y + 2, w - 4, h - 4, C_BG);
    draw_text(pix, g_title[st], x + 12, y + 7, C_EDGE);
    for (i = 0; i < g_rows[st]; i++) {
        int k = g_top[st] + i, ry = y + 7 + (i + 1) * ROWH;
        const Item *it = &g_lv[st][k];
        int sel = (k == g_sel[st]);
        if (sel) fill(pix, x + 4, ry - 1, w - 8, ROWH, st == g_stage ? C_SELBG : 8);
        draw_text(pix, it->label, x + 12, ry, sel ? C_SELFG : C_FG);
        if (it->sub) draw_text(pix, "\xA1\xE4", x + w - 22, ry, sel ? C_SELFG : C_FG);   /* ＞ */
    }
    if (g_top[st] > 0) draw_text(pix, "\xA2\xA3", x + w - 22, y + 7, C_EDGE);            /* ▲ */
    if (g_top[st] + g_rows[st] < g_ln[st]) draw_text(pix, "\xA2\xA5", x + w - 22, y + h - 20, C_EDGE);   /* ▼ */
}

static void *sysobj(void) { return *(void **)(A_GSYSTEM + g_d); }

static void redraw(void)
{
    void *sys = sysobj();
    DWORD *vt = *(DWORD **)sys;
    unsigned char *surf = ((LockFn)vt[VT_LOCK])(sys, NULL);
    int st, y;
    if (surf) {
        unsigned char *pix = *(unsigned char **)(surf + 8);
        for (y = 0; y < g_H; y++) memcpy(pix + y * g_pitch, g_backup + y * g_W, g_W);
        for (st = 0; st <= g_stage; st++) draw_box(pix, st);
#ifdef KQJP_TEST
        { static int once; if (!once++) { char pth[MAX_PATH]; FILE *f; sprintf(pth, "%sdrawn.raw", g_dir);
          f = fopen(pth, "wb"); if (f) { for (y = 0; y < g_H; y++) fwrite(pix + y * g_pitch, 1, g_W, f); fclose(f); }
          klog("menu: surf %p pitch %d fmt %d", pix, g_pitch, surf[0x0c]); } }
#endif
        ((VoidFn)vt[VT_UNLOCK])(sys, NULL);
    }
    o_upd(sys, NULL);
}

static int grab_screen(void)
{
    void *sys = sysobj();
    DWORD *vt;
    unsigned char *surf;
    int y;
    if (!sys) return 0;
    vt = *(DWORD **)sys;
    surf = ((LockFn)vt[VT_LOCK])(sys, NULL);
    if (!surf) return 0;
    g_W = *(unsigned short *)(surf + 0); g_H = *(unsigned short *)(surf + 2);
    g_pitch = *(unsigned short *)(surf + 4);
    if (g_W < 320 || g_H < 200 || surf[0x0c] != 1) { ((VoidFn)vt[VT_UNLOCK])(sys, NULL); return 0; }   /* 8 ビットの面だけ */
    g_backup = (unsigned char *)realloc(g_backup, g_W * g_H);
    for (y = 0; y < g_H; y++) memcpy(g_backup + y * g_W, *(unsigned char **)(surf + 8) + y * g_pitch, g_W);
    ((VoidFn)vt[VT_UNLOCK])(sys, NULL);
#ifdef KQJP_TEST
    {
        char pth[MAX_PATH]; FILE *f;
        sprintf(pth, "%sbackup_%dx%d.raw", g_dir, g_W, g_H);
        f = fopen(pth, "wb"); if (f) { fwrite(g_backup, 1, g_W * g_H, f); fclose(f); }
    }
#endif
    return 1;
}

static void put_back(void)
{
    void *sys = sysobj();
    DWORD *vt = *(DWORD **)sys;
    unsigned char *surf = ((LockFn)vt[VT_LOCK])(sys, NULL);
    int y;
    if (surf) {
        unsigned char *pix = *(unsigned char **)(surf + 8);
        for (y = 0; y < g_H; y++) memcpy(pix + y * g_pitch, g_backup + y * g_W, g_W);
        ((VoidFn)vt[VT_UNLOCK])(sys, NULL);
    }
}

/* ---- 項目を作る ---- */
static int g_active[4096], g_nactive;

static int find_cmd(const Seen *s)
{
    int i;
    for (i = 0; i < g_ncmd; i++)
        if (g_cmd[i].n == s->n && !memcmp(g_cmd[i].w, s->w, s->n * 2)) return i;
    return -1;
}

static int cmp_int(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

static void sci_collect(void);

static void collect(void)
{
    DWORD now = GetTickCount();
    unsigned room = g_vm ? *((unsigned char *)g_vm + OFF_VARS) : 0;
    int i, j;
    g_nactive = 0;
    if (g_sci) { sci_collect(); return; }
    for (i = 0; i < RING; i++) {
        Seen *s = &g_ring[i];
        int c;
        if (!s->n || s->room != room || now - s->t > 1500) continue;
        c = find_cmd(s);
        if (c < 0) continue;
        if (g_cmd[c].need >= 0 && (g_cmd[c].need >= MAXK || !g_known[g_cmd[c].need])) continue;
        for (j = 0; j < g_nactive; j++) if (g_active[j] == c) break;
        if (j == g_nactive && g_nactive < 4096) g_active[g_nactive++] = c;
    }
    qsort(g_active, g_nactive, sizeof(int), cmp_int);
}

static unsigned cur_room(void) { return g_vm ? *((unsigned char *)g_vm + OFF_VARS) : 0; }

static const RoomName *room_name(unsigned short group)
{
    unsigned room = cur_room();
    int i;
    for (i = 0; i < g_nrn; i++)
        if (g_rn[i].group == group && (g_rn[i].rooms[room >> 3] & (1 << (room & 7)))) return &g_rn[i];
    return NULL;
}

/* 物の呼び方（部屋で替える） */
static char g_labbuf[MAXI][96];
static const char *obj_label(int ci, int slot)
{
    Cmd *c = &g_cmd[ci];
    const char *src = c->obj;
    int k;
    for (k = 0; k < c->n; k++) {
        const RoomName *r = room_name(c->w[k]);
        const char *hitp;
        if (r && (hitp = strstr(src, r->def)) != NULL) {
            int a = (int)(hitp - src), dl = (int)strlen(r->def);
            _snprintf(g_labbuf[slot], 95, "%.*s%s%s", a, src, r->ja, src + a + dl);
            g_labbuf[slot][95] = 0;
            return g_labbuf[slot];
        }
    }
    return src;
}

/* 打つ英語（部屋で替える） */
static const char *eng_text(int ci)
{
    static char b[256];
    Cmd *c = &g_cmd[ci];
    char tmp[256], *tok[8];
    int n = 0, k, any = 0;
    strncpy(tmp, c->eng, 255); tmp[255] = 0;
    {
        char *q = tmp;
        while (q && n < 8) { tok[n++] = q; q = strchr(q, ' '); if (q) *q++ = 0; }
    }
    if (n != c->n) return c->eng;
    b[0] = 0;
    for (k = 0; k < n; k++) {
        const RoomName *r = room_name(c->w[k]);
        if (r && r->eng[0]) { tok[k] = r->eng; any = 1; }
        if (k) strcat(b, " ");
        strncat(b, tok[k], 250 - strlen(b));
    }
    return any ? b : c->eng;
}

static void build_verbs(void)
{
    int i, j;
    g_ln[0] = 0;
    for (i = 0; i < g_nactive; i++) {
        Cmd *c = &g_cmd[g_active[i]];
        for (j = 0; j < g_ln[0]; j++) if (!strcmp(g_lv[0][j].label, c->verb)) break;
        if (j == g_ln[0] && g_ln[0] < MAXI) {
            g_lv[0][j].label = c->verb; g_lv[0][j].cmd = g_active[i]; g_lv[0][j].sub = 0;
            g_ln[0]++;
        }
        if (c->obj[0] || c->kind == 'Q') g_lv[0][j].sub = 1;
    }
}

static void build_objs(const char *verb)
{
    int i, j;
    g_ln[1] = 0;
    for (i = 0; i < g_nactive; i++) {
        Cmd *c = &g_cmd[g_active[i]];
        const char *lab;
        if (strcmp(c->verb, verb)) continue;
        lab = c->obj[0] ? obj_label(g_active[i], g_ln[1] < MAXI ? g_ln[1] : MAXI - 1) : "\xA1\xCA\xA4\xBD\xA4\xCE\xA4\xDE\xA4\xDE\xA1\xCB";   /* （そのまま） */
        for (j = 0; j < g_ln[1]; j++) if (!strcmp(g_lv[1][j].label, lab)) break;
        if (j < g_ln[1] || g_ln[1] >= MAXI) continue;
        g_lv[1][j].label = lab; g_lv[1][j].cmd = g_active[i]; g_lv[1][j].sub = (c->kind == 'Q');
        g_ln[1]++;
    }
}

static void build_choices(int ci)
{
    static char buf[1024];
    char *p;
    int n = 0;
    strncpy(buf, g_cmd[ci].eng, sizeof buf - 1);
    p = buf;
    while (p && n < 16) {
        char *q = strchr(p, '|');
        if (q) *q++ = 0;
        g_choices[n] = p;
        g_lv[2][n].label = p; g_lv[2][n].cmd = ci; g_lv[2][n].sub = 0;
        n++;
        p = q;
    }
    g_ln[2] = g_nchoice = n;
}

/* ---- 打鍵の送り出し（g_q などは上で宣言） ---- */
static int g_typed;      /* 入力欄に打ってある字数（だいたい） */

static void queue_command(const char *eng)
{
    int i, n = 0, bs = g_typed;
    if (bs > 60) bs = 60;
    for (i = 0; i < bs; i++) g_q[n++] = 8;
    for (i = 0; eng[i] && n < 250; i++) g_q[n++] = eng[i];
    g_q[n++] = 13;
    g_qn = n; g_qpos = 0; g_qup = 0;
    g_qstart = GetTickCount(); g_qcmd = 1;
    klog("menu: type \"%s\" (bs %d)", eng, bs);
}

static void make_key(void *ev, int type, int ch)
{
    memset(ev, 0, 20);
    EV_TYPE(ev) = type;
    EV_KEY(ev) = ch;
    EV_ASCII(ev) = (unsigned short)(type == E_KEYDOWN ? ch : 0);
}

/* ---- 窓の中の操作 ---- */
static int hit(int st, int mx, int my)
{
    int r;
    if (mx < g_bx[st] || mx >= g_bx[st] + g_bw[st]) return -1;
    r = (my - (g_by[st] + 7 + ROWH)) / ROWH;
    if (my < g_by[st] + 7 + ROWH || r < 0 || r >= g_rows[st]) return -1;
    return g_top[st] + r;
}

static void clamp(int st)
{
    if (g_sel[st] < 0) g_sel[st] = 0;
    if (g_sel[st] >= g_ln[st]) g_sel[st] = g_ln[st] - 1;
    if (g_sel[st] < g_top[st]) g_top[st] = g_sel[st];
    if (g_sel[st] >= g_top[st] + g_rows[st]) g_top[st] = g_sel[st] - g_rows[st] + 1;
}

/* 決める。戻り値 1 なら命令を送って閉じる */
static int choose(void)
{
    int st = g_stage;
    Item *it = &g_lv[st][g_sel[st]];
    if (st == 0 && g_direct) { queue_command(g_choices[g_sel[0]]); return 1; }
    if (st == 0) {
        if (!it->sub) { queue_command(eng_text(it->cmd)); return 1; }
        build_objs(it->label);
        g_title[1] = "\xB2\xBF\xA4\xF2\xA1\xA9";   /* 何を？ */
        g_stage = 1; g_sel[1] = g_top[1] = 0; layout(1);
        return 0;
    }
    if (st == 1) {
        if (!it->sub) { queue_command(eng_text(it->cmd)); return 1; }
        build_choices(it->cmd);
        g_title[2] = it->label;
        g_stage = 2; g_sel[2] = g_top[2] = 0; layout(2);
        return 0;
    }
    queue_command(g_choices[g_sel[2]]);
    return 1;
}

static int g_quit_pending;
static char g_quit_ev[64];

static void run_menu(void *em)
{
    char ev[64];
    int done = 0;
    collect();
    if (!g_nactive) {
        klog("menu: nothing to choose (room %d)", g_vm ? *((unsigned char *)g_vm + OFF_VARS) : -1);
        if (g_want_src == 2) { g_q[0] = 13; g_qn = 1; g_qpos = 0; g_qup = 0; g_qlast = 0; g_qcmd = 0; }   /* 空の Enter はゲームへ返す */
        return;
    }
    if (!grab_screen()) return;
    g_direct = g_nactive == 1 && g_cmd[g_active[0]].kind == 'Q' && g_cmd[g_active[0]].n == 0;
    if (g_direct) {
        /* 始めの問い: 選択肢をすぐ出す */
        int i;
        build_choices(g_active[0]);
        for (i = 0; i < g_ln[2]; i++) g_lv[0][i] = g_lv[2][i];
        g_ln[0] = g_ln[2];
        g_title[0] = "\xC5\xFA\xA4\xA8\xA4\xCF\xA1\xA9";   /* 答えは？ */
    } else {
        build_verbs();
        g_title[0] = "\xB2\xBF\xA4\xF2\xA4\xB9\xA4\xEB\xA1\xA9";   /* 何をする？ */
    }
    g_stage = 0; g_sel[0] = g_top[0] = 0;
    layout(0);
    redraw();
    while (!done) {
        int changed = 0;
        while (o_poll(em, NULL, ev)) {
            int t = EV_TYPE(ev), st = g_stage, k;
            if (t == E_QUIT || t == E_RTL) { memcpy(g_quit_ev, ev, sizeof ev); g_quit_pending = 1; done = 1; break; }
            if (t == E_KEYDOWN) {
                k = EV_KEY(ev);
                if (k == K_UP) { g_sel[st]--; changed = 1; }
                else if (k == K_DOWN) { g_sel[st]++; changed = 1; }
                else if (k == K_PGUP) { g_sel[st] -= g_rows[st]; changed = 1; }
                else if (k == K_PGDN) { g_sel[st] += g_rows[st]; changed = 1; }
                else if (k == K_RET || k == K_KPENTER || k == K_RIGHT) { if (choose()) done = 1; changed = 1; }
                else if (k == K_ESC || k == K_LEFT || k == K_BS || k == K_F12) {
                    if (g_stage == 0 || k == K_ESC || k == K_F12) done = 1; else g_stage--;
                    changed = 1;
                }
                clamp(g_stage);
            } else if (t == E_MOVE || t == E_LDOWN) {
                int s2, h = -1;
                for (s2 = g_stage; s2 >= 0; s2--) { h = hit(s2, EV_MX(ev), EV_MY(ev)); if (h >= 0) break; }
                if (h >= 0) {
                    if (s2 < g_stage && t == E_LDOWN) g_stage = s2;
                    if (s2 == g_stage && g_sel[s2] != h) { g_sel[s2] = h; changed = 1; }
                    if (t == E_LDOWN && s2 == g_stage) { if (choose()) done = 1; changed = 1; }
                } else if (t == E_LDOWN) { done = 1; }
            } else if (t == E_RDOWN) {
                if (g_stage == 0) done = 1; else g_stage--;
                changed = 1;
            } else if (t == E_WUP || t == E_WDOWN) {
                g_sel[st] += (t == E_WUP) ? -1 : 1; clamp(st); changed = 1;
            }
            if (done) break;
        }
        if (done) break;
        if (changed) { int s; for (s = 0; s <= g_stage; s++) clamp(s); redraw(); }
        else o_upd(sysobj(), NULL);
        Sleep(15);
    }
    put_back();
}

/* ---- pollEvent ---- */
static int __fastcall hk_poll(void *self, void *edx, void *ev)
{
    int r;
    if (g_quit_pending) { memcpy(ev, g_quit_ev, 20); g_quit_pending = 0; return 1; }
    if (g_enter_t && GetTickCount() - g_enter_t > 300) {
        /* 預かった Enter の後に said が来なかった（文の窓などで止まっている）ので、Enter をゲームへ返す */
        g_enter_t = 0;
        g_q[0] = 13; g_qn = 1; g_qpos = 0; g_qup = 0; g_qlast = 0; g_qcmd = 0;
    }
    if (g_qpos < g_qn) {
        if (g_qup) { make_key(ev, E_KEYUP, g_q[g_qpos]); g_qup = 0; g_qpos++; g_qlast = GetTickCount(); return 1; }
        if (GetTickCount() - g_qlast >= 30) {
            DWORD now = GetTickCount();
            int c = g_q[g_qpos];
            if (g_qcmd && !g_sci && now - g_qstart > 250 && now - g_last_said > 250) {
                /* 打っている途中で文の窓などが出て、ゲームが命令を待たなくなった。残りは打たない
                   （打った分は g_typed に数えてあるので、次の命令の前に消す） */
                klog("menu: typing stopped at %d/%d (typed %d)", g_qpos, g_qn, g_typed);
                g_qn = g_qpos;
            } else {
                if (g_qcmd) {
                    if (c == 8) { if (g_typed > 0) g_typed--; }
                    else if (c == 13) g_typed = 0;
                    else g_typed++;
                }
                make_key(ev, E_KEYDOWN, c); g_qup = 1; return 1;
            }
        }
    }
    r = o_poll(self, edx, ev);
    if (!r) return r;
#ifdef KQJP_TEST
    if (EV_TYPE(ev) == E_KEYDOWN || EV_TYPE(ev) == E_RDOWN || EV_TYPE(ev) == E_LDOWN)
        klog("ev %d key %d ascii %d flags %d mouse %d,%d", EV_TYPE(ev), EV_KEY(ev), EV_ASCII(ev), EV_FLAGS(ev), EV_MX(ev), EV_MY(ev));
#endif
    if (g_ncmd && (g_vm || (g_sci && sci_ready())) && ((EV_TYPE(ev) == E_KEYDOWN && EV_KEY(ev) == K_F12) || EV_TYPE(ev) == E_RDOWN)) {
        g_em = self; g_want = 1; g_rswallow = EV_TYPE(ev) == E_RDOWN;
        return 0;
    }
    if (EV_TYPE(ev) == E_RUP && g_rswallow) { g_rswallow = 0; return 0; }
    if (EV_TYPE(ev) == E_KEYDOWN) {
        int a = EV_ASCII(ev), k = EV_KEY(ev);
        /* ゲームが命令を待っている間（said を確かめ続けている間）だけ、打鍵を数え、空の Enter で窓を出す。
           文の窓を閉じる Enter や保存の名前を打つ間は said が止まっているので、そのまま通す。
           SCI は、文の窓が出ていない間か、入力の窓が開いている間 */
        int playing = g_sci ? sci_ready() : GetTickCount() - g_last_said < 400;
#ifdef KQJP_TEST
        if (g_sci) klog("sci key %d: ready %d s %p win %d edit %d (%u ms) save %d typed %d", k, playing, g_s, g_nwin,
                        edit_active(), GetTickCount() - g_edit_t, g_save_open, g_typed);
#endif
        if (g_sci && (k == K_RET || k == K_KPENTER || a == 13) && !(EV_FLAGS(ev) & 0x07) && playing && g_typed <= 0 && g_ncmd) {
            g_em = self; g_want = 2;
            return 0;
        }
        if ((k == K_RET || k == K_KPENTER || a == 13) && !(EV_FLAGS(ev) & 0x07) && playing && g_typed <= 0 && g_ncmd && g_vm) {
            /* いったん預かる。この後もゲームが said を確かめ続ければ窓を出し、止まっていれば Enter を返す */
            g_em = self;
            g_enter_t = GetTickCount();
            if (!g_enter_t) g_enter_t = 1;
            return 0;
        }
        if (playing) {
            if (a >= 32 && a < 127) g_typed++;
            else if (a == 8) { if (g_typed > 0) g_typed--; }
        }
        if (a == 13 || a == 27) g_typed = 0;
        if (k == K_F3) g_typed = 40;
    }
    return r;
}

/* 絵を描き終えた所（updateScreen の直前）で窓を開く */
static void __fastcall hk_upd(void *self, void *edx)
{
    if (g_want && g_em) { g_want_src = g_want; g_want = 0; run_menu(g_em); }
    o_upd(self, edx);
}

/* g_system の中から EventManager を探し、vtable の pollEvent を差し替える */
static int readable(const void *p, int n)
{
    MEMORY_BASIC_INFORMATION mb;
    if (!p || !VirtualQuery(p, &mb, sizeof mb)) return 0;
    if (mb.State != MEM_COMMIT || (mb.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return 0;
    return (const char *)p + n <= (const char *)mb.BaseAddress + mb.RegionSize;
}

void menu_find_events(void)
{
    void **sys = (void **)sysobj();
    int i;
    g_poll_done = 1;
    if (!sys || !g_ncmd) return;
    for (i = 1; i < 64; i++) {
        void **obj = (void **)sys[i];
        DWORD *vt, *ti;
        const char *name;
        if (!readable(obj, 4)) continue;
        vt = (DWORD *)obj[0];
        if (!readable(vt - 1, 32)) continue;
        ti = (DWORD *)vt[-1];
        if (!readable(ti, 8)) continue;
        name = (const char *)ti[1];
        if (!readable(name, 8)) continue;
        if (strstr(name, "EventManager")) {
            DWORD old;
            o_poll = (PollFn)vt[VT_POLL];
            VirtualProtect(&vt[VT_POLL], 4, PAGE_READWRITE, &old);
            vt[VT_POLL] = (DWORD)hk_poll;
            VirtualProtect(&vt[VT_POLL], 4, old, &old);
            klog("menu: pollEvent hooked (%s, sys+%d)", name, i * 4);
            vt = *(DWORD **)sys;
            o_upd = (VoidFn)vt[VT_UPDATE];
            VirtualProtect(&vt[VT_UPDATE], 4, PAGE_READWRITE, &old);
            vt[VT_UPDATE] = (DWORD)hk_upd;
            VirtualProtect(&vt[VT_UPDATE], 4, old, &old);
            return;
        }
    }
    klog("menu: EventManager not found");
}

/* 起動の引数で AGI（kq1〜3）か SCI（kq4〜6）かを分ける。exe は同じなのでどちらの初期化も呼ばれる */
static int sci_target(void)
{
    return (g_target[0] | 32) == 'k' && (g_target[1] | 32) == 'q' && g_target[2] >= '4' && g_target[2] <= '6';
}

int menu_agi_init(DWORD d)
{
    if (sci_target()) return 0;
    g_d = d;
    if (!bytes_match(A_TESTSAID + d, "55 89 e5 57 56 53 89 cf 83 ec 2c 8b 71 78")) {
        klog("menu: testSaid not found");
        return 0;
    }
    load_table();
    if (!g_ncmd) return 0;
    o_said = (SaidFn)hook_install(A_TESTSAID + d, (void *)hk_said, 6);
    klog("menu: testSaid hooked");
    return o_said != NULL;
}

/* ---- SCI（KQ4）----
   - 命令は「スクリプト番号<TAB>動詞<TAB>物<TAB>英語」。そのスクリプトが読み込まれている間だけ出す
     （SegManager::getScriptSegment が 0 でない）
   - 窓を出すのは、文の窓が一つも出ていない間か、入力の窓（EditControl）が開いている間
     文の窓の数は kNewWindow / kDisposeWindow を横取りして数える
   - カーネル関数は SciKernelMapEntry（0x20 バイト {名前, 関数, …}）の関数を差し替える。
     エンジンが表を写す前（DllMain の中）に替えておく */
#define A_GETSEG    0xc489d4      /* SegManager::getScriptSegment(int) */
#define A_GETSCR    0xc496ca      /* SegManager::getScriptIfLoaded(SegmentId) */
#define A_TEXTEDIT  0xc553ee      /* GfxControls16::kernelTexteditChange */
#define KM_GETEV1   0x1654f40
#define KM_GETEV2   0x1654f60
#define KM_NEWWIN   0x16553e0     /* 0x20 おきに 4 つ */
#define KM_DISPWIN  0x1654ba0
#define KM_MENUSEL  0x1655320
#define F_GETEV     0xc24c1c
#define F_NEWWIN    0xc2be77
#define F_DISPWIN   0xc2be28
#define F_MENUSEL   0xc2ed7b

typedef DWORD (__cdecl *KFn)(void *, int, DWORD *);
typedef unsigned short (__fastcall *GetSegFn)(void *, void *, int);
typedef unsigned char *(__fastcall *GetScrFn)(void *, void *, unsigned);   /* getScriptIfLoaded(SegmentId) */
static KFn k_getev, k_newwin, k_dispwin, k_menusel;
static unsigned short g_win[32];
static int g_inmenusel;

static int script_loaded(int nr)
{
    void *seg;
    if (!g_s) return 0;
    unsigned short id;
    unsigned char *scr;
    seg = *(void **)((char *)g_s + 4);
    if (!seg) return 0;
    id = ((GetSegFn)(A_GETSEG + g_d))(seg, NULL, nr);
    if (!id) return 0;
    /* 捨てた後も片付けまで表に残るので、Script の _markedAsDeleted（+0xFE）も見る */
    scr = ((GetScrFn)(A_GETSCR + g_d))(seg, NULL, id);
    return scr && !scr[0xFE];
}

static int edit_active(void) { return g_edit_t && GetTickCount() - g_edit_t < 300; }

static int sci_ready(void)
{
    if (!g_s || g_inmenusel) return 0;
    if (g_save_open) return 0;
    return edit_active() || g_nwin == 0;
}

static void sci_collect(void)
{
    static signed char st[1024];
    int i, room_cmds = 0;
    memset(st, -1, sizeof st);
    if (g_cq_cur >= 0 && !script_loaded(g_cq_script)) g_cq_cur = -1;
    if (g_cq_cur >= 0 && edit_active()) {
        /* 始めの問いの窓が出ている間は、答えだけ */
        g_active[g_nactive++] = g_cq_cmd[g_cq_cur];
        return;
    }
    for (i = 0; i < g_ncmd; i++) {
        Cmd *c = &g_cmd[i];
        int nr;
        if (c->n != 1) continue;
        nr = c->w[0];
        if (nr >= 1024) continue;
        if (c->need >= 0 && (c->need >= MAXK || !g_known[c->need])) continue;
        if (st[nr] < 0) st[nr] = (signed char)script_loaded(nr);
        if (!st[nr]) continue;
        if (g_nactive < 4096) g_active[g_nactive++] = i;
        if (nr) room_cmds++;
    }
    /* 部屋や地域の命令が一つもない（題字や幕間など、操作できない所）なら出さない */
    if (!room_cmds) g_nactive = 0;
    klog("menu: %d active (windows %d, edit %d)", g_nactive, g_nwin, edit_active());
}

static DWORD __cdecl hk_getev(void *s, int argc, DWORD *argv)
{
    g_s = s;
    if (!g_poll_done) menu_find_events();
    return k_getev(s, argc, argv);
}

/* GfxControls16::kernelTexteditChange(reg_t ctl, reg_t ev)。kEditControl は文の窓でも呼ばれるが、
   これは入力欄（type 3）の時だけ */
typedef void (__fastcall *TeFn)(void *, void *, DWORD, DWORD);
static TeFn o_te;
static void __fastcall hk_te(void *self, void *edx, DWORD ctl, DWORD ev)
{
    g_edit_t = GetTickCount();
    if (!g_edit_t) g_edit_t = 1;
    o_te(self, edx, ctl, ev);
}

/* reg_t は {u16 区画, u16 位置}。窓の番号は位置の方 */
static DWORD __cdecl hk_newwin(void *s, int argc, DWORD *argv)
{
    DWORD r = k_newwin(s, argc, argv);
    unsigned short id = (unsigned short)(r >> 16);
    int i;
    for (i = 0; i < g_nwin; i++) if (g_win[i] == id) return r;
    if (g_nwin < 32) g_win[g_nwin++] = id;
    return r;
}

static DWORD __cdecl hk_dispwin(void *s, int argc, DWORD *argv)
{
    unsigned short id = argc > 0 ? (unsigned short)(argv[0] >> 16) : 0;
    int i;
    for (i = 0; i < g_nwin; i++)
        if (g_win[i] == id) { g_win[i] = g_win[--g_nwin]; break; }
    if (!g_nwin) g_save_open = 0;
    return k_dispwin(s, argc, argv);
}

static DWORD __cdecl hk_menusel(void *s, int argc, DWORD *argv)
{
    DWORD r;
    g_inmenusel = 1;
    r = k_menusel(s, argc, argv);
    g_inmenusel = 0;
    return r;
}

static int kpatch(DWORD entry, DWORD fn, void *hk, KFn *orig)
{
    DWORD *e = (DWORD *)(entry + g_d), old;
    if (e[1] != fn + g_d) { klog("menu: kernel entry %x differs", entry); return 0; }
    *orig = (KFn)e[1];
    VirtualProtect(&e[1], 4, PAGE_READWRITE, &old);
    e[1] = (DWORD)hk;
    VirtualProtect(&e[1], 4, old, &old);
    return 1;
}

int menu_sci_init(DWORD d)
{
    int i, ok;
    if (!sci_target()) return 0;
    g_d = d;
    g_sci = 1;
    load_table();
    if (!g_ncmd) return 0;
    ok = kpatch(KM_GETEV1, F_GETEV, (void *)hk_getev, &k_getev);
    ok &= kpatch(KM_GETEV2, F_GETEV, (void *)hk_getev, &k_getev);
    if (bytes_match(A_TEXTEDIT + d, "55 89 e5 57 56 53 8d 75 c8"))
        o_te = (TeFn)hook_install(A_TEXTEDIT + d, (void *)hk_te, 6);
    ok &= o_te != NULL;
    for (i = 0; i < 4; i++) ok &= kpatch(KM_NEWWIN + i * 0x20, F_NEWWIN, (void *)hk_newwin, &k_newwin);
    ok &= kpatch(KM_DISPWIN, F_DISPWIN, (void *)hk_dispwin, &k_dispwin);
    ok &= kpatch(KM_MENUSEL, F_MENUSEL, (void *)hk_menusel, &k_menusel);
    klog("menu: SCI kernel hooks %s", ok ? "ok" : "partly failed");
    return ok;
}
