#pragma once
#include <windows.h>

/* 置き場（DLL のあるフォルダ\KQJP\） */
extern char g_dir[MAX_PATH];

/* 字形表 16x16, 94x94 */
extern unsigned char *g_font16;

/* 辞書 */
typedef struct {
    const unsigned char *en; int enlen;
    const unsigned char *ja; int jalen;
} DictEnt;
int dict_load_dir(const char *dir);
const DictEnt *dict_find(const unsigned char *s, int len);
int dict_count(void);

/* 横取り */
BYTE *hook_install(DWORD addr, void *fn, int n);
int bytes_match(DWORD addr, const char *hex);

/* 記録（試験版のみ中身あり） */
void klog(const char *fmt, ...);

/* 各エンジン */
int agi_init(void);
int sci_init(const char *target);
int sci32_init(DWORD d);
extern char g_target[64];   /* 起動の引数の最後（kq1 など） */

/* EUC の 2 バイト文字の先頭か */
#define IS_EUC1(c) ((unsigned char)(c) >= 0xA1 && (unsigned char)(c) <= 0xFE)

/* SCI 共通（sci.c） */
int sjis_index(unsigned s1, unsigned s2);   /* 字形表の番号（なければ -1） */
extern unsigned char *g_scr;                /* GfxScreen */
/* 声の字幕（sub.c） */
void sub_init(DWORD d);
void sub_vt(void);   /* g_system の updateScreen を横取り（g_system ができてから） */
/* 命令の選択式（menu.c） */
int menu_agi_init(DWORD d);
int menu_sci_init(DWORD d);
void menu_seen(const char *t);
