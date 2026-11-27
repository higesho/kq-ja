/* SCI32（King's Quest 7）: 声（audio36）が鳴ったら、辞書の「\x01A<モジュール>.<noun>.<verb>.<cond>.<seq>」の訳を
   字幕として画面の下に出す（描くのは sub.c）。
   - Audio32::play を横取り。autoPlay なしで用意だけした声は、後で番号付きの play（再開）が来た時に始める
   - 声が止められた・終わったかは Audio32::findChannelById で毎回確かめる */
#include "kqjp.h"
#include <stdio.h>
#include <string.h>

#define A_PLAY    0xc9bcbc    /* uint16 Audio32::play(int16 ch, ResourceId id, bool autoPlay, bool loop, int16 vol, reg_t node, bool monitor) */
#define A_FINDCH  0xc9ad58    /* int16 Audio32::findChannelById(ResourceId id, reg_t node) const */
#define A_GETCH   0x145d1e4   /* AudioChannel &Audio32::getChannel(int16 i)（先頭が ResourceId） */
#define A_ROPEN   0xca106e    /* void RobotDecoder::open(GuiResourceId id, reg_t plane, int16 prio, int16 x, int16 y, int16 scale) */
#define A_RCLOSE  0xc9f244    /* RobotDecoder::close の「開いていなければ戻る」の後 */
#define T_AUDIO36 18

typedef struct { int type; unsigned short num, pad; unsigned tuple; } ResId;

typedef unsigned (__fastcall *PlayFn)(void *, void *, int, ResId, int, int, int, unsigned, int);
typedef short (__fastcall *FindFn)(void *, void *, ResId, unsigned);
typedef ResId *(__fastcall *GetChFn)(void *, void *, int);

static PlayFn o_play;
static FindFn f_find;
static GetChFn f_getch;
static void *g_a32;
static ResId g_id;
static int g_on;
static int g_robot;   /* 動画の字幕を出している */

extern int g_sub_sci32;
extern int (*g_sub_alive)(void);
int sub_begin(const char *key, int len);
void sub_end(void);

static int alive(void)
{
    if (g_robot) return 1;
    if (!g_on || !g_a32) return 0;
    return f_find(g_a32, NULL, g_id, 0) >= 0;
}

static void begin(ResId id, unsigned len)
{
    char key[48];
    unsigned t = id.tuple;
    sprintf(key, "\x01" "A%u.%u.%u.%u.%u", id.num, t >> 24, (t >> 16) & 0xFF, (t >> 8) & 0xFF, t & 0xFF);
    g_id = id;
    g_robot = 0;
    g_on = sub_begin(key, (int)(len & 0xFFFF));
    klog("audio36 %s len %u %s", key + 2, len & 0xFFFF, g_on ? "sub" : "-");
    if (!g_on) sub_end();
}

static unsigned __fastcall hk_play(void *self, void *edx, int ch, ResId id, int autoPlay, int loop, int vol, unsigned node, int monitor)
{
    unsigned r = o_play(self, edx, ch, id, autoPlay, loop, vol, node, monitor);
    short c = (short)ch;
    g_a32 = self;
    if (c >= 0) {
        /* 用意してあった声の再開 */
        ResId *cid = f_getch(self, NULL, c);
        if (cid && cid->type == T_AUDIO36 && (r & 0xFFFF)) begin(*cid, r);
    } else if (id.type == T_AUDIO36 && (autoPlay & 0xFF) && (r & 0xFFFF))
        begin(id, r);
    return r;
}

/* 動画（ロボット）: 開いた時から「\x01AR<番号>」の字幕を時刻どおりに出し、閉じたら消す */
typedef void (__fastcall *ROpenFn)(void *, void *, unsigned, unsigned, int, int, int, int);
typedef void (__fastcall *RCloseFn)(void *, void *);
static ROpenFn o_ropen;
static RCloseFn o_rclose;

static void __fastcall hk_ropen(void *self, void *edx, unsigned id, unsigned plane, int prio, int x, int y, int scale)
{
    char key[16];
    o_ropen(self, edx, id, plane, prio, x, y, scale);
    sprintf(key, "\x01" "AR%u", id & 0xFFFF);
    g_robot = sub_begin(key, 60 * 60 * 30);
    klog("robot %u %s", id & 0xFFFF, g_robot ? "sub" : "-");
}

static void __fastcall hk_rclose(void *self, void *edx)
{
    if (g_robot) { g_robot = 0; sub_end(); }
    o_rclose(self, edx);
}

int sci32_init(DWORD d)
{
    if (!bytes_match(A_PLAY + d, "55 89 e5 57 56 53 83 ec 6c 8b 45 18") ||
        !bytes_match(A_FINDCH + d, "55 8d 41 14 89 e5 57 56 53 89 ce") ||
        !bytes_match(A_GETCH + d, "55 8d 41 14 89 e5 56 53 89 cb")) {
        klog("SCI32: unknown scummvm.exe");
        return 0;
    }
    f_find = (FindFn)(A_FINDCH + d);
    f_getch = (GetChFn)(A_GETCH + d);
    g_sub_sci32 = 1;
    g_sub_alive = alive;
    sub_init(d);
    o_play = (PlayFn)hook_install(A_PLAY + d, (void *)hk_play, 5);
    if (bytes_match(A_ROPEN + d, "55 89 e5 57 56 53 89 cf 83 ec 5c") && bytes_match(A_RCLOSE + d, "55 89 e5 57 56 53 89 cb")) {
        o_ropen = (ROpenFn)hook_install(A_ROPEN + d, (void *)hk_ropen, 5);
        o_rclose = (RCloseFn)hook_install(A_RCLOSE + d, (void *)hk_rclose, 5);
    }
    klog("SCI32: audio hooks installed");
    return o_play != NULL;
}
